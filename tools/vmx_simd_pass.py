#!/usr/bin/env python3
"""vmx_simd_pass.py <dir with ppu_recomp_*.cpp and ppu_recomp.h>

Rewrites the vector ops the PPU lifter writes out in place (byte loops, pairs of 64-bit words) as calls of the
whole-register helpers in runtime/ppu/ppu_vmx.h, and makes the 16-byte loads and stores single accesses. Two
halves written separately and read back as one register cannot be forwarded by the store buffer: every such pair
costs a stall. Safe to run again: it finds nothing the second time.
"""
import glob, os, re, sys
V = r'&ctx->vr\[(\d+)\]'
def vd(names):  # the "ppu_vd* d = ..., a = ..., b = ..." opening
    return r'\{ ' + ' '.join(r'ppu_vd\* %s = \(ppu_vd\*\)%s;' % (n, V) for n in names) + ' '
E = re.escape
R = [
 (r'\{ uint8_t\* a = \(uint8_t\*\)' + V + r'; uint8_t\* b = \(uint8_t\*\)' + V + r'; uint8_t\* c = \(uint8_t\*\)' + V + r'; uint8_t\* d = \(uint8_t\*\)' + V +
  E('; uint8_t tmp[16]; for (int i = 0; i < 16; i++) { uint8_t sel = c[i] & 0x1F; tmp[i] = (sel < 16) ? a[sel] : b[sel - 16]; } memcpy(d, tmp, 16); }'),
  r'vmx_vperm(&ctx->vr[\4], &ctx->vr[\1], &ctx->vr[\2], &ctx->vr[\3]);'),
 (r'\{ ppu_vw\* d = \(ppu_vw\*\)' + V + r'; uint32_t val = \(\(ppu_vw\*\)' + V + r'\)\[(\d)\]; d\[0\] = d\[1\] = d\[2\] = d\[3\] = val; \}',
  r'vmx_vspltw(&ctx->vr[\1], &ctx->vr[\2], \3);'),
 (r'\{ uint8_t tmp\[32\]; memcpy\(tmp, ' + V + r', 16\); memcpy\(tmp\+16, ' + V + r', 16\); memcpy\(' + V + r', tmp \+ (\d+), 16\); \}',
  r'vmx_vsldoi(&ctx->vr[\3], &ctx->vr[\1], &ctx->vr[\2], \4);'),
 (vd('dab') + E('d[0] = a[0] ^ b[0]; d[1] = a[1] ^ b[1]; }'), r'vmx_vxor(&ctx->vr[\1], &ctx->vr[\2], &ctx->vr[\3]);'),
 (vd('dab') + E('d[0] = a[0] | b[0]; d[1] = a[1] | b[1]; }'), r'vmx_vor(&ctx->vr[\1], &ctx->vr[\2], &ctx->vr[\3]);'),
 (vd('dab') + E('for(int i=0;i<2;i++) d[i]=a[i]&b[i]; }'), r'vmx_vand(&ctx->vr[\1], &ctx->vr[\2], &ctx->vr[\3]);'),
 (vd('dab') + E('d[0]=a[0]&~b[0]; d[1]=a[1]&~b[1]; }'), r'vmx_vandc(&ctx->vr[\1], &ctx->vr[\2], &ctx->vr[\3]);'),
 (vd('dab') + E('d[0]=~(a[0]|b[0]); d[1]=~(a[1]|b[1]); }'), r'vmx_vnor(&ctx->vr[\1], &ctx->vr[\2], &ctx->vr[\3]);'),
 (vd('dabc') + E('d[0]=(a[0]&~c[0])|(b[0]&c[0]); d[1]=(a[1]&~c[1])|(b[1]&c[1]); }'),
  r'vmx_vsel(&ctx->vr[\1], &ctx->vr[\2], &ctx->vr[\3], &ctx->vr[\4]);'),
 (r'\{ uint8_t b = \(uint8_t\)\(\(([^;{}]*)\) & 0xF\); for \(int i = 0; i < 16; i\+\+\) \(\(uint8_t\*\)' + V + r'\)\[i\] = b \+ i; \}',
  r'vmx_lvsl(&ctx->vr[\2], (uint32_t)(\1));'),
 (r'\{ uint64_t ea = ([^;{}]*); uint32_t sh = \(uint32_t\)\(ea & 0xF\); uint8_t\* m = vm_base \+ \(uint32_t\)\(ea & ~0xFULL\); uint8_t\* d = \(uint8_t\*\)' + V +
  E('; for (int i = 0; i < 16; i++) d[i] = (sh + (uint32_t)i < 16) ? m[sh + i] : 0; }'),
  r'{ const uint64_t ea = \1; vmx_lvlx(&ctx->vr[\2], vm_base + (uint32_t)(ea & ~0xFULL), (uint32_t)ea); }'),
 (r'\{ uint32_t v\[4\]; for\(int i=0;i<4;i\+\+\) v\[i\]=\(uint32_t\)\(int32_t\)(-?\d+); ppu_vstu4\(' + V + r',v\); \}', r'vmx_vspltisw(&ctx->vr[\2], \1);'),
 (r'\{ ppu_vw\* d = \(ppu_vw\*\)' + V + r'; ppu_vw\* a = \(ppu_vw\*\)' + V + r'; ppu_vw\* b = \(ppu_vw\*\)' + V +
  E('; uint32_t t[4]; t[0]=a[0]; t[1]=b[0]; t[2]=a[1]; t[3]=b[1]; memcpy(d, t, 16); }'), r'vmx_vmrghw(&ctx->vr[\1], &ctx->vr[\2], &ctx->vr[\3]);'),
 (r'\{ ppu_vw\* d = \(ppu_vw\*\)' + V + r'; ppu_vw\* a = \(ppu_vw\*\)' + V + r'; ppu_vw\* b = \(ppu_vw\*\)' + V +
  E('; uint32_t t[4]; t[0]=a[2]; t[1]=b[2]; t[2]=a[3]; t[3]=b[3]; memcpy(d, t, 16); }'), r'vmx_vmrglw(&ctx->vr[\1], &ctx->vr[\2], &ctx->vr[\3]);'),
]
for op, fn in (('+', 'vmx_vadduwm'), ('-', 'vmx_vsubuwm')):
    R.append((r'\{ const uint8_t\* a=\(const uint8_t\*\)' + V + r'; const uint8_t\* b=\(const uint8_t\*\)' + V +
      E('; uint8_t d[16]; for(int i=0;i<4;i++){ uint32_t x=0,y=0; for(int k=0;k<4;k++){ x=(uint32_t)((x<<8)|a[i*4+k]); y=(uint32_t)((y<<8)|b[i*4+k]); } '
        'uint32_t r=(uint32_t)(x%sy); for(int k=0;k<4;k++) d[i*4+k]=(uint8_t)(r>>(8*(4-1-k))); } memcpy(' % op) + V + r', d, 16\); \}',
      fn + r'(&ctx->vr[\3], &ctx->vr[\1], &ctx->vr[\2]);'))
R = [(re.compile(p), r) for p, r in R]
LD = '''    uint64_t lo = VM_RAW_LD(uint64_t, ea), hi = VM_RAW_LD(uint64_t, ea + 8);
    memcpy(dst, &lo, 8); memcpy((uint8_t*)dst + 8, &hi, 8); }'''
ST = '''    uint64_t lo, hi; memcpy(&lo, src, 8); memcpy(&hi, (const uint8_t*)src + 8, 8);
    VM_RAW_ST(uint64_t, ea, lo); VM_RAW_ST(uint64_t, ea + 8, hi); }'''
V16 = 'typedef long long ppu_v16 __attribute__((vector_size(16), aligned(1), may_alias));   /* tools/vmx_simd_pass.py: one 16-byte access */\n'
def one(new, old): return '#if defined(__GNUC__)\n%s\n#else\n%s\n#endif' % (new, old)
def main(d):
    n = [0] * len(R)
    for f in sorted(glob.glob(os.path.join(d, 'ppu_recomp_*.cpp'))):
        s = o = open(f, encoding='utf-8', errors='surrogateescape', newline='').read()
        for i, (p, r) in enumerate(R): s, k = p.subn(r, s); n[i] += k
        if s != o: open(f, 'w', encoding='utf-8', errors='surrogateescape', newline='').write(s)
    h = os.path.join(d, 'ppu_recomp.h'); s = open(h, newline='').read(); crlf = '\r\n' in s; s = s.replace('\r\n', '\n')
    if 'one 16-byte access' not in s:
        assert s.count(LD) == 1 and s.count(ST) == 1, 'ppu_recomp.h: 16-byte accesses not as expected'
        s = s.replace(LD, one('    *(ppu_v16*)dst = *(volatile ppu_v16*)(vm_base + (uint32_t)ea); }', LD))
        s = s.replace(ST, one('    *(volatile ppu_v16*)(vm_base + (uint32_t)ea) = *(const ppu_v16*)src; }', ST))
        s = s.replace('static inline void vm_raw_ld16', '#if defined(__GNUC__)\n' + V16 + '#endif\nstatic inline void vm_raw_ld16', 1)
        open(h, 'w', newline='').write(s.replace('\n', '\r\n') if crlf else s)
    print('rewritten:', n, sum(n))
main(sys.argv[1])

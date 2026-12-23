/* ppu_vmx.h -- exact VMX (AltiVec) semantics for lifted PPU code.
 *
 * Vector registers are held big-endian (byte 0 = the most significant byte,
 * element 0 = the leftmost element), exactly as lvx loads them. Every helper
 * computes into a temporary first, so the destination may alias any source.
 *
 * Semantics follow PowerISA 2.02 VMX as RPCS3's PPU interpreter implements it
 * with its accuracy options on (the oracle of tests/conformance/ppu):
 *   - saturating ops OR the SAT bit (VSCR 0x00000001) into *vscr;
 *   - VSCR[NJ] (0x00010000) flushes denormal float inputs and results to zero;
 *   - a NaN operand propagates (A, then B, then C) with its quiet bit set; a NaN
 *     produced from non-NaN operands is the default QNaN 0x7FC00000.
 * Each helper is the whole instruction, so the lifter emits one call per op.
 */
#ifndef PPU_VMX_H
#define PPU_VMX_H

#include <stdint.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VMX_SAT 0x00000001u
#define VMX_NJ  0x00010000u
#define VMX_INL static inline

/* ---- element access (big-endian) ---- */
VMX_INL uint16_t vmx_h(const uint8_t* v, int i) { return (uint16_t)(v[2 * i] << 8 | v[2 * i + 1]); }
VMX_INL uint32_t vmx_w(const uint8_t* v, int i) {
    return (uint32_t)v[4 * i] << 24 | (uint32_t)v[4 * i + 1] << 16 | (uint32_t)v[4 * i + 2] << 8 | v[4 * i + 3];
}
VMX_INL void vmx_sh(uint8_t* v, int i, uint16_t x) { v[2 * i] = (uint8_t)(x >> 8); v[2 * i + 1] = (uint8_t)x; }
VMX_INL void vmx_sw(uint8_t* v, int i, uint32_t x) {
    v[4 * i] = (uint8_t)(x >> 24); v[4 * i + 1] = (uint8_t)(x >> 16); v[4 * i + 2] = (uint8_t)(x >> 8); v[4 * i + 3] = (uint8_t)x;
}
VMX_INL float    vmx_f(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
VMX_INL uint32_t vmx_u(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

#define VMX_D  void* d_
#define VMX_A  const void* a_
#define VMX_B  const void* b_
#define VMX_C  const void* c_
#define VMX_ARGS_PREP const uint8_t* a = (const uint8_t*)a_; (void)a; \
    const uint8_t* b = (const uint8_t*)b_; (void)b; uint8_t r[16]
#define VMX_OUT memcpy(d_, r, 16)

/* ---- saturation ---- */
VMX_INL int32_t vmx_sat_s(int64_t x, int64_t lo, int64_t hi, uint32_t* vscr) {
    if (x < lo) { *vscr |= VMX_SAT; return (int32_t)lo; }
    if (x > hi) { *vscr |= VMX_SAT; return (int32_t)hi; }
    return (int32_t)x;
}
VMX_INL uint32_t vmx_sat_u(int64_t x, int64_t hi, uint32_t* vscr) {
    if (x < 0) { *vscr |= VMX_SAT; return 0; }
    if (x > hi) { *vscr |= VMX_SAT; return (uint32_t)hi; }
    return (uint32_t)x;
}

/* ---- float helpers ---- */
VMX_INL uint32_t vmx_flush(uint32_t x, uint32_t vscr) {
    return ((vscr & VMX_NJ) && (x & 0x7F800000u) == 0) ? (x & 0x80000000u) : x;
}
VMX_INL int vmx_isnan(uint32_t x) { return (x & 0x7FFFFFFFu) > 0x7F800000u; }
VMX_INL uint32_t vmx_fix(uint32_t r) { return vmx_isnan(r) ? 0x7FC00000u : r; }
/* NaN precedence: A, B (quieted), else the fixed result */
VMX_INL uint32_t vmx_vnan2(uint32_t r, uint32_t a, uint32_t b) {
    if (vmx_isnan(a)) return a | 0x7FC00000u;
    if (vmx_isnan(b)) return b | 0x7FC00000u;
    return vmx_fix(r);
}
VMX_INL uint32_t vmx_vnan1(uint32_t r, uint32_t b) {
    if (vmx_isnan(b)) return b | 0x7FC00000u;
    return vmx_fix(r);
}

/* ======================================================================
 * integer element-wise
 * ==================================================================== */

#define VMX_BIN(name, cnt, get, set, expr) \
VMX_INL void name(VMX_D, VMX_A, VMX_B) { VMX_ARGS_PREP; \
    for (int i = 0; i < cnt; i++) { uint64_t x = get(a, i), y = get(b, i); (void)x; (void)y; set(r, i, expr); } VMX_OUT; }
VMX_INL uint8_t vmx_b(const uint8_t* v, int i) { return v[i]; }
VMX_INL void vmx_sb(uint8_t* v, int i, uint8_t x) { v[i] = x; }

/* rotates / shifts: count from the low bits of the matching element of B */
VMX_BIN(vmx_vrlb, 16, vmx_b, vmx_sb, (uint8_t)((x << (y & 7)) | (x >> ((8 - (y & 7)) & 7))))
VMX_BIN(vmx_vrlh, 8, vmx_h, vmx_sh, (uint16_t)((x << (y & 15)) | (x >> ((16 - (y & 15)) & 15))))
VMX_BIN(vmx_vrlw, 4, vmx_w, vmx_sw, (uint32_t)((x << (y & 31)) | (x >> ((32 - (y & 31)) & 31))))
VMX_BIN(vmx_vslb, 16, vmx_b, vmx_sb, (uint8_t)(x << (y & 7)))
VMX_BIN(vmx_vslh, 8, vmx_h, vmx_sh, (uint16_t)(x << (y & 15)))
VMX_BIN(vmx_vslw, 4, vmx_w, vmx_sw, (uint32_t)(x << (y & 31)))
VMX_BIN(vmx_vsrb, 16, vmx_b, vmx_sb, (uint8_t)(x >> (y & 7)))
VMX_BIN(vmx_vsrh, 8, vmx_h, vmx_sh, (uint16_t)(x >> (y & 15)))
VMX_BIN(vmx_vsrw, 4, vmx_w, vmx_sw, (uint32_t)(x >> (y & 31)))
VMX_BIN(vmx_vsrab, 16, vmx_b, vmx_sb, (uint8_t)((int8_t)x >> (y & 7)))
VMX_BIN(vmx_vsrah, 8, vmx_h, vmx_sh, (uint16_t)((int16_t)x >> (y & 15)))
VMX_BIN(vmx_vsraw, 4, vmx_w, vmx_sw, (uint32_t)((int32_t)x >> (y & 31)))

/* averages: (a + b + 1) >> 1 without overflow */
VMX_BIN(vmx_vavgub, 16, vmx_b, vmx_sb, (uint8_t)((x + y + 1) >> 1))
VMX_BIN(vmx_vavguh, 8, vmx_h, vmx_sh, (uint16_t)((x + y + 1) >> 1))
VMX_BIN(vmx_vavguw, 4, vmx_w, vmx_sw, (uint32_t)((x + y + 1) >> 1))
VMX_BIN(vmx_vavgsb, 16, vmx_b, vmx_sb, (uint8_t)(((int64_t)(int8_t)x + (int8_t)y + 1) >> 1))
VMX_BIN(vmx_vavgsh, 8, vmx_h, vmx_sh, (uint16_t)(((int64_t)(int16_t)x + (int16_t)y + 1) >> 1))
VMX_BIN(vmx_vavgsw, 4, vmx_w, vmx_sw, (uint32_t)(((int64_t)(int32_t)x + (int32_t)y + 1) >> 1))

/* carry / borrow out */
VMX_BIN(vmx_vaddcuw, 4, vmx_w, vmx_sw, (uint32_t)((x + y) >> 32))
VMX_BIN(vmx_vsubcuw, 4, vmx_w, vmx_sw, (uint32_t)(x >= y))

/* saturating add / sub */
#define VMX_SATOP(name, cnt, get, set, expr) \
VMX_INL void name(VMX_D, VMX_A, VMX_B, uint32_t* vscr) { VMX_ARGS_PREP; \
    for (int i = 0; i < cnt; i++) { uint64_t x = get(a, i), y = get(b, i); set(r, i, expr); } VMX_OUT; }
VMX_SATOP(vmx_vaddubs, 16, vmx_b, vmx_sb, (uint8_t)vmx_sat_u((int64_t)x + (int64_t)y, 0xFF, vscr))
VMX_SATOP(vmx_vadduhs, 8, vmx_h, vmx_sh, (uint16_t)vmx_sat_u((int64_t)x + (int64_t)y, 0xFFFF, vscr))
VMX_SATOP(vmx_vadduws, 4, vmx_w, vmx_sw, (uint32_t)vmx_sat_u((int64_t)x + (int64_t)y, 0xFFFFFFFFll, vscr))
VMX_SATOP(vmx_vaddsbs, 16, vmx_b, vmx_sb, (uint8_t)vmx_sat_s((int64_t)(int8_t)x + (int8_t)y, -128, 127, vscr))
VMX_SATOP(vmx_vaddshs, 8, vmx_h, vmx_sh, (uint16_t)vmx_sat_s((int64_t)(int16_t)x + (int16_t)y, -32768, 32767, vscr))
VMX_SATOP(vmx_vaddsws, 4, vmx_w, vmx_sw, (uint32_t)vmx_sat_s((int64_t)(int32_t)x + (int32_t)y, INT32_MIN, INT32_MAX, vscr))
VMX_SATOP(vmx_vsububs, 16, vmx_b, vmx_sb, (uint8_t)vmx_sat_u((int64_t)x - (int64_t)y, 0xFF, vscr))
VMX_SATOP(vmx_vsubuhs, 8, vmx_h, vmx_sh, (uint16_t)vmx_sat_u((int64_t)x - (int64_t)y, 0xFFFF, vscr))
VMX_SATOP(vmx_vsubuws, 4, vmx_w, vmx_sw, (uint32_t)vmx_sat_u((int64_t)x - (int64_t)y, 0xFFFFFFFFll, vscr))
VMX_SATOP(vmx_vsubsbs, 16, vmx_b, vmx_sb, (uint8_t)vmx_sat_s((int64_t)(int8_t)x - (int8_t)y, -128, 127, vscr))
VMX_SATOP(vmx_vsubshs, 8, vmx_h, vmx_sh, (uint16_t)vmx_sat_s((int64_t)(int16_t)x - (int16_t)y, -32768, 32767, vscr))
VMX_SATOP(vmx_vsubsws, 4, vmx_w, vmx_sw, (uint32_t)vmx_sat_s((int64_t)(int32_t)x - (int32_t)y, INT32_MIN, INT32_MAX, vscr))

/* even / odd multiplies: element i of the result is the product of source
 * element 2i (even) or 2i+1 (odd), big-endian numbering */
#define VMX_MUL(name, n, get, set, cast, par) \
VMX_INL void name(VMX_D, VMX_A, VMX_B) { VMX_ARGS_PREP; \
    for (int i = 0; i < n; i++) { int64_t x = (cast)get(a, 2 * i + par), y = (cast)get(b, 2 * i + par); set(r, i, x * y); } VMX_OUT; }
VMX_MUL(vmx_vmuleub, 8, vmx_b, vmx_sh, uint8_t, 0)
VMX_MUL(vmx_vmuloub, 8, vmx_b, vmx_sh, uint8_t, 1)
VMX_MUL(vmx_vmulesb, 8, vmx_b, vmx_sh, int8_t, 0)
VMX_MUL(vmx_vmulosb, 8, vmx_b, vmx_sh, int8_t, 1)
VMX_MUL(vmx_vmuleuh, 4, vmx_h, vmx_sw, uint16_t, 0)
VMX_MUL(vmx_vmulouh, 4, vmx_h, vmx_sw, uint16_t, 1)
VMX_MUL(vmx_vmulesh, 4, vmx_h, vmx_sw, int16_t, 0)
VMX_MUL(vmx_vmulosh, 4, vmx_h, vmx_sw, int16_t, 1)

/* ---- multiply-add / multiply-sum (VA-form) ---- */
VMX_INL void vmx_vmhaddshs(VMX_D, VMX_A, VMX_B, VMX_C, uint32_t* vscr) { VMX_ARGS_PREP; const uint8_t* c = (const uint8_t*)c_;
    for (int i = 0; i < 8; i++) {
        int64_t p = ((int64_t)(int16_t)vmx_h(a, i) * (int16_t)vmx_h(b, i)) >> 15;
        vmx_sh(r, i, (uint16_t)vmx_sat_s(p + (int16_t)vmx_h(c, i), -32768, 32767, vscr));
    } VMX_OUT; }
VMX_INL void vmx_vmhraddshs(VMX_D, VMX_A, VMX_B, VMX_C, uint32_t* vscr) { VMX_ARGS_PREP; const uint8_t* c = (const uint8_t*)c_;
    for (int i = 0; i < 8; i++) {
        int64_t p = ((int64_t)(int16_t)vmx_h(a, i) * (int16_t)vmx_h(b, i) + 0x4000) >> 15;
        vmx_sh(r, i, (uint16_t)vmx_sat_s(p + (int16_t)vmx_h(c, i), -32768, 32767, vscr));
    } VMX_OUT; }
VMX_INL void vmx_vmladduhm(VMX_D, VMX_A, VMX_B, VMX_C) { VMX_ARGS_PREP; const uint8_t* c = (const uint8_t*)c_;
    for (int i = 0; i < 8; i++) vmx_sh(r, i, (uint16_t)(vmx_h(a, i) * vmx_h(b, i) + vmx_h(c, i))); VMX_OUT; }
VMX_INL void vmx_vmsumubm(VMX_D, VMX_A, VMX_B, VMX_C) { VMX_ARGS_PREP; const uint8_t* c = (const uint8_t*)c_;
    for (int i = 0; i < 4; i++) { uint32_t s = vmx_w(c, i);
        for (int j = 0; j < 4; j++) s += (uint32_t)a[4 * i + j] * b[4 * i + j];
        vmx_sw(r, i, s); } VMX_OUT; }
VMX_INL void vmx_vmsummbm(VMX_D, VMX_A, VMX_B, VMX_C) { VMX_ARGS_PREP; const uint8_t* c = (const uint8_t*)c_;
    for (int i = 0; i < 4; i++) { uint32_t s = vmx_w(c, i);
        for (int j = 0; j < 4; j++) s += (uint32_t)((int32_t)(int8_t)a[4 * i + j] * (int32_t)b[4 * i + j]);
        vmx_sw(r, i, s); } VMX_OUT; }
VMX_INL void vmx_vmsumuhm(VMX_D, VMX_A, VMX_B, VMX_C) { VMX_ARGS_PREP; const uint8_t* c = (const uint8_t*)c_;
    for (int i = 0; i < 4; i++) vmx_sw(r, i, vmx_w(c, i) + (uint32_t)vmx_h(a, 2 * i) * vmx_h(b, 2 * i)
                                                        + (uint32_t)vmx_h(a, 2 * i + 1) * vmx_h(b, 2 * i + 1));
    VMX_OUT; }
VMX_INL void vmx_vmsumuhs(VMX_D, VMX_A, VMX_B, VMX_C, uint32_t* vscr) { VMX_ARGS_PREP; const uint8_t* c = (const uint8_t*)c_;
    for (int i = 0; i < 4; i++) {
        int64_t s = (int64_t)vmx_w(c, i) + (int64_t)vmx_h(a, 2 * i) * vmx_h(b, 2 * i)
                  + (int64_t)vmx_h(a, 2 * i + 1) * vmx_h(b, 2 * i + 1);
        vmx_sw(r, i, vmx_sat_u(s, 0xFFFFFFFFll, vscr)); } VMX_OUT; }
VMX_INL void vmx_vmsumshm(VMX_D, VMX_A, VMX_B, VMX_C) { VMX_ARGS_PREP; const uint8_t* c = (const uint8_t*)c_;
    for (int i = 0; i < 4; i++) vmx_sw(r, i, (uint32_t)((int32_t)vmx_w(c, i)
        + (int32_t)(int16_t)vmx_h(a, 2 * i) * (int16_t)vmx_h(b, 2 * i)
        + (int32_t)(int16_t)vmx_h(a, 2 * i + 1) * (int16_t)vmx_h(b, 2 * i + 1)));
    VMX_OUT; }
VMX_INL void vmx_vmsumshs(VMX_D, VMX_A, VMX_B, VMX_C, uint32_t* vscr) { VMX_ARGS_PREP; const uint8_t* c = (const uint8_t*)c_;
    for (int i = 0; i < 4; i++) {
        int64_t s = (int64_t)(int32_t)vmx_w(c, i) + (int64_t)(int16_t)vmx_h(a, 2 * i) * (int16_t)vmx_h(b, 2 * i)
                  + (int64_t)(int16_t)vmx_h(a, 2 * i + 1) * (int16_t)vmx_h(b, 2 * i + 1);
        vmx_sw(r, i, (uint32_t)vmx_sat_s(s, INT32_MIN, INT32_MAX, vscr)); } VMX_OUT; }

/* ---- sums across ---- */
VMX_INL void vmx_vsum4ubs(VMX_D, VMX_A, VMX_B, uint32_t* vscr) { VMX_ARGS_PREP;
    for (int i = 0; i < 4; i++) { int64_t s = vmx_w(b, i);
        for (int j = 0; j < 4; j++) s += a[4 * i + j];
        vmx_sw(r, i, vmx_sat_u(s, 0xFFFFFFFFll, vscr)); } VMX_OUT; }
VMX_INL void vmx_vsum4sbs(VMX_D, VMX_A, VMX_B, uint32_t* vscr) { VMX_ARGS_PREP;
    for (int i = 0; i < 4; i++) { int64_t s = (int32_t)vmx_w(b, i);
        for (int j = 0; j < 4; j++) s += (int8_t)a[4 * i + j];
        vmx_sw(r, i, (uint32_t)vmx_sat_s(s, INT32_MIN, INT32_MAX, vscr)); } VMX_OUT; }
VMX_INL void vmx_vsum4shs(VMX_D, VMX_A, VMX_B, uint32_t* vscr) { VMX_ARGS_PREP;
    for (int i = 0; i < 4; i++) {
        int64_t s = (int64_t)(int32_t)vmx_w(b, i) + (int16_t)vmx_h(a, 2 * i) + (int16_t)vmx_h(a, 2 * i + 1);
        vmx_sw(r, i, (uint32_t)vmx_sat_s(s, INT32_MIN, INT32_MAX, vscr)); } VMX_OUT; }
VMX_INL void vmx_vsum2sws(VMX_D, VMX_A, VMX_B, uint32_t* vscr) { VMX_ARGS_PREP;
    memset(r, 0, 16);
    for (int i = 0; i < 2; i++) {
        int64_t s = (int64_t)(int32_t)vmx_w(a, 2 * i) + (int32_t)vmx_w(a, 2 * i + 1) + (int32_t)vmx_w(b, 2 * i + 1);
        vmx_sw(r, 2 * i + 1, (uint32_t)vmx_sat_s(s, INT32_MIN, INT32_MAX, vscr)); } VMX_OUT; }
VMX_INL void vmx_vsumsws(VMX_D, VMX_A, VMX_B, uint32_t* vscr) { VMX_ARGS_PREP;
    memset(r, 0, 16);
    int64_t s = (int32_t)vmx_w(b, 3);
    for (int i = 0; i < 4; i++) s += (int32_t)vmx_w(a, i);
    vmx_sw(r, 3, (uint32_t)vmx_sat_s(s, INT32_MIN, INT32_MAX, vscr)); VMX_OUT; }

/* ---- packs: A's elements fill the high half, B's the low half ---- */
#define VMX_PACK(name, n, get, set, conv) \
VMX_INL void name(VMX_D, VMX_A, VMX_B, uint32_t* vscr) { VMX_ARGS_PREP; (void)vscr; \
    for (int i = 0; i < n; i++) { int64_t x = get(a, i); set(r, i, conv); } \
    for (int i = 0; i < n; i++) { int64_t x = get(b, i); set(r, n + i, conv); } VMX_OUT; }
VMX_PACK(vmx_vpkuhum, 8, vmx_h, vmx_sb, (uint8_t)x)
VMX_PACK(vmx_vpkuwum, 4, vmx_w, vmx_sh, (uint16_t)x)
VMX_PACK(vmx_vpkuhus, 8, vmx_h, vmx_sb, (uint8_t)vmx_sat_u(x, 0xFF, vscr))
VMX_PACK(vmx_vpkuwus, 4, vmx_w, vmx_sh, (uint16_t)vmx_sat_u(x, 0xFFFF, vscr))
VMX_PACK(vmx_vpkshus, 8, vmx_h, vmx_sb, (uint8_t)vmx_sat_u((int16_t)x, 0xFF, vscr))
VMX_PACK(vmx_vpkswus, 4, vmx_w, vmx_sh, (uint16_t)vmx_sat_u((int32_t)x, 0xFFFF, vscr))
VMX_PACK(vmx_vpkshss, 8, vmx_h, vmx_sb, (uint8_t)vmx_sat_s((int16_t)x, -128, 127, vscr))
VMX_PACK(vmx_vpkswss, 4, vmx_w, vmx_sh, (uint16_t)vmx_sat_s((int32_t)x, -32768, 32767, vscr))
VMX_PACK(vmx_vpkpx, 4, vmx_w, vmx_sh, (uint16_t)(((x >> 24) & 1) << 15 | ((x >> 19) & 0x1F) << 10 |
                                                 ((x >> 11) & 0x1F) << 5 | ((x >> 3) & 0x1F)))

/* ---- unpacks (sign-extend; pixel 1:5:5:5 -> 8:8:8:8) ---- */
VMX_INL void vmx_vupkpx(VMX_D, VMX_B, int lo) { const uint8_t* b = (const uint8_t*)b_; uint8_t r[16];
    for (int i = 0; i < 4; i++) { uint16_t h = vmx_h(b, i + 4 * lo);
        r[4 * i] = (h & 0x8000) ? 0xFF : 0; r[4 * i + 1] = (h >> 10) & 0x1F;
        r[4 * i + 2] = (h >> 5) & 0x1F; r[4 * i + 3] = h & 0x1F; } VMX_OUT; }
VMX_INL void vmx_vupksb(VMX_D, VMX_B, int lo) { const uint8_t* b = (const uint8_t*)b_; uint8_t r[16];
    for (int i = 0; i < 8; i++) vmx_sh(r, i, (uint16_t)(int16_t)(int8_t)b[i + 8 * lo]); VMX_OUT; }
VMX_INL void vmx_vupksh(VMX_D, VMX_B, int lo) { const uint8_t* b = (const uint8_t*)b_; uint8_t r[16];
    for (int i = 0; i < 4; i++) vmx_sw(r, i, (uint32_t)(int32_t)(int16_t)vmx_h(b, i + 4 * lo)); VMX_OUT; }

/* ---- whole-vector shifts ---- */
/* vsl / vsr: RPCS3 shifts each byte by that byte's own count (B byte & 7),
 * funnelling bits in from the neighbour; with all counts equal (the ISA's
 * defined case) this is the 128-bit shift. */
VMX_INL void vmx_vsl(VMX_D, VMX_A, VMX_B) { VMX_ARGS_PREP;
    for (int i = 0; i < 16; i++) { int s = b[i] & 7; uint8_t nx = i < 15 ? a[i + 1] : 0;
        r[i] = (uint8_t)((a[i] << s) | (s ? nx >> (8 - s) : 0)); } VMX_OUT; }
VMX_INL void vmx_vsr(VMX_D, VMX_A, VMX_B) { VMX_ARGS_PREP;
    for (int i = 0; i < 16; i++) { int s = b[i] & 7; uint8_t pv = i > 0 ? a[i - 1] : 0;
        r[i] = (uint8_t)((a[i] >> s) | (s ? pv << (8 - s) : 0)); } VMX_OUT; }
/* vslo / vsro: by octets, count from bits 1:4 of B's last byte */
VMX_INL void vmx_vslo(VMX_D, VMX_A, VMX_B) { VMX_ARGS_PREP; int n = (b[15] >> 3) & 15;
    for (int i = 0; i < 16; i++) r[i] = i + n < 16 ? a[i + n] : 0; VMX_OUT; }
VMX_INL void vmx_vsro(VMX_D, VMX_A, VMX_B) { VMX_ARGS_PREP; int n = (b[15] >> 3) & 15;
    for (int i = 0; i < 16; i++) r[i] = i - n >= 0 ? a[i - n] : 0; VMX_OUT; }

/* ======================================================================
 * floating point
 * ==================================================================== */

#define VMX_FBIN(name, op, flush_in) \
VMX_INL void name(VMX_D, VMX_A, VMX_B, uint32_t vscr) { VMX_ARGS_PREP; \
    for (int i = 0; i < 4; i++) { uint32_t x = vmx_w(a, i), y = vmx_w(b, i); \
        if (flush_in) { x = vmx_flush(x, vscr); y = vmx_flush(y, vscr); } \
        uint32_t z = vmx_u(op); vmx_sw(r, i, vmx_flush(vmx_vnan2(z, x, y), vscr)); } VMX_OUT; }

VMX_INL float vmx_maxf(float x, float y) {
    if (x != x || y != y) return x + y;
    if (x == 0 && y == 0) return signbit(x) ? y : x;      /* max(-0,+0) = +0 */
    return x > y ? x : y;
}
VMX_INL float vmx_minf(float x, float y) {
    if (x != x || y != y) return x + y;
    if (x == 0 && y == 0) return signbit(x) ? x : y;      /* min(-0,+0) = -0 */
    return x < y ? x : y;
}
VMX_FBIN(vmx_vaddfp, vmx_f(x) + vmx_f(y), 1)
VMX_FBIN(vmx_vsubfp, vmx_f(x) - vmx_f(y), 1)
VMX_FBIN(vmx_vmaxfp, vmx_maxf(vmx_f(x), vmx_f(y)), 0)
VMX_FBIN(vmx_vminfp, vmx_minf(vmx_f(x), vmx_f(y)), 0)

/* Fused multiply-add without a libm call per lane. Without -mfma, fmaf is a
 * software routine on MinGW, and vmaddfp/vnmsubfp called it once per lane. The
 * product of two floats is exact in double, so s = x*z + y has one double
 * rounding; rounding s to float then equals the correctly rounded fused result
 * unless s sits exactly on a float rounding midpoint (low 29 bits 0x10000000)
 * or outside the normal float range (zero, subnormal, overflow, inf, NaN).
 * Those rare cases still call fmaf, so every lane is bit-identical to fmaf.
 * ASSUMPTION: the host rounding mode is round-to-nearest (nothing in the
 * runtime changes MXCSR). */
VMX_INL float vmx_fmaf(float x, float z, float y) {
#if defined(__FMA__) || defined(__ARM_FEATURE_FMA)
    return fmaf(x, z, y);   /* one instruction with -mfma / arm64 fmadd */
#else
    const double s = (double)x * (double)z + (double)y;
    uint64_t u; memcpy(&u, &s, sizeof u);
    const uint32_t e = (uint32_t)(u >> 52) & 0x7FFu;
    if ((u & 0x1FFFFFFFull) != 0x10000000ull && e - (1023u - 126u) < 254u)
        return (float)s;
    return fmaf(x, z, y);
#endif
}
VMX_INL void vmx_vmaddfp(VMX_D, VMX_A, VMX_B, VMX_C, uint32_t vscr) { VMX_ARGS_PREP; const uint8_t* c = (const uint8_t*)c_;
    for (int i = 0; i < 4; i++) {
        float x = vmx_f(vmx_flush(vmx_w(a, i), vscr)), y = vmx_f(vmx_flush(vmx_w(b, i), vscr)),
              z = vmx_f(vmx_flush(vmx_w(c, i), vscr));
        vmx_sw(r, i, vmx_flush(vmx_fix(vmx_u(vmx_fmaf(x, z, y))), vscr)); } VMX_OUT; }
VMX_INL void vmx_vnmsubfp(VMX_D, VMX_A, VMX_B, VMX_C, uint32_t vscr) { VMX_ARGS_PREP; const uint8_t* c = (const uint8_t*)c_;
    for (int i = 0; i < 4; i++) {
        float x = vmx_f(vmx_flush(vmx_w(a, i), vscr)), y = vmx_f(vmx_flush(vmx_w(b, i), vscr)),
              z = vmx_f(vmx_flush(vmx_w(c, i), vscr));
        vmx_sw(r, i, vmx_flush(vmx_fix(vmx_u(-vmx_fmaf(x, z, -y))), vscr)); } VMX_OUT; }

#define VMX_FUN(name, expr, flush_in, nanmode) \
VMX_INL void name(VMX_D, VMX_B, uint32_t vscr) { const uint8_t* b = (const uint8_t*)b_; uint8_t r[16]; \
    for (int i = 0; i < 4; i++) { uint32_t y = vmx_w(b, i); if (flush_in) y = vmx_flush(y, vscr); \
        float f = vmx_f(y); uint32_t z = vmx_u(expr); \
        vmx_sw(r, i, nanmode == 2 ? vmx_flush(vmx_vnan1(z, y), vscr) : vmx_fix(z)); } VMX_OUT; }
VMX_FUN(vmx_vrefp, 1.0f / f, 1, 2)
VMX_FUN(vmx_vrsqrtefp, 1.0f / sqrtf(f), 1, 2)
VMX_FUN(vmx_vexptefp, exp2f(f), 0, 1)
VMX_FUN(vmx_vlogefp, log2f(f), 0, 1)
VMX_FUN(vmx_vrfin, nearbyintf(f), 0, 2)      /* host default rounding: to nearest even */
VMX_FUN(vmx_vrfiz, truncf(f), 0, 2)
VMX_FUN(vmx_vrfip, ceilf(f), 1, 2)
VMX_FUN(vmx_vrfim, floorf(f), 1, 2)

/* int <-> float with a 2^uimm scale. uimm is 5 bits, so 2^-uimm and 2^uimm are
 * normal floats and the scaling is exact: the same results as ldexpf, without
 * a libm call per lane (which also kept these helpers out of line). */
VMX_INL float vmx_pow2(int e) { return vmx_f((uint32_t)(127 + e) << 23); }
VMX_INL void vmx_vcfux(VMX_D, VMX_B, unsigned uimm) { const uint8_t* b = (const uint8_t*)b_; uint8_t r[16];
    const float s = vmx_pow2(-(int)(uimm & 31u));
    for (int i = 0; i < 4; i++) vmx_sw(r, i, vmx_u((float)vmx_w(b, i) * s)); VMX_OUT; }
VMX_INL void vmx_vcfsx(VMX_D, VMX_B, unsigned uimm) { const uint8_t* b = (const uint8_t*)b_; uint8_t r[16];
    const float s = vmx_pow2(-(int)(uimm & 31u));
    for (int i = 0; i < 4; i++) vmx_sw(r, i, vmx_u((float)(int32_t)vmx_w(b, i) * s)); VMX_OUT; }
VMX_INL void vmx_vctsxs(VMX_D, VMX_B, unsigned uimm, uint32_t* vscr) { const uint8_t* b = (const uint8_t*)b_; uint8_t r[16];
    for (int i = 0; i < 4; i++) { float f = vmx_f(vmx_w(b, i)) * vmx_pow2((int)(uimm & 31u)); int32_t v;
        if (f != f) v = 0;
        else if (f < -2147483648.0f) { v = INT32_MIN; *vscr |= VMX_SAT; }
        else if (f >= 2147483648.0f) { v = INT32_MAX; *vscr |= VMX_SAT; }
        else v = (int32_t)f;
        vmx_sw(r, i, (uint32_t)v); } VMX_OUT; }
VMX_INL void vmx_vctuxs(VMX_D, VMX_B, unsigned uimm, uint32_t* vscr) { const uint8_t* b = (const uint8_t*)b_; uint8_t r[16];
    for (int i = 0; i < 4; i++) { float f = vmx_f(vmx_w(b, i)) * vmx_pow2((int)(uimm & 31u)); uint32_t v;
        if (f != f) v = 0;
        else if (f < 0.0f) { v = 0; *vscr |= VMX_SAT; }
        else if (f >= 4294967296.0f) { v = 0xFFFFFFFFu; *vscr |= VMX_SAT; }
        else v = (uint32_t)f;
        vmx_sw(r, i, v); } VMX_OUT; }

/* ---- compares; record forms return the CR6 nibble [all, 0, none, 0] ---- */
#define VMX_CMP(name, cnt, get, set, test) \
VMX_INL uint32_t name(VMX_D, VMX_A, VMX_B) { VMX_ARGS_PREP; int all = 1, none = 1; \
    for (int i = 0; i < cnt; i++) { uint64_t x = get(a, i), y = get(b, i); (void)x; (void)y; int t = (test); \
        all &= t; none &= !t; set(r, i, t ? ~0ull : 0); } VMX_OUT; return (uint32_t)(all << 3 | none << 1); }
VMX_INL void vmx_sb64(uint8_t* v, int i, uint64_t x) { v[i] = (uint8_t)x; }
VMX_INL void vmx_sh64(uint8_t* v, int i, uint64_t x) { vmx_sh(v, i, (uint16_t)x); }
VMX_INL void vmx_sw64(uint8_t* v, int i, uint64_t x) { vmx_sw(v, i, (uint32_t)x); }
VMX_CMP(vmx_vcmpequb, 16, vmx_b, vmx_sb64, x == y)
VMX_CMP(vmx_vcmpequh, 8, vmx_h, vmx_sh64, x == y)
VMX_CMP(vmx_vcmpequw, 4, vmx_w, vmx_sw64, x == y)
VMX_CMP(vmx_vcmpgtub, 16, vmx_b, vmx_sb64, x > y)
VMX_CMP(vmx_vcmpgtuh, 8, vmx_h, vmx_sh64, x > y)
VMX_CMP(vmx_vcmpgtuw, 4, vmx_w, vmx_sw64, x > y)
VMX_CMP(vmx_vcmpgtsb, 16, vmx_b, vmx_sb64, (int8_t)x > (int8_t)y)
VMX_CMP(vmx_vcmpgtsh, 8, vmx_h, vmx_sh64, (int16_t)x > (int16_t)y)
VMX_CMP(vmx_vcmpgtsw, 4, vmx_w, vmx_sw64, (int32_t)x > (int32_t)y)
VMX_CMP(vmx_vcmpeqfp, 4, vmx_w, vmx_sw64, vmx_f((uint32_t)x) == vmx_f((uint32_t)y))
VMX_CMP(vmx_vcmpgefp, 4, vmx_w, vmx_sw64, vmx_f((uint32_t)x) >= vmx_f((uint32_t)y))
VMX_CMP(vmx_vcmpgtfp, 4, vmx_w, vmx_sw64, vmx_f((uint32_t)x) > vmx_f((uint32_t)y))
/* vcmpbfp: bit 31 = !(a <= b), bit 30 = !(a >= -b); CR6 EQ = every lane in bounds */
VMX_INL uint32_t vmx_vcmpbfp(VMX_D, VMX_A, VMX_B) { VMX_ARGS_PREP; int inb = 1;
    for (int i = 0; i < 4; i++) { float x = vmx_f(vmx_w(a, i)), y = vmx_f(vmx_w(b, i));
        uint32_t v = (!(x <= y) ? 0x80000000u : 0) | (!(x >= -y) ? 0x40000000u : 0);
        inb &= v == 0; vmx_sw(r, i, v); } VMX_OUT; return (uint32_t)(inb << 1); }

/* ======================================================================
 * whole-register forms of the ops the lifter used to write out in place
 * ==================================================================== */
#if defined(__AVX2__) && defined(__FMA__) && !defined(PPU_VMX_SCALAR)
#include <immintrin.h>
#define VMX_X86 1
#define VMXS static inline __attribute__((always_inline, unused))
#define VMXS_LD(p)   _mm_loadu_si128((const __m128i*)(p))
#define VMXS_ST(p,v) _mm_storeu_si128((__m128i*)(p), (v))
VMXS void vmx_vperm(void* d, const void* a, const void* b, const void* c) {
    const __m128i s = VMXS_LD(c), n = _mm_and_si128(s, _mm_set1_epi8(15));
    VMXS_ST(d, _mm_blendv_epi8(_mm_shuffle_epi8(VMXS_LD(a), n), _mm_shuffle_epi8(VMXS_LD(b), n), _mm_slli_epi16(s, 3))); }
VMXS __m128i vmxs_iota(uint32_t n) { return _mm_add_epi8(_mm_set1_epi8((char)n), _mm_setr_epi8(0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15)); }
VMXS void vmx_lvsl(void* d, uint32_t sh) { VMXS_ST(d, vmxs_iota(sh & 15u)); }
/* m = the aligned quadword holding ea: bytes from ea to its end, zeros after */
VMXS void vmx_lvlx(void* d, const void* m, uint32_t sh) {
    VMXS_ST(d, _mm_shuffle_epi8(VMXS_LD(m), _mm_adds_epu8(vmxs_iota(sh & 15u), _mm_set1_epi8(0x70)))); }
#define vmx_vsldoi(d, a, b, n) VMXS_ST(d, _mm_alignr_epi8(VMXS_LD(b), VMXS_LD(a), (n)))
#define vmx_vspltw(d, b, n)    VMXS_ST(d, _mm_shuffle_epi32(VMXS_LD(b), (n) * 0x55))
VMXS void vmx_vspltisw(void* d, int v) { VMXS_ST(d, _mm_shuffle_epi8(_mm_set1_epi32(v), _mm_setr_epi8(3,2,1,0,7,6,5,4,11,10,9,8,15,14,13,12))); }
VMXS void vmx_vxor(void* d, const void* a, const void* b)  { VMXS_ST(d, _mm_xor_si128(VMXS_LD(a), VMXS_LD(b))); }
VMXS void vmx_vand(void* d, const void* a, const void* b)  { VMXS_ST(d, _mm_and_si128(VMXS_LD(a), VMXS_LD(b))); }
VMXS void vmx_vor(void* d, const void* a, const void* b)   { VMXS_ST(d, _mm_or_si128(VMXS_LD(a), VMXS_LD(b))); }
VMXS void vmx_vandc(void* d, const void* a, const void* b) { VMXS_ST(d, _mm_andnot_si128(VMXS_LD(b), VMXS_LD(a))); }
VMXS void vmx_vnor(void* d, const void* a, const void* b)  { VMXS_ST(d, _mm_xor_si128(_mm_or_si128(VMXS_LD(a), VMXS_LD(b)), _mm_set1_epi32(-1))); }
VMXS void vmx_vsel(void* d, const void* a, const void* b, const void* c) {
    const __m128i m = VMXS_LD(c); VMXS_ST(d, _mm_or_si128(_mm_andnot_si128(m, VMXS_LD(a)), _mm_and_si128(m, VMXS_LD(b)))); }
VMXS void vmx_vmrghw(void* d, const void* a, const void* b) { VMXS_ST(d, _mm_unpacklo_epi32(VMXS_LD(a), VMXS_LD(b))); }
VMXS void vmx_vmrglw(void* d, const void* a, const void* b) { VMXS_ST(d, _mm_unpackhi_epi32(VMXS_LD(a), VMXS_LD(b))); }

/* Four lanes at once, bit for bit what the scalar helpers above return
 * (runtime/ppu/tests/test_ppu_vmx_simd.c compares them). Where a lane needs a NaN
 * operand's payload or a saturation bit, the scalar helper does the vector. */
VMXS __m128i vmxs_sw(__m128i x) { return _mm_shuffle_epi8(x, _mm_setr_epi8(3,2,1,0,7,6,5,4,11,10,9,8,15,14,13,12)); }
VMXS __m128i vmxs_nj(uint32_t vscr) { return _mm_set1_epi32((vscr & VMX_NJ) ? 0x7FFFFFFF : 0); }
VMXS __m128i vmxs_fl(__m128i x, __m128i nj) {
    const __m128i z = _mm_cmpeq_epi32(_mm_and_si128(x, _mm_set1_epi32(0x7F800000)), _mm_setzero_si128());
    return _mm_andnot_si128(_mm_and_si128(z, nj), x); }
VMXS __m128 vmxs_in(const void* p, __m128i nj) { return _mm_castsi128_ps(vmxs_fl(vmxs_sw(VMXS_LD(p)), nj)); }
VMXS void vmxs_out(void* d, __m128 r, __m128i nj) { VMXS_ST(d, vmxs_sw(vmxs_fl(_mm_castps_si128(r), nj))); }
VMXS int vmxs_nan(__m128 r) { return __builtin_expect(_mm_movemask_ps(_mm_cmpunord_ps(r, r)), 0); }
VMXS __m128 vmxs_fix(__m128 r) { return _mm_blendv_ps(r, _mm_castsi128_ps(_mm_set1_epi32(0x7FC00000)), _mm_cmpunord_ps(r, r)); }
#define VMXS_SLOW2(name) __attribute__((noinline, cold, unused)) static void name##_slow(void* d, const void* a, const void* b, uint32_t vscr) { name(d, a, b, vscr); }
VMXS_SLOW2(vmx_vaddfp) VMXS_SLOW2(vmx_vsubfp) VMXS_SLOW2(vmx_vmaxfp) VMXS_SLOW2(vmx_vminfp)
VMXS void vmxs_vaddfp(void* d, const void* a, const void* b, uint32_t vscr) { const __m128i nj = vmxs_nj(vscr);
    const __m128 r = _mm_add_ps(vmxs_in(a, nj), vmxs_in(b, nj));
    if (vmxs_nan(r)) { vmx_vaddfp_slow(d, a, b, vscr); return; } vmxs_out(d, r, nj); }
VMXS void vmxs_vsubfp(void* d, const void* a, const void* b, uint32_t vscr) { const __m128i nj = vmxs_nj(vscr);
    const __m128 r = _mm_sub_ps(vmxs_in(a, nj), vmxs_in(b, nj));
    if (vmxs_nan(r)) { vmx_vsubfp_slow(d, a, b, vscr); return; } vmxs_out(d, r, nj); }
/* both orders: equal operands differ only as +0/-0, where max wants +0 and min -0 */
VMXS void vmxs_vmaxfp(void* d, const void* a, const void* b, uint32_t vscr) { const __m128i no = _mm_setzero_si128();
    const __m128 x = vmxs_in(a, no), y = vmxs_in(b, no);
    if (__builtin_expect(_mm_movemask_ps(_mm_cmpunord_ps(x, y)), 0)) { vmx_vmaxfp_slow(d, a, b, vscr); return; }
    vmxs_out(d, _mm_and_ps(_mm_max_ps(x, y), _mm_max_ps(y, x)), vmxs_nj(vscr)); }
VMXS void vmxs_vminfp(void* d, const void* a, const void* b, uint32_t vscr) { const __m128i no = _mm_setzero_si128();
    const __m128 x = vmxs_in(a, no), y = vmxs_in(b, no);
    if (__builtin_expect(_mm_movemask_ps(_mm_cmpunord_ps(x, y)), 0)) { vmx_vminfp_slow(d, a, b, vscr); return; }
    vmxs_out(d, _mm_or_ps(_mm_min_ps(x, y), _mm_min_ps(y, x)), vmxs_nj(vscr)); }
VMXS void vmxs_vmaddfp(void* d, const void* a, const void* b, const void* c, uint32_t vscr) { const __m128i nj = vmxs_nj(vscr);
    vmxs_out(d, vmxs_fix(_mm_fmadd_ps(vmxs_in(a, nj), vmxs_in(c, nj), vmxs_in(b, nj))), nj); }
VMXS void vmxs_vnmsubfp(void* d, const void* a, const void* b, const void* c, uint32_t vscr) { const __m128i nj = vmxs_nj(vscr);
    const __m128 r = _mm_fmsub_ps(vmxs_in(a, nj), vmxs_in(c, nj), vmxs_in(b, nj));
    vmxs_out(d, vmxs_fix(_mm_xor_ps(r, _mm_set1_ps(-0.0f))), nj); }
#define VMXS_SLOW1(name) __attribute__((noinline, cold, unused)) static void name##_slow(void* d, const void* b, uint32_t vscr) { name(d, b, vscr); }
VMXS_SLOW1(vmx_vrefp) VMXS_SLOW1(vmx_vrsqrtefp)
VMXS void vmxs_vrefp(void* d, const void* b, uint32_t vscr) { const __m128i nj = vmxs_nj(vscr);
    const __m128 r = _mm_div_ps(_mm_set1_ps(1.0f), vmxs_in(b, nj));
    if (vmxs_nan(r)) { vmx_vrefp_slow(d, b, vscr); return; } vmxs_out(d, r, nj); }
VMXS void vmxs_vrsqrtefp(void* d, const void* b, uint32_t vscr) { const __m128i nj = vmxs_nj(vscr);
    const __m128 r = _mm_div_ps(_mm_set1_ps(1.0f), _mm_sqrt_ps(vmxs_in(b, nj)));
    if (vmxs_nan(r)) { vmx_vrsqrtefp_slow(d, b, vscr); return; } vmxs_out(d, r, nj); }
VMXS void vmxs_vcfsx(void* d, const void* b, unsigned uimm) {
    VMXS_ST(d, vmxs_sw(_mm_castps_si128(_mm_mul_ps(_mm_cvtepi32_ps(vmxs_sw(VMXS_LD(b))), _mm_set1_ps(vmx_pow2(-(int)(uimm & 31u))))))); }
__attribute__((noinline, cold, unused)) static void vmx_vctsxs_slow(void* d, const void* b, unsigned uimm, uint32_t* vscr) { vmx_vctsxs(d, b, uimm, vscr); }
VMXS void vmxs_vctsxs(void* d, const void* b, unsigned uimm, uint32_t* vscr) {
    const __m128i r = _mm_cvttps_epi32(_mm_mul_ps(_mm_castsi128_ps(vmxs_sw(VMXS_LD(b))), _mm_set1_ps(vmx_pow2((int)(uimm & 31u)))));
    if (__builtin_expect(_mm_movemask_epi8(_mm_cmpeq_epi32(r, _mm_set1_epi32(INT32_MIN))), 0)) { vmx_vctsxs_slow(d, b, uimm, vscr); return; }
    VMXS_ST(d, vmxs_sw(r)); }
VMXS uint32_t vmxs_cr(void* d, __m128i m) { VMXS_ST(d, m); const int k = _mm_movemask_ps(_mm_castsi128_ps(m)); return (uint32_t)((k == 15) << 3 | (k == 0) << 1); }
#define VMXS_CMPF(name, op) VMXS uint32_t name(void* d, const void* a, const void* b) { \
    return vmxs_cr(d, _mm_castps_si128(op(_mm_castsi128_ps(vmxs_sw(VMXS_LD(a))), _mm_castsi128_ps(vmxs_sw(VMXS_LD(b)))))); }
VMXS_CMPF(vmxs_vcmpeqfp, _mm_cmpeq_ps) VMXS_CMPF(vmxs_vcmpgefp, _mm_cmpge_ps) VMXS_CMPF(vmxs_vcmpgtfp, _mm_cmpgt_ps)
VMXS uint32_t vmxs_vcmpequw(void* d, const void* a, const void* b) { return vmxs_cr(d, _mm_cmpeq_epi32(VMXS_LD(a), VMXS_LD(b))); }
VMXS uint32_t vmxs_vcmpgtsw(void* d, const void* a, const void* b) { return vmxs_cr(d, _mm_cmpgt_epi32(vmxs_sw(VMXS_LD(a)), vmxs_sw(VMXS_LD(b)))); }
VMXS uint32_t vmxs_vcmpgtuw(void* d, const void* a, const void* b) { const __m128i s = _mm_set1_epi32(INT32_MIN);
    return vmxs_cr(d, _mm_cmpgt_epi32(_mm_xor_si128(vmxs_sw(VMXS_LD(a)), s), _mm_xor_si128(vmxs_sw(VMXS_LD(b)), s))); }
#define VMXS_I2(name, expr) VMXS void name(void* d, const void* a, const void* b) { \
    const __m128i x = vmxs_sw(VMXS_LD(a)), y = vmxs_sw(VMXS_LD(b)); VMXS_ST(d, vmxs_sw(expr)); }
VMXS_I2(vmx_vadduwm, _mm_add_epi32(x, y)) VMXS_I2(vmx_vsubuwm, _mm_sub_epi32(x, y))
VMXS_I2(vmxs_vslw,  _mm_sllv_epi32(x, _mm_and_si128(y, _mm_set1_epi32(31))))
VMXS_I2(vmxs_vsrw,  _mm_srlv_epi32(x, _mm_and_si128(y, _mm_set1_epi32(31))))
VMXS_I2(vmxs_vsraw, _mm_srav_epi32(x, _mm_and_si128(y, _mm_set1_epi32(31))))
#ifndef PPU_VMX_KEEP_SCALAR   /* the comparison test wants both */
#define vmx_vaddfp vmxs_vaddfp
#define vmx_vsubfp vmxs_vsubfp
#define vmx_vmaxfp vmxs_vmaxfp
#define vmx_vminfp vmxs_vminfp
#define vmx_vmaddfp vmxs_vmaddfp
#define vmx_vnmsubfp vmxs_vnmsubfp
#define vmx_vrefp vmxs_vrefp
#define vmx_vrsqrtefp vmxs_vrsqrtefp
#define vmx_vcfsx vmxs_vcfsx
#define vmx_vctsxs vmxs_vctsxs
#define vmx_vcmpeqfp vmxs_vcmpeqfp
#define vmx_vcmpgefp vmxs_vcmpgefp
#define vmx_vcmpgtfp vmxs_vcmpgtfp
#define vmx_vcmpequw vmxs_vcmpequw
#define vmx_vcmpgtsw vmxs_vcmpgtsw
#define vmx_vcmpgtuw vmxs_vcmpgtuw
#define vmx_vslw vmxs_vslw
#define vmx_vsrw vmxs_vsrw
#define vmx_vsraw vmxs_vsraw
#endif
#else
VMX_INL void vmx_vperm(VMX_D, VMX_A, VMX_B, VMX_C) { VMX_ARGS_PREP; const uint8_t* c = (const uint8_t*)c_;
    for (int i = 0; i < 16; i++) { const uint8_t s = c[i] & 0x1F; r[i] = s < 16 ? a[s] : b[s - 16]; } VMX_OUT; }
VMX_INL void vmx_lvsl(VMX_D, uint32_t sh) { uint8_t r[16]; for (int i = 0; i < 16; i++) r[i] = (uint8_t)((sh & 15u) + i); VMX_OUT; }
VMX_INL void vmx_lvlx(VMX_D, const void* m_, uint32_t sh) { const uint8_t* m = (const uint8_t*)m_; uint8_t r[16]; sh &= 15u;
    for (uint32_t i = 0; i < 16; i++) r[i] = sh + i < 16 ? m[sh + i] : 0; VMX_OUT; }
VMX_INL void vmx_vsldoi(VMX_D, VMX_A, VMX_B, int n) { uint8_t t[32]; memcpy(t, a_, 16); memcpy(t + 16, b_, 16); memcpy(d_, t + n, 16); }
VMX_INL void vmx_vspltw(VMX_D, VMX_B, int n) { uint32_t v, r[4]; memcpy(&v, (const uint8_t*)b_ + 4 * n, 4); r[0] = r[1] = r[2] = r[3] = v; VMX_OUT; }
VMX_INL void vmx_vspltisw(VMX_D, int v) { uint8_t r[16]; for (int i = 0; i < 4; i++) vmx_sw(r, i, (uint32_t)v); VMX_OUT; }
#define VMX_LOG(name, expr) VMX_INL void name(VMX_D, VMX_A, VMX_B) { uint64_t a[2], b[2], r[2]; memcpy(a, a_, 16); memcpy(b, b_, 16); \
    for (int i = 0; i < 2; i++) r[i] = expr; VMX_OUT; }
VMX_LOG(vmx_vxor, a[i] ^ b[i]) VMX_LOG(vmx_vand, a[i] & b[i]) VMX_LOG(vmx_vor, a[i] | b[i])
VMX_LOG(vmx_vandc, a[i] & ~b[i]) VMX_LOG(vmx_vnor, ~(a[i] | b[i]))
VMX_INL void vmx_vsel(VMX_D, VMX_A, VMX_B, VMX_C) { uint64_t a[2], b[2], c[2], r[2]; memcpy(a, a_, 16); memcpy(b, b_, 16); memcpy(c, c_, 16);
    for (int i = 0; i < 2; i++) r[i] = (a[i] & ~c[i]) | (b[i] & c[i]); VMX_OUT; }
VMX_INL void vmx_vmrghw(VMX_D, VMX_A, VMX_B) { uint32_t a[4], b[4], r[4]; memcpy(a, a_, 16); memcpy(b, b_, 16); r[0] = a[0]; r[1] = b[0]; r[2] = a[1]; r[3] = b[1]; VMX_OUT; }
VMX_INL void vmx_vmrglw(VMX_D, VMX_A, VMX_B) { uint32_t a[4], b[4], r[4]; memcpy(a, a_, 16); memcpy(b, b_, 16); r[0] = a[2]; r[1] = b[2]; r[2] = a[3]; r[3] = b[3]; VMX_OUT; }
VMX_BIN(vmx_vadduwm, 4, vmx_w, vmx_sw, (uint32_t)(x + y))
VMX_BIN(vmx_vsubuwm, 4, vmx_w, vmx_sw, (uint32_t)(x - y))
#endif

#ifdef __cplusplus
}
#endif
#endif /* PPU_VMX_H */

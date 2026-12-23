/* The AVX2 forms in ppu_vmx.h against the scalar helpers, bit for bit, on random and awkward inputs.
 *   cc -O2 -ffp-contract=off -mavx2 -mfma -I runtime/ppu runtime/ppu/tests/test_ppu_vmx_simd.c -lm && ./a.out */
#define PPU_VMX_KEEP_SCALAR
#include "ppu_vmx.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#ifndef VMX_X86
int main(void) { puts("no AVX2/FMA: nothing to compare"); return 0; }
#else
static uint64_t s = 88172645463325252ull;
static uint32_t rnd(void) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return (uint32_t)(s >> 16); }
static uint32_t word(void) {
    static const uint32_t odd[] = { 0, 0x80000000u, 1, 0x80000001u, 0x007FFFFFu, 0x00800000u, 0x80800000u, 0x3F800000u, 0xBF800000u, 0x7F800000u,
        0xFF800000u, 0x7F800001u, 0xFFC12345u, 0x7FC00000u, 0x7F7FFFFFu, 0xFF7FFFFFu, 0x4F000000u, 0xCF000000u, 0xCF000001u, 0x4EFFFFFFu, 0x7FFFFFFFu, 0xFFFFFFFFu };
    const uint32_t k = rnd() % 8;
    if (k == 0) return odd[rnd() % (sizeof odd / 4)];
    if (k == 1) return rnd();
    if (k == 2) return (rnd() & 0x80FFFFFFu);                       /* tiny */
    if (k == 3) return (rnd() & 0x80FFFFFFu) | 0x7E000000u;         /* huge */
    return (rnd() & 0x83FFFFFFu) + 0x3E000000u;                     /* ordinary */
}
static void fill(uint8_t* v) { for (int i = 0; i < 4; i++) { const uint32_t w = word(); vmx_sw(v, i, w); } if (rnd() % 6 == 0) memcpy(v, v + 4, 4); }
static unsigned long bad;
static void check(const char* n, const uint8_t* want, const uint8_t* got, uint32_t r0, uint32_t r1) {
    if (!memcmp(want, got, 16) && r0 == r1) return;
    if (bad++ < 20) { printf("%s:", n); for (int i = 0; i < 4; i++) printf(" %08X/%08X", vmx_w(want, i), vmx_w(got, i)); printf(" ret %x/%x\n", r0, r1); }
}
#define T2V(n) vmx_##n(x, a, b, vs); vmxs_##n(y, a, b, vs); check(#n, x, y, 0, 0);
#define T3V(n) vmx_##n(x, a, b, c, vs); vmxs_##n(y, a, b, c, vs); check(#n, x, y, 0, 0);
#define T1V(n) vmx_##n(x, b, vs); vmxs_##n(y, b, vs); check(#n, x, y, 0, 0);
#define TCR(n) { uint32_t p = vmx_##n(x, a, b), q = vmxs_##n(y, a, b); check(#n, x, y, p, q); }
#define T2(n) vmx_##n(x, a, b); vmxs_##n(y, a, b); check(#n, x, y, 0, 0);
#define OLD(n, body, call) { uint64_t A[2], B[2], C[2], D[2]; memcpy(A, a, 16); memcpy(B, b, 16); memcpy(C, c, 16); body memcpy(x, D, 16); call; check(#n, x, y, 0, 0); }
int main(int argc, char** argv) {
    const long N = argc > 1 ? atol(argv[1]) : 1000000;
    uint8_t a[16], b[16], c[16], x[16], y[16];
    for (long n = 0; n < N; n++) {
        fill(a); fill(b); fill(c); if (n % 9 == 0) memcpy(b, a, 16);
        const uint32_t vs = (rnd() & 1) ? VMX_NJ : 0; const unsigned u = rnd() & 31;
        T2V(vaddfp) T2V(vsubfp) T2V(vmaxfp) T2V(vminfp) T3V(vmaddfp) T3V(vnmsubfp) T1V(vrefp) T1V(vrsqrtefp)
        vmx_vcfsx(x, b, u); vmxs_vcfsx(y, b, u); check("vcfsx", x, y, 0, 0);
        { uint32_t p = vs, q = vs; vmx_vctsxs(x, b, u, &p); vmxs_vctsxs(y, b, u, &q); check("vctsxs", x, y, p, q); }
        TCR(vcmpeqfp) TCR(vcmpgefp) TCR(vcmpgtfp) TCR(vcmpequw) TCR(vcmpgtsw) TCR(vcmpgtuw) T2(vslw) T2(vsrw) T2(vsraw)
        OLD(vxor, D[0]=A[0]^B[0]; D[1]=A[1]^B[1];, vmx_vxor(y, a, b)) OLD(vand, D[0]=A[0]&B[0]; D[1]=A[1]&B[1];, vmx_vand(y, a, b))
        OLD(vor, D[0]=A[0]|B[0]; D[1]=A[1]|B[1];, vmx_vor(y, a, b)) OLD(vandc, D[0]=A[0]&~B[0]; D[1]=A[1]&~B[1];, vmx_vandc(y, a, b))
        OLD(vnor, D[0]=~(A[0]|B[0]); D[1]=~(A[1]|B[1]);, vmx_vnor(y, a, b))
        OLD(vsel, D[0]=(A[0]&~C[0])|(B[0]&C[0]); D[1]=(A[1]&~C[1])|(B[1]&C[1]);, vmx_vsel(y, a, b, c))
        for (int i = 0; i < 16; i++) { uint8_t e = c[i] & 0x1F; x[i] = e < 16 ? a[e] : b[e - 16]; } vmx_vperm(y, a, b, c); check("vperm", x, y, 0, 0);
        { const uint32_t sh = rnd() & 15; for (int i = 0; i < 16; i++) x[i] = (uint8_t)(sh + i); vmx_lvsl(y, sh); check("lvsl", x, y, 0, 0);
          for (uint32_t i = 0; i < 16; i++) x[i] = sh + i < 16 ? a[sh + i] : 0; vmx_lvlx(y, a, sh); check("lvlx", x, y, 0, 0); }
        { uint8_t t[32]; memcpy(t, a, 16); memcpy(t + 16, b, 16);
#define SLD(k) memcpy(x, t + k, 16); vmx_vsldoi(y, a, b, k); check("vsldoi" #k, x, y, 0, 0);
          SLD(0) SLD(1) SLD(4) SLD(8) SLD(12) SLD(15) }
#define SPL(k) for (int i = 0; i < 4; i++) memcpy(x + 4 * i, b + 4 * k, 4); vmx_vspltw(y, b, k); check("vspltw" #k, x, y, 0, 0);
        SPL(0) SPL(1) SPL(2) SPL(3)
        for (int i = 0; i < 4; i++) vmx_sw(x, i, (uint32_t)((int)u - 16)); vmx_vspltisw(y, (int)u - 16); check("vspltisw", x, y, 0, 0);
        memcpy(x, a, 4); memcpy(x + 4, b, 4); memcpy(x + 8, a + 4, 4); memcpy(x + 12, b + 4, 4); vmx_vmrghw(y, a, b); check("vmrghw", x, y, 0, 0);
        memcpy(x, a + 8, 4); memcpy(x + 4, b + 8, 4); memcpy(x + 8, a + 12, 4); memcpy(x + 12, b + 12, 4); vmx_vmrglw(y, a, b); check("vmrglw", x, y, 0, 0);
        for (int i = 0; i < 4; i++) vmx_sw(x, i, vmx_w(a, i) + vmx_w(b, i)); vmx_vadduwm(y, a, b); check("vadduwm", x, y, 0, 0);
        for (int i = 0; i < 4; i++) vmx_sw(x, i, vmx_w(a, i) - vmx_w(b, i)); vmx_vsubuwm(y, a, b); check("vsubuwm", x, y, 0, 0);
        memcpy(y, a, 16); vmxs_vmaddfp(y, y, b, y, vs); memcpy(x, a, 16); vmx_vmaddfp(x, x, b, x, vs); check("alias", x, y, 0, 0);
    }
    printf("%ld rounds, %lu differences\n", N, bad);
    if (argc > 2) {   /* speed: a 4x4 transform, as the game writes it */
        uint8_t m[4][16], v[4][16], t[16]; volatile uint32_t vs = VMX_NJ; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { vmx_sw(m[i], j, vmx_u(i == j ? 1.0f : 0.001f)); vmx_sw(v[i], j, vmx_u(1.0f + (float)j)); }
        for (int pass = 0; pass < 2; pass++) { const clock_t t0 = clock();
            for (int k = 0; k < 20000000; k++) { uint8_t* q = v[k & 3];
                if (pass) { vmx_vspltw(t, q, 0); vmxs_vmaddfp(t, m[0], m[1], t, vs); vmxs_vmaddfp(t, m[2], t, m[3], vs); vmxs_vaddfp(q, t, m[0], vs); vmxs_vsubfp(q, q, t, vs); }
                else { uint32_t e; memcpy(&e, q, 4); for (int i = 0; i < 4; i++) memcpy(t + 4 * i, &e, 4); vmx_vmaddfp(t, m[0], m[1], t, vs); vmx_vmaddfp(t, m[2], t, m[3], vs); vmx_vaddfp(q, t, m[0], vs); vmx_vsubfp(q, q, t, vs); } }
            printf("%s: %.1f ns a step (%02x)\n", pass ? "simd" : "scalar", (double)(clock() - t0) / CLOCKS_PER_SEC * 1e9 / 2e7, v[0][3]); }
    }
    return bad != 0;
}
#endif

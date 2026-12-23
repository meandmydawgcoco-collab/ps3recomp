/* SPU_X86_RZ's single ops against the exact per-lane forms, in the MXCSR mode SPU code runs in.
 *   clang -O2 -mavx2 -mfma -ffp-contract=off -DSPU_X86_RZ=1 -Iruntime/spu -Iruntime -Iinclude runtime/spu/tests/test_spu_float_x86_rz.c -lm */
#define SPU_X86_RZ 1
#include "spu_helpers.h"
#include <stdio.h>
#include <stdlib.h>
static uint64_t s = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return (uint32_t)(s >> 13); }
static uint32_t word(void) {
    static const uint32_t e[] = { 0, 0x80000000u, 1, 0x80000001u, 0x007FFFFFu, 0x00800000u, 0x80800000u, 0x3F800000u, 0xBF800000u, 0x7F7FFFFFu,
        0xFF7FFFFFu, 0x7F7FFFFEu, 0x7F800000u, 0xFF800000u, 0x7FFFFFFFu, 0xFFFFFFFFu, 0x7F800001u, 0x7EFFFFFFu, 0x7F000000u, 0x01000000u, 0x34000000u };
    switch (rnd() % 7) { case 0: return e[rnd() % (sizeof e / 4)]; case 1: return rnd(); case 2: return (rnd() & 0x80FFFFFFu) | 0x7F000000u;
        case 3: return rnd() & 0x81FFFFFFu; default: return (rnd() & 0x83FFFFFFu) + 0x3E000000u; } }
int main(int argc, char** argv) {
    _mm_setcsr((_mm_getcsr() & ~0x6000u) | 0x6000u | 0x8040u);
    const long n = argc > 1 ? atol(argv[1]) : 5000000; long bad = 0;
    for (long k = 0; k < n; k++) {
        u128 a, b, c; for (int i = 0; i < 4; i++) { a._u32[i] = word(); b._u32[i] = word(); c._u32[i] = word(); }
        if (k % 11 == 0) b = a; if (k % 13 == 0) c = a; if (k % 17 == 0) for (int i = 0; i < 4; i++) b._u32[i] = a._u32[i] ^ 0x80000000u;
        const u128 r[6] = { spu_fa(a, b), spu_fs(a, b), spu_fm(a, b), spu_fma(a, b, c), spu_fms(a, b, c), spu_fnms(a, b, c) };
        for (int i = 0; i < 4; i++) { const uint32_t x = a._u32[i], y = b._u32[i], z = c._u32[i], m = 0x80000000u;
            const uint32_t w[6] = { spu__fa_lane(x, y), spu__fa_lane(x, y ^ m), spu__fm_lane(x, y), spu__fma_any(x, y, z, 0, 0), spu__fma_any(x, y, z, 0, m), spu__fma_any(x, y, z, m, 0) };
            for (int j = 0; j < 6; j++) if (r[j]._u32[i] != w[j] && bad++ < 20) printf("op %d: %08X %08X %08X -> %08X, want %08X\n", j, x, y, z, r[j]._u32[i], w[j]); }
    }
    printf("%ld rounds, %ld differences\n", n, bad); return bad != 0;
}

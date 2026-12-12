/*
 * D3D12 live-draw test: a Z24S8 depth buffer read as an A8R8G8B8 texture
 * returns the depth's bytes, the way a deferred renderer rebuilds position.
 *
 *   A. a 16x16 pass writes depth 0.1 at the left edge to 0.9 at the right;
 *   B. a 16x16 pass with another zeta bound reads the first one as a 16x16
 *      A8R8G8B8 texture. Its texel bytes are d>>16, d>>8, d, stencil and are
 *      presented as A,R,G,B, so a remap that puts A in red, R in green and G in
 *      blue draws the 24 bits from high to low. The low bytes have to be
 *      right too, so the colours are put together and compared as a depth;
 *   C. a depth clear and a new depth of 0.5: B again must not return the old
 *      copy.
 * Build and run: see live_draw_test_harness.h.
 */
#include "live_draw_test_harness.h"
#include <math.h>

#define T "test_live_draw_depth_argb"

/* Local memory. */
#define SURF_C  0x00000000u   /* 16x16 A8R8G8B8, A's colour */
#define SURF_E  0x00004000u   /* 16x16, the read result */
#define ZA      0x00100000u   /* Z24S8, read back as colour */
#define ZB      0x00200000u   /* Z24S8, bound while ZA is read */
/* Main memory. */
#define VTX     0x00000000u
#define FP_TX   0x00001000u   /* TEX r0, TC0, unit 0 */
#define FP_COL  0x00001100u   /* MOV r0, COL0 */

#define FMT_ARGB_Z24 (0x8u | (0x2u << 5) | (0x1u << 8))   /* A8R8G8B8, Z24S8, linear */
#define X32    0x40u
#define ALWAYS 0x207u
/* Every output from a source, sources A,R,G,B = 0..3:
 * A = B(3), R = A(0), G = R(1), B = G(2). */
#define REMAP_HIGH_TO_LOW (0xAA00u | 3u | (0u << 2) | (1u << 4) | (2u << 6))

/* Depth left and right in clip space. */
static void depth(float left, float right)
{
    for (u32 i = 0; i < 4; i++)
        ldh_wf(VTX + i * 48u + 8u, (i == 0 || i == 3) ? left : right);
}

static void read_back(const char* file, float left, float right, const char* what)
{
    ldh_surface(FMT_ARGB_Z24, SURF_E, 64, ZB, 64, 16, 16);
    ldh_texture0(ZA, 0x85u | 0x20u, 16, 16, 64);                /* A8R8G8B8, linear */
    ldh_m(NV4097_SET_TEXTURE_CONTROL1, REMAP_HIGH_TO_LOW);
    ldh_draw(FP_TX, X32, 1, 0, ALWAYS);

    static uint8_t rgb[16 * 16 * 3];
    u32 w = 0, h = 0;
    char name[128];
    const int ok = ldh_read_rgb(SURF_E, file, rgb, 16, 16, &w, &h) == 0 && w == 16 && h == 16;
    ldh_check("surface E read back (16x16)", ok);
    if (!ok) return;
    int good = 0;
    printf("[" T "] %s, row 8:", what);
    for (u32 y = 0; y < 16; y++)
        for (u32 x = 0; x < 16; x++) {
            const uint8_t* p = rgb + (y * 16 + x) * 3;
            const float got = (float)((p[0] << 16) | (p[1] << 8) | p[2]) / 16777215.0f;
            const float want = left + (right - left) * (x + 0.5f) / 16.0f;
            if (y == 8) printf(" %.5f", got);
            good += fabsf(got - want) < 0.00001f;
        }
    printf("\n");
    snprintf(name, sizeof name, "%s (%d of 256 texels)", what, good);
    ldh_check(name, good == 256);
}

int main(void)
{
    if (ldh_init(T) != 0) return 2;
    rsx_test_fp_tex_r0_tc0(ldh_main + FP_TX, 0);
    rsx_test_fp_mov_r0_col0(ldh_main + FP_COL, RSX_TEST_FP_SWZ_IDENT);
    ldh_setup_quad(VTX, 1, 1, 0, 0);

    depth(-0.8f, 0.8f);                                         /* 0.1 to 0.9 */
    ldh_surface(FMT_ARGB_Z24, SURF_C, 64, ZA, 64, 16, 16);
    ldh_draw(FP_COL, X32, 1, 1, ALWAYS);                        /* A */
    read_back("depth_argb_1.ppm", 0.1f, 0.9f, "E holds ZA's 24 bits");   /* B */

    depth(0.0f, 0.0f);
    ldh_surface(FMT_ARGB_Z24, SURF_C, 64, ZA, 64, 16, 16);
    ldh_draw(FP_COL, X32, 1, 1, ALWAYS);                        /* C */
    read_back("depth_argb_2.ppm", 0.5f, 0.5f, "E holds the new depth");
    return ldh_done(T);
}

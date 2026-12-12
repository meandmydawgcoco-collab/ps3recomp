/* The Vulkan backend's depth_as_color and rectangle clears against what the
 * CPU says they must give, one submission per operation and with draw
 * batching. Needs a Vulkan device and glslang. */
#include "../rsx_vulkan_backend.c"
#include "../rsx_draw_engine.c"
#include <math.h>
u8* vm_base; u32 ppu_vm_size;
u32 cellGcmResolveLocated(int local, u32 offset) { (void)local; return offset; }
u32 cellGcmResolveIO(u32 offset) { return offset < ppu_vm_size ? offset : 0; }
void cellGcm_replay_display_buffers_to_engine(void) {}
static rsx_backend* fixture_backend;
void rsx_set_backend(rsx_backend* b) { fixture_backend = b; }
rsx_backend* rsx_get_backend(void) { return fixture_backend; }
static unsigned checks, failures;
#define CHECK(x, ...) do { checks++; if (x) printf("[PASS] "); else { failures++; printf("[FAIL] "); } \
                           printf(__VA_ARGS__); printf("\n"); } while (0)
static void put_env(const char* k, const char* v)
{
#ifdef _WIN32
    _putenv_s(k, v);
#else
    setenv(k, v, 1);
#endif
}

#define W 517u          /* odd: a DEPTH16 row ends mid-word */
#define H 403u
static float src[W * H];
static u8 px[W * H * 16];

static u32 next(void) { static u32 s = 0x1234567u; s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }

static void fill_source(u32 top)
{
    for (u32 i = 0; i < W * H; i++) {
        const u32 r = next();
        float f;
        switch (i % 6u) {
        case 0: f = (float)((double)(r & top) / top); break;                 /* a stored value    */
        case 1: f = (float)(((double)(r & top) + 0.5) / top); break;         /* between two       */
        case 2: { const u32 b = r % 0x3F800001u; memcpy(&f, &b, 4); break; } /* any float in 0..1 */
        case 3: f = 1.0f - (float)(r & 0xFFu) / 16777216.0f; break;          /* next to the far plane */
        case 4: f = (float)(r & 0xFFFu) / 268435456.0f; break;               /* next to the near plane */
        default: f = (r & 1u) ? 1.0f : 0.0f; break;
        }
        src[i] = f;
    }
}

static int put_depth(u32 depth)
{
    vk_eng_obj* z = vk_eng_get(depth, VK_ENG_DEPTH);
    vk_buffer b = { 0 };
    if (!z || vk_create_host_buffer(&b, sizeof src, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) return -1;
    memcpy(b.ptr, src, sizeof src);
    if (vk_begin()) return -1;
    vk_barrier_image(z->im.img, s_vk.depth_aspect, VK_IMAGE_LAYOUT_GENERAL);
    VkBufferImageCopy r = { .imageSubresource = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1 }, .imageExtent = { W, H, 1 } };
    pvkCmdCopyBufferToImage(s_vk.cmd, b.buf, z->im.img, VK_IMAGE_LAYOUT_GENERAL, 1, &r);
    const int rc = vk_submit_and_wait();
    vk_destroy_buffer(&b);
    return rc;
}

/* As the engine stores it (eng_zdepth_to_guest): round to nearest. */
static u32 word_for(float d, u32 top)
{
    return (u32)((double)d * (double)top + 0.5);
}

static void check_convert(u32 fmt, const char* what)
{
    const int d16 = fmt == RSX_TEX_FMT_DEPTH16;
    const u32 top = d16 ? 0xFFFFu : 0xFFFFFFu;
    const u32 z = vk_eng_depth_target_create(NULL, W, H);
    fill_source(top);
    CHECK(z && !put_depth(z), "%s: depth target filled", what);
    const u32 a = vk_eng_depth_as_color(NULL, z, W, H, fmt);
    CHECK(a != 0, "%s: converted", what);
    const u32 view = a ? vk_eng_surface_view(NULL, a, 0xAAE4u, fmt) : 0;
    CHECK(view != 0, "%s: a view of it can be taken", what);
    vk_eng_submit_and_wait(NULL, 0);
    vk_eng_obj* o = vk_eng_get(a, VK_ENG_COLOR);
    if (o) vk_eng_readback(NULL, a, 0, 0, W, H, px, W * o->bpp);
    u32 bad = 0, first = 0;
    for (u32 i = 0; o && i < W * H; i++) {
        const u32 v = word_for(src[i], top);
        u32 got;
        if (d16) { u16 t; memcpy(&t, px + i * 2u, 2); got = t; }
        else     got = ((u32)px[i * 4 + 3] << 16) | ((u32)px[i * 4] << 8) | px[i * 4 + 1] | ((u32)px[i * 4 + 2] << 24);
        if (got != v && !bad++) first = i;
    }
    CHECK(o && !bad, "%s: every one of %u texels exact (%u wrong, first at %u, depth %.9g)",
          what, W * H, bad, first, (double)src[first]);
    /* Taken again after the depth changed: the new depth, the old copy kept. */
    vk_eng_clear_depth_stencil(NULL, z, RSX_BE_CLEAR_DEPTH, 0.5f, 0);
    const u32 b = vk_eng_depth_as_color(NULL, z, 64, 32, fmt);
    vk_eng_texture_release(NULL, a);
    CHECK(b && b != a && vk_eng_get(b, VK_ENG_COLOR), "%s: a smaller second copy", what);
    if (b) {
        vk_eng_submit_and_wait(NULL, 0);
        vk_eng_readback(NULL, b, 0, 0, 64, 32, px, 64u * (d16 ? 2u : 4u));
        const u8 want[4] = { 0, 0, 0, 0x80 };
        u16 t; memcpy(&t, px, 2);
        CHECK(d16 ? t == 0x8000u : !memcmp(px, want, 4), "%s: it follows a clear to 0.5", what);
        vk_eng_texture_release(NULL, b);
    }
    vk_eng_depth_target_release(NULL, z);
}

static int color_rect_ok(u32 bpp, const void* in, const void* out, u32 x0, u32 y0, u32 x1, u32 y1)
{
    for (u32 y = 0; y < H; y++)
        for (u32 x = 0; x < W; x++)
            if (memcmp(px + (y * W + x) * bpp, (x >= x0 && x < x1 && y >= y0 && y < y1) ? in : out, bpp))
                return 0;
    return 1;
}

static void check_color_rect(void)
{
    const u32 s = vk_eng_color_target_create(NULL, RSX_BE_FMT_R8G8B8A8, W, H, NULL, 0);
    const float red[4] = { 1, 0, 0, 1 }, blue[4] = { 0, 0, 1, 0 };
    const u8 r8[4] = { 255, 0, 0, 255 }, b8[4] = { 0, 0, 255, 0 };
    vk_eng_clear_color(NULL, s, red);
    vk_eng_clear_color_rect(NULL, s, blue, 259, 10, 4000, 200);
    vk_eng_submit_and_wait(NULL, 0);
    vk_eng_readback(NULL, s, 0, 0, W, H, px, W * 4);
    CHECK(color_rect_ok(4, b8, r8, 259, 10, W, 210), "colour: only the rectangle is cleared, clamped to the target");
    vk_eng_clear_color_rect(NULL, s, red, W, 0, 4, 4);
    vk_eng_submit_and_wait(NULL, 0);
    vk_eng_readback(NULL, s, 0, 0, W, H, px, W * 4);
    CHECK(color_rect_ok(4, b8, r8, 259, 10, W, 210), "colour: a rectangle outside the target does nothing");
    vk_eng_color_target_release(NULL, s);

    const u32 f = vk_eng_color_target_create(NULL, RSX_BE_FMT_R16G16B16A16F, W, H, NULL, 0);
    const float hdr[4] = { 2, 0, 1, 1 }, zero[4] = { 0, 0, 0, 0 };
    const u16 h16[4] = { 0x4000, 0, 0x3C00, 0x3C00 }, z16[4] = { 0, 0, 0, 0 };
    vk_eng_clear_color(NULL, f, zero);
    vk_eng_clear_color_rect(NULL, f, hdr, 0, 0, 100, H);
    vk_eng_submit_and_wait(NULL, 0);
    vk_eng_readback(NULL, f, 0, 0, W, H, px, W * 8);
    CHECK(color_rect_ok(8, h16, z16, 0, 0, 100, H), "colour: an HDR target");
    vk_eng_color_target_release(NULL, f);
}

static void check_depth_rect(void)
{
    static float z[W * H];
    const u32 d = vk_eng_depth_target_create(NULL, W, H);
    vk_eng_clear_depth_stencil(NULL, d, RSX_BE_CLEAR_DEPTH | RSX_BE_CLEAR_STENCIL, 0.25f, 7);
    vk_eng_clear_depth_stencil_rect(NULL, d, RSX_BE_CLEAR_DEPTH, 1.0f, 0, 0, 100, 258, 50);
    vk_eng_clear_depth_stencil_rect(NULL, d, RSX_BE_CLEAR_STENCIL, 0.75f, 9, 0, 0, W, 60);
    vk_eng_submit_and_wait(NULL, 0);
    const int rc = vk_eng_depth_readback(NULL, d, 0, 0, W, H, z, W * 4);
    u32 bad = 0;
    for (u32 y = 0; y < H; y++)
        for (u32 x = 0; x < W; x++)
            bad += z[y * W + x] != ((x < 258 && y >= 100 && y < 150) ? 1.0f : 0.25f);
    CHECK(!rc && !bad, "depth: only the rectangle is cleared, and a stencil clear leaves depth alone (%u wrong)", bad);
    vk_eng_depth_target_release(NULL, d);
}

static int round_of(const char* name, int batched)
{
    put_env("VK_DRAW_BATCH", batched ? "1" : "0");
    s_eb.on = -1;
    if (rsx_vulkan_backend_init(256, 256, "depth as colour") != 0) { CHECK(0, "backend up"); return 1; }
    if (batched) vk_eb_on();                  /* the first draw decides; there is none here */
    printf("-- %s\n", name);
    CHECK(vk_eb_active() == batched, "batching is %s", batched ? "on" : "off");
    check_convert(RSX_TEX_FMT_A8R8G8B8, "A8R8G8B8");
    check_convert(RSX_TEX_FMT_DEPTH16, "DEPTH16");
    check_color_rect();
    check_depth_rect();
    rsx_vulkan_backend_shutdown();
    return 0;
}

int main(void)
{
    put_env("PS3RECOMP_RSX_ENGINE", "dispatch");
    put_env("PS3RECOMP_VK_GUEST_PROGRAMS", "1");
    vm_base = calloc(1, 1u << 20); ppu_vm_size = 1u << 20;
    round_of("one submission per operation", 0);
    round_of("batched", 1);
    printf("%u checks, %u failed (Vulkan depth as colour, rectangle clears)\n", checks, failures);
    return failures ? 1 : 0;
}

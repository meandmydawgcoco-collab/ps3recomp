/* What a port's own settings menu changes while the title runs. Everything
 * starts out as it is without a menu. Defined in libs/input/cellPad.c. */
#ifndef PS3EMU_HOST_OPTIONS_H
#define PS3EMU_HOST_OPTIONS_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* A pad as XInput reports it: buttons are XINPUT_GAMEPAD_*, up is positive. */
typedef struct {
    int      connected;
    uint16_t buttons;
    uint8_t  lt, rt;
    int16_t  lx, ly, rx, ry;
} ps3_host_pad;

/* What the title reads: buttons are CELL_PAD_CTRL_*, sticks 0-255 with 128 in
 * the middle and up at 0. */
typedef struct {
    int      connected;
    uint16_t buttons;
    uint8_t  lx, ly, rx, ry, l2, r2;
} ps3_pad_report;

typedef struct {
    volatile int vsync;             /* 1; 0: pictures are shown at once (Vulkan) */
    volatile int stretch;           /* 0: fit 16:9, 1: expand horizontal view for ultrawide */
    volatile int motion_enabled;    /* pass through DualSense motion sensors when the title asks */
    volatile int motion_sensitivity;/* percent, 100 is the DualSense sensor scale */
    volatile int rumble_percent;    /* 100 */
    volatile int volume_percent;    /* 100 */
    volatile int render_percent;    /* how large the title is drawn, in its own size; 0: 100 (Vulkan) */
    volatile int anisotropy;        /* 0: textures are filtered as the title asks, else up to 16 times (Vulkan) */
    volatile uint32_t pad_buttons;  /* what port 0 last held down: CELL_PAD DIGITAL2 << 8 | DIGITAL1 */
    /* Turns a host pad (port 0 also without one) into the title's, in place of
     * the fixed layout and the keyboard fallback. */
    void (*pad_map)(int port, const ps3_host_pad* pad, ps3_pad_report* out);
    /* A key pressed in the game's window: nonzero when it's dealt with. */
    int  (*key_down)(unsigned key);
    /* port 0's sticks as the title last read them, 0-255 with 128 in the middle */
    volatile uint8_t pad_lx, pad_ly, pad_rx, pad_ry;
    /* nonzero: a file the title opens is treated as missing */
    int  (*file_hidden)(const char* host_path);
    /* may write another file's path over the one a title is about to read */
    void (*file_instead)(char* host_path, size_t cap);
    /* may turn the real path a guest path came to into another one, for every kind of access: links to
     * folders on a system that has none */
    void (*path_link)(char* host_path, size_t cap);
    /* n bytes from pos of a file opened through sys_fs, on their way to the title */
    void (*file_read)(const char* host_path, uint64_t pos, void* bytes, size_t n);
} ps3_host_options;

extern ps3_host_options g_ps3_host_options;

/* The language the title is told, a CELL_SYSUTIL_LANG number (cellSysutil.c, PS3_LANG). */
int ps3_system_language(void);

#ifdef _WIN32
/* The Vulkan window (HWND) or NULL, whether it is full screen, and a request
 * to change that from any thread. */
void* rsx_vulkan_window_handle(void);
int   rsx_vulkan_window_fullscreen(void);
void  rsx_vulkan_window_set_fullscreen(int on);
#endif

#ifdef __cplusplus
}
#endif
#endif

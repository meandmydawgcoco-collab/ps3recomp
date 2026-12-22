/*
 * ps3recomp - Sony controllers on Windows, read straight from HID
 *
 * Windows' XInput sees Xbox pads only: a DualShock 4 or a DualSense needed DS4Windows (or Steam
 * Input) to pass for one. This reads them as Windows' own HID class driver hands their reports
 * out, with nothing to install: hid.dll / setupapi.dll are not even needed, the device paths
 * carry the vendor and product ids.
 *
 *   DualShock 4: 054C:05C4, 054C:09CC, 054C:0BA0 (USB adapter)   DualSense: 054C:0CE6, Edge 054C:0DF2
 *
 * Reports (what is read; output reports, rumble and the light bar, are not sent):
 *   0x01, DualShock 4 over USB or Bluetooth (Bluetooth's short report), DualSense over Bluetooth
 *         (its short report): LX LY RX RY, buttons x3, L2 R2 from byte 1
 *   0x01, DualSense over USB (64 bytes): LX LY RX RY L2 R2, a counter, buttons x3 from byte 1
 *   0x11, DualShock 4 over Bluetooth, full: the 0x01 layout from byte 3
 *   0x31, DualSense over Bluetooth, full: the DualSense USB layout from byte 2
 * Buttons: [0] low nibble the d-pad (0 up, clockwise to 7, 8 none), 0x10 Square, 0x20 Cross,
 * 0x40 Circle, 0x80 Triangle; [1] L1 R1 L2 R2 Share/Create Options L3 R3; [2] PS, touchpad click.
 *
 * Each pad is turned into the XINPUT_STATE an Xbox pad would give (Cross = A, Circle = B, Square = X,
 * Triangle = Y, Share or the touchpad = Back, Options = Start), so the rest of cellPad and a port's
 * own layout and menu treat both the same. They fill the slots XInput leaves empty, in the order
 * they were found. PS3RECOMP_NO_SONY_HID=1 turns this off (if DS4Windows also shows the same pad as
 * an Xbox one, the game would see two players).
 *
 * Included by cellPad.c's XInput backend only.
 */
#ifndef PS3RECOMP_PAD_SONY_WIN_H
#define PS3RECOMP_PAD_SONY_WIN_H

#include <windows.h>
#include <wchar.h>
#include <wctype.h>
#ifndef SONY_PARSE_ONLY
#include <setupapi.h>   /* types only: setupapi.dll is loaded at run time */
#endif

#define SONY_MAX 4
#define SONY_RESCAN_MS 2000

typedef struct {
    HANDLE         h;                 /* INVALID_HANDLE_VALUE: free */
    wchar_t        path[512];
    int            dualsense;
    volatile LONG  alive;             /* the reader thread runs */
    volatile LONG  seen;              /* a report came */
    CRITICAL_SECTION lock;
    XINPUT_STATE   state;
    short          motion[6];          /* DualSense gyro xyz, then accelerometer xyz */
    int            motion_seen;
    int            motion_report_logged;
    ULONGLONG      motion_diag_at;
    short          motion_zero[3];
    int            motion_calibrated;
} sony_pad;

static sony_pad s_sony[SONY_MAX];
static volatile LONG s_sony_on = -1;

/* --- reports -> XINPUT_STATE (no Windows calls: tests/test_pad_sony.c runs it anywhere) ------ */

static short sony_axis(unsigned char v, int flip)
{
    int d = (int)v - 128;             /* -128..127 */
    if (flip) d = -d - 1;             /* HID down is 255, XInput down is negative: -128..127 again */
    int s = d >= 0 ? d * 32767 / 127 : d * 256;   /* 127 -> 32767, -128 -> -32768 */
    if (s > 32767) s = 32767;
    if (s < -32768) s = -32768;
    return (short)s;
}

/* 1 when the report was one it knows; the state is then the pad as an Xbox pad */
static int sony_parse(const unsigned char* r, size_t n, int dualsense, XINPUT_STATE* out)
{
    const unsigned char *sticks, *btn, *trig;
    if (n < 10) return 0;
    if (r[0] == 0x01 && dualsense && n >= 64) {      /* DualSense USB */
        sticks = r + 1; trig = r + 5; btn = r + 8;
    } else if (r[0] == 0x31 && n >= 13) {                           /* DualSense Bluetooth, full */
        sticks = r + 2; trig = r + 6; btn = r + 9;
    } else if (r[0] == 0x11 && n >= 12) {                           /* DualShock 4 Bluetooth, full */
        sticks = r + 3; btn = r + 7; trig = r + 10;
    } else if (r[0] == 0x01) {                                      /* DS4 any, DualSense BT short */
        sticks = r + 1; btn = r + 5; trig = r + 8;
    } else {
        return 0;
    }
    WORD w = 0;
    switch (btn[0] & 0x0F) {
    case 0: w |= XINPUT_GAMEPAD_DPAD_UP; break;
    case 1: w |= XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_RIGHT; break;
    case 2: w |= XINPUT_GAMEPAD_DPAD_RIGHT; break;
    case 3: w |= XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_RIGHT; break;
    case 4: w |= XINPUT_GAMEPAD_DPAD_DOWN; break;
    case 5: w |= XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT; break;
    case 6: w |= XINPUT_GAMEPAD_DPAD_LEFT; break;
    case 7: w |= XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_LEFT; break;
    default: break;
    }
    if (btn[0] & 0x10) w |= XINPUT_GAMEPAD_X;              /* Square */
    if (btn[0] & 0x20) w |= XINPUT_GAMEPAD_A;              /* Cross */
    if (btn[0] & 0x40) w |= XINPUT_GAMEPAD_B;              /* Circle */
    if (btn[0] & 0x80) w |= XINPUT_GAMEPAD_Y;              /* Triangle */
    if (btn[1] & 0x01) w |= XINPUT_GAMEPAD_LEFT_SHOULDER;
    if (btn[1] & 0x02) w |= XINPUT_GAMEPAD_RIGHT_SHOULDER;
    if (btn[1] & 0x10) w |= XINPUT_GAMEPAD_BACK;           /* Share / Create */
    if (btn[1] & 0x20) w |= XINPUT_GAMEPAD_START;          /* Options */
    if (btn[1] & 0x40) w |= XINPUT_GAMEPAD_LEFT_THUMB;
    if (btn[1] & 0x80) w |= XINPUT_GAMEPAD_RIGHT_THUMB;
    if (btn[2] & 0x02) w |= XINPUT_GAMEPAD_BACK;           /* touchpad click */
    memset(out, 0, sizeof *out);
    out->Gamepad.wButtons = w;
    out->Gamepad.bLeftTrigger = trig[0];
    out->Gamepad.bRightTrigger = trig[1];
    out->Gamepad.sThumbLX = sony_axis(sticks[0], 0);
    out->Gamepad.sThumbLY = sony_axis(sticks[1], 1);
    out->Gamepad.sThumbRX = sony_axis(sticks[2], 0);
    out->Gamepad.sThumbRY = sony_axis(sticks[3], 1);
    return 1;
}

/* DualSense report sensor fields (little endian), following Sony's common USB/BT report layout. */
static int sony_parse_motion(const unsigned char* r, size_t n, short out[6])
{
    size_t off;
    if (r[0] == 0x01 && n >= 64) off = 16;       /* USB report ID + common report */
    else if (r[0] == 0x31 && n >= 30) off = 17;  /* Bluetooth ID and sequence, then the same common report */
    else return 0;
    for (int i = 0; i < 6; i++) {
        const unsigned p = (unsigned)off + (unsigned)i * 2;
        out[i] = (short)((unsigned)r[p] | ((unsigned)r[p + 1] << 8));
    }
    return 1;
}

typedef BOOLEAN (WINAPI *sony_hid_get_feature_fn)(HANDLE, PVOID, ULONG);

static int sony_path_is_bluetooth(const wchar_t* path)
{
    wchar_t lower[512];
    size_t i = 0;
    for (; path[i] && i + 1 < sizeof lower / sizeof lower[0]; i++) lower[i] = (wchar_t)towlower(path[i]);
    lower[i] = 0;
    return wcsstr(lower, L"vid&0002054c") != NULL;
}

/* A Bluetooth DualSense starts with short reports that omit its IMU. Reading
 * feature report 0x05 switches it to full report 0x31, which carries gyro/accel. */
static int sony_enable_full_report(HANDLE h)
{
    static HMODULE hid;
    static sony_hid_get_feature_fn get_feature;
    if (!hid) {
        hid = LoadLibraryExW(L"hid.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (hid) get_feature = (sony_hid_get_feature_fn)(void (*)(void))GetProcAddress(hid, "HidD_GetFeature");
    }
    if (!get_feature) return 0;
    unsigned char feature[41] = { 0x05 };
    return get_feature(h, feature, sizeof feature) != FALSE;
}

/* the vendor and product out of a HID device path: "...vid_054c&pid_09cc..." (USB) or
 * "..._vid&0002054c_pid&09cc..." (Bluetooth); 0 when it isn't a Sony pad, 1 a DS4, 2 a DualSense */
static int sony_kind(const wchar_t* path)
{
    wchar_t low[512];
    size_t k = 0;
    for (; path[k] && k + 1 < 512; k++) low[k] = (wchar_t)towlower(path[k]);
    low[k] = 0;
    const wchar_t* v = wcsstr(low, L"vid");
    const wchar_t* p = wcsstr(low, L"pid");
    if (!v || !p || p < v) return 0;
    const wchar_t* s = wcsstr(v, L"054c");
    if (!s || s > p) return 0;
    p += 3;
    while (*p == L'_' || *p == L'&') p++;
    unsigned pid = 0;
    for (int d = 0; d < 4; d++) {
        wchar_t c = p[d];
        unsigned x = (c >= L'0' && c <= L'9') ? (unsigned)(c - L'0')
                   : (c >= L'a' && c <= L'f') ? (unsigned)(c - L'a' + 10) : 99;
        if (x > 15) return 0;
        pid = pid * 16 + x;
    }
    switch (pid) {
    case 0x05C4: case 0x09CC: case 0x0BA0: return 1;
    case 0x0CE6: case 0x0DF2: return 2;
    default: return 0;
    }
}

#ifndef SONY_PARSE_ONLY

static DWORD WINAPI sony_reader(LPVOID arg)
{
    sony_pad* p = (sony_pad*)arg;
    unsigned char buf[600];
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(p->h, buf, sizeof buf, &got, NULL)) break;   /* unplugged */
        XINPUT_STATE s;
        if (!sony_parse(buf, got, p->dualsense, &s)) continue;
        short motion[6];
        const int has_motion = p->dualsense && sony_parse_motion(buf, got, motion);
        EnterCriticalSection(&p->lock);
        s.dwPacketNumber = p->state.dwPacketNumber + 1;
        p->state = s;
        if (has_motion) {
            memcpy(p->motion, motion, sizeof motion); p->motion_seen = 1;
            if (!p->motion_calibrated) {
                for (int axis = 0; axis < 3; axis++) p->motion_zero[axis] = motion[axis + 3];
                p->motion_calibrated = 1;
            }
            if (!p->motion_report_logged) {
                printf("[cellPad] DualSense motion report active (0x%02X, %lu bytes)\n", buf[0], (unsigned long)got);
                p->motion_report_logged = 1;
            }
        }
        LeaveCriticalSection(&p->lock);
        InterlockedExchange(&p->seen, 1);
    }
    printf("[cellPad] %s unplugged\n", p->dualsense ? "DualSense" : "DualShock 4");
    CloseHandle(p->h);
    EnterCriticalSection(&p->lock);
    p->h = INVALID_HANDLE_VALUE;
    p->path[0] = 0;
    LeaveCriticalSection(&p->lock);
    InterlockedExchange(&p->seen, 0);
    InterlockedExchange(&p->alive, 0);
    return 0;
}

typedef HDEVINFO (WINAPI *sony_getclassdevs_fn)(const GUID*, PCWSTR, HWND, DWORD);
typedef BOOL (WINAPI *sony_enumif_fn)(HDEVINFO, PSP_DEVINFO_DATA, const GUID*, DWORD, PSP_DEVICE_INTERFACE_DATA);
typedef BOOL (WINAPI *sony_ifdetail_fn)(HDEVINFO, PSP_DEVICE_INTERFACE_DATA, PSP_DEVICE_INTERFACE_DETAIL_DATA_W, DWORD, PDWORD, PSP_DEVINFO_DATA);
typedef BOOL (WINAPI *sony_destroy_fn)(HDEVINFO);

static void sony_open(const wchar_t* path, int kind)
{
    for (int i = 0; i < SONY_MAX; i++)
        if (s_sony[i].alive && wcscmp(s_sony[i].path, path) == 0) return;   /* already read */
    for (int i = 0; i < SONY_MAX; i++) {
        sony_pad* p = &s_sony[i];
        if (p->alive) continue;
        HANDLE h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE)
            h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) return;   /* someone holds it alone (DS4Windows' exclusive mode) */
        EnterCriticalSection(&p->lock);
        p->h = h;
        wcsncpy(p->path, path, 511);
        p->path[511] = 0;
        p->dualsense = kind == 2;
        memset(&p->state, 0, sizeof p->state);
        memset(p->motion, 0, sizeof p->motion);
        memset(p->motion_zero, 0, sizeof p->motion_zero);
        p->motion_seen = p->motion_calibrated = p->motion_report_logged = 0;
        p->motion_diag_at = 0;
        if (p->dualsense && sony_path_is_bluetooth(path)) {
            const int enabled = sony_enable_full_report(h);
            printf("[cellPad] DualSense Bluetooth full motion report request: %s\n", enabled ? "sent" : "failed");
        }
        LeaveCriticalSection(&p->lock);
        InterlockedExchange(&p->alive, 1);
        HANDLE t = CreateThread(NULL, 64 * 1024, sony_reader, p, 0, NULL);
        if (!t) { CloseHandle(h); p->h = INVALID_HANDLE_VALUE; InterlockedExchange(&p->alive, 0); return; }
        CloseHandle(t);
        printf("[cellPad] %s found; buttons and sticks mapped to PS3 controls\n", kind == 2 ? "DualSense" : "DualShock 4");
        return;
    }
}

/* looks for Sony pads plugged in since the last look; on its own thread, every SONY_RESCAN_MS */
static void sony_scan(void)
{
    static HMODULE m;
    static sony_getclassdevs_fn getdevs;
    static sony_enumif_fn enumif;
    static sony_ifdetail_fn detail;
    static sony_destroy_fn destroy;
    /* the HID class's interface GUID, HidD_GetHidGuid's answer */
    static const GUID hid = { 0x4D1E55B2, 0xF16F, 0x11CF, { 0x88, 0xCB, 0x00, 0x11, 0x11, 0x00, 0x00, 0x30 } };
    if (!m) {
        m = LoadLibraryExW(L"setupapi.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!m) return;
        getdevs = (sony_getclassdevs_fn)(void (*)(void))GetProcAddress(m, "SetupDiGetClassDevsW");
        enumif  = (sony_enumif_fn)(void (*)(void))GetProcAddress(m, "SetupDiEnumDeviceInterfaces");
        detail  = (sony_ifdetail_fn)(void (*)(void))GetProcAddress(m, "SetupDiGetDeviceInterfaceDetailW");
        destroy = (sony_destroy_fn)(void (*)(void))GetProcAddress(m, "SetupDiDestroyDeviceInfoList");
    }
    if (!getdevs || !enumif || !detail || !destroy) return;
    HDEVINFO set = getdevs(&hid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return;
    SP_DEVICE_INTERFACE_DATA ifd;
    ifd.cbSize = sizeof ifd;
    union { SP_DEVICE_INTERFACE_DETAIL_DATA_W d; unsigned char raw[sizeof(DWORD) + 512 * sizeof(wchar_t)]; } u;
    for (DWORD k = 0; enumif(set, NULL, &hid, k, &ifd); k++) {
        u.d.cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!detail(set, &ifd, &u.d, sizeof u, NULL, NULL)) continue;
        const int kind = sony_kind(u.d.DevicePath);
        if (kind) sony_open(u.d.DevicePath, kind);
    }
    destroy(set);
}

static DWORD WINAPI sony_watch(LPVOID arg)
{
    (void)arg;
    for (;;) {
        sony_scan();
        Sleep(SONY_RESCAN_MS);
    }
}

static void sony_start(void)
{
    if (InterlockedCompareExchange(&s_sony_on, 0, -1) != -1) return;
    const char* off = getenv("PS3RECOMP_NO_SONY_HID");
    if (off && *off && *off != '0') { printf("[cellPad] Sony pads over HID: off\n"); return; }
    for (int i = 0; i < SONY_MAX; i++) {
        s_sony[i].h = INVALID_HANDLE_VALUE;
        InitializeCriticalSection(&s_sony[i].lock);
    }
    InterlockedExchange(&s_sony_on, 1);
    HANDLE t = CreateThread(NULL, 64 * 1024, sony_watch, NULL, 0, NULL);
    if (t) CloseHandle(t);
}

/* the n-th Sony pad that has sent a report (0 first); 0 when there are fewer */
static int sony_get(int n, XINPUT_STATE* out)
{
    if (s_sony_on != 1) return 0;
    for (int i = 0; i < SONY_MAX; i++) {
        sony_pad* p = &s_sony[i];
        if (!p->alive || !p->seen) continue;
        if (n-- > 0) continue;
        EnterCriticalSection(&p->lock);
        *out = p->state;
        LeaveCriticalSection(&p->lock);
        return 1;
    }
    return 0;
}

static int sony_get_motion(int n, int out[6])
{
    if (s_sony_on != 1) return 0;
    for (int i = 0; i < SONY_MAX; i++) {
        sony_pad* p = &s_sony[i];
        if (!p->alive || !p->seen) continue;
        EnterCriticalSection(&p->lock);
        const int ok = p->dualsense && p->motion_seen;
        if (!ok) { LeaveCriticalSection(&p->lock); continue; }
        if (n-- > 0) { LeaveCriticalSection(&p->lock); continue; }
        for (int axis = 0; axis < 3; axis++) out[axis] = p->motion[axis];
        for (int axis = 0; axis < 3; axis++) out[axis + 3] = (int)p->motion[axis + 3] - p->motion_zero[axis];
        LeaveCriticalSection(&p->lock);
        return 1;
    }
    return 0;
}

/* is any Sony pad in use: a port shows PlayStation button names then */
static int sony_any(void)
{
    XINPUT_STATE s;
    return sony_get(0, &s);
}

#endif /* SONY_PARSE_ONLY */
#endif /* PS3RECOMP_PAD_SONY_WIN_H */

/* PS3_CLOCK_BOOT_S: the timebase and the system time start as on a console
 * that has been up that long, together, at the host's rate; and
 * sys_time_get_current_time is the calendar clock. Run with the seconds as the
 * argument, or without one for the default (both count from host boot). */
#include "../runtime/syscalls/sys_timer.h"
#include "../runtime/platform/win32_compat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

uint8_t* vm_base;
extern uint64_t ps3_system_time_us(void);
int64_t sys_time_get_current_time(ppu_context* ctx);

static int fails;
#define CHECK(c, ...) do { printf((c) ? "[PASS] " : "[FAIL] "); printf(__VA_ARGS__); printf("\n"); fails += !(c); } while (0)

static double be64_at(uint32_t a)
{
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v = v << 8 | vm_base[a + i];
    return (double)v;
}

int main(int argc, char** argv)
{
    const double boot = argc > 1 ? atof(argv[1]) : 0;
    if (argc > 1) {
#ifdef _WIN32
        _putenv_s("PS3_CLOCK_BOOT_S", argv[1]);
#else
        setenv("PS3_CLOCK_BOOT_S", argv[1], 1);
#endif
    }
    const double tb0 = (double)ppu_timebase_now() / PS3_TIMEBASE_FREQ, us0 = ps3_system_time_us() / 1e6;
    const uint64_t h0 = GetTickCount64();
    Sleep(300);
    const double tb1 = (double)ppu_timebase_now() / PS3_TIMEBASE_FREQ, us1 = ps3_system_time_us() / 1e6;
    const double host = (GetTickCount64() - h0) / 1000.0;
    printf("starts at %.3f s\n", tb0);
    if (argc > 1) CHECK(tb0 >= boot && tb0 < boot + 8.5, "the guest has been up %s s, and up to 8 more", argv[1]);
    CHECK(us0 - tb0 > -0.001 && us0 - tb0 < 0.01 && us1 - tb1 > -0.001 && us1 - tb1 < 0.01,
          "the timebase and the system time agree");
    CHECK(tb1 - tb0 > host - 0.05 && tb1 - tb0 < host + 0.05, "they run at the host's rate (%.3f s, host %.3f s)", tb1 - tb0, host);

    vm_base = calloc(1, 0x1000);
    ppu_context ctx;
    memset(&ctx, 0, sizeof ctx);
    ctx.gpr[3] = 0x100; ctx.gpr[4] = 0x108;
    const double rc = (double)sys_time_get_current_time(&ctx);
    const double off = be64_at(0x100) - (double)time(NULL);
    CHECK(rc == 0 && off >= -1 && off <= 1 && be64_at(0x108) < 1e9, "the current time is the calendar's (%.0f s off)", off);
    return fails != 0;
}

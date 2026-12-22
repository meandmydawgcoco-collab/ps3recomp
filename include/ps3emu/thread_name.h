/*
 * ps3_thread_name: name the calling host thread ("ppu main", "spu <group>:0",
 * "audio mix", ...), so a debugger, a profiler or a per-thread CPU table can
 * tell the guest's PPU and SPU threads and the runtime's own threads apart.
 *
 * The OS name is Windows only for now: SetThreadDescription (Windows 10 1607
 * and later) is looked up at run time, so older systems just skip it;
 * pthread_setname_np needs _GNU_SOURCE on glibc before the first pthread.h,
 * which a header included this late cannot promise. Everywhere, the name is
 * also the thread's track in a PS3RECOMP_TRACE timeline (ps3_trace.h).
 */
#ifndef PS3EMU_THREAD_NAME_H
#define PS3EMU_THREAD_NAME_H

#include <stdarg.h>
#include <stdio.h>
#include "ps3emu/ps3_trace.h"

#ifdef _WIN32
#include <windows.h>

static inline void ps3_thread_name(const char* fmt, ...)
{
    typedef HRESULT (WINAPI *set_desc_fn)(HANDLE, PCWSTR);
    static set_desc_fn set_desc;
    static int looked_up;
    if (!looked_up) {
        set_desc = (set_desc_fn)(void*)GetProcAddress(GetModuleHandleA("kernel32.dll"),
                                                      "SetThreadDescription");
        looked_up = 1;
    }
    if (!set_desc && !ps3_trace_on()) return;
    char s[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    ps3_trace_thread_name(s);
    if (!set_desc) return;
    WCHAR w[64];
    int i = 0;
    for (; s[i] && i < 63; i++) w[i] = (WCHAR)(unsigned char)s[i];
    w[i] = 0;
    set_desc(GetCurrentThread(), w);
}
#else
#ifdef LBP_PS5
#include <pthread.h>
#include <pthread_np.h>
#include <time.h>
/* each named thread's CPU clock, for the heartbeat's busiest-threads line (ps5/lbp_entry.c keeps the table): a clock
 * id names the thread by its number, so reading one whose thread has ended fails instead of touching freed memory */
#ifdef __cplusplus
extern "C" {
#endif
void lbp_ps5_thread_clock(clockid_t clock, const char* name);
#ifdef __cplusplus
}
#endif
#endif
static inline void ps3_thread_name(const char* fmt, ...)
{
#ifdef LBP_PS5
    char s[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    pthread_set_name_np(pthread_self(), s);
    clockid_t clock;
    if (pthread_getcpuclockid(pthread_self(), &clock) == 0) lbp_ps5_thread_clock(clock, s);
    if (ps3_trace_on()) ps3_trace_thread_name(s);
#else
    if (!ps3_trace_on()) return;
    char s[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    ps3_trace_thread_name(s);
#endif
}
#endif

#endif /* PS3EMU_THREAD_NAME_H */

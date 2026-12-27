/*
 * rsx_vertex_remap_build against a plain search: random reference lists (ids
 * close together, far apart, mixed base indices, all alike, all different) must
 * keep the first of each reference, in order, and number the occurrences by it.
 *
 * Build (from the repo root):
 *   clang -std=gnu17 -O2 -march=x86-64-v2 -I include -I libs/video -o /tmp/test_vertex_remap \
 *     libs/video/tests/test_vertex_remap.c libs/video/rsx_vertex_compact.c libs/video/rsx_dispatch.c
 */
#include "rsx_vertex_compact.h"

#include <stdio.h>
#include <string.h>

static u32 rnd(void)
{
    static unsigned long long s = 0x9E3779B97F4A7C15ull;
    s ^= s << 13; s ^= s >> 7; s ^= s << 17;
    return (u32)(s >> 16);
}

int main(void)
{
    enum { MOST = 700, RUNS = 20000 };
    static rsx_vertex_ref refs[MOST], source[MOST], want[MOST];
    static u32 number[MOST];
    rsx_vertex_remap remap;
    memset(&remap, 0, sizeof remap);
    int fails = 0, direct = 0;
    for (int run = 0; run < RUNS; run++) {
        const u32 count = 1 + rnd() % MOST;
        const u32 kind = rnd() % 5, start = rnd() % 3 ? rnd() % 5000 : 0xFFFFFFFFu - 2000u;
        for (u32 i = 0; i < count; i++) {
            source[i].vertex_id = kind == 0 ? rnd() : kind == 1 ? start + i : kind == 2 ? start
                                                    : start + rnd() % (1 + count / 3);
            source[i].base_index = kind == 4 ? rnd() % 3 : 7;
        }
        /* Near the end of its numbers a table starts over. */
        if (run % 97 == 0 && remap.direct) remap.direct_next = 0xFFFFFFFFu - rnd() % 900;
        u32 n = 0;
        for (u32 i = 0; i < count; i++) {
            u32 k = 0;
            while (k < n && (want[k].vertex_id != source[i].vertex_id ||
                             want[k].base_index != source[i].base_index)) k++;
            if (k == n) want[n++] = source[i];
            number[i] = k;
        }
        memcpy(refs, source, sizeof refs);
        const u32 before = remap.direct_next;
        u32 unique = 0;
        const int ok = rsx_vertex_remap_build(&remap, refs, count, &unique);
        direct += remap.direct_next != before;
        int same = ok && unique == n && !memcmp(refs, want, n * sizeof *refs);
        for (u32 i = 0; same && i < count; i++) same = rsx_vertex_remap_index(&remap, i) == number[i];
        if (!same && fails++ < 5) printf("FAIL run %d kind %u count %u: %u unique, want %u\n", run, kind, count, unique, n);
    }
    rsx_vertex_remap_destroy(&remap);
    printf("test_vertex_remap: %d runs, %d by table, %d failure(s)\n", RUNS, direct, fails);
    return fails || direct < RUNS / 4 || direct == RUNS;
}

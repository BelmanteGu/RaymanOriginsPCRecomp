/* Online co-op groundwork: what the game must see the same on every PC for lockstep (each PC runs its own game and
 * only the pads travel), and the tool that measures whether it does.
 *
 * What it does now:
 *  - USF_VCLOCK=1: a virtual clock. QueryPerformanceCounter, GetTickCount, timeGetTime and GetSystemTimeAsFileTime
 *    answer frame * 1/60 s (plus a tiny step per call on the game thread, so a wait loop inside one frame still sees
 *    time pass), instead of the host's clock. Two runs with the same input then see the same times.
 *  - USF_STATEHASH=<file>: after every presented frame, writes "frame hash" (FNV-1a 64 of the game's .data) and, to
 *    <file>.pages, the hash of each 4 KiB page of .data (binary, NPAGES x 8 bytes a frame), so two runs can be
 *    compared (tools/netplay/statediff.py) and the first page that differs found.
 * What it does not do (yet): networking, the heap's state.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hle.h"
#include "d3d9/d3d9.h"

#define DATA_LO 0x00A83000u                  /* .data, from the PE headers (bss included, up to .rsrc) */
#define DATA_HI 0x00B02000u
#define NPAGES ((DATA_HI - DATA_LO) / 4096u)

/* ---- the virtual clock ---- */
static int vclock = -1;
static __thread uint32_t vcalls;               /* calls in this frame, per thread */
static __thread uint32_t vframe = 0xFFFFFFFFu;

int net_vclock(void) {
    if (vclock < 0) vclock = getenv("USF_VCLOCK") != NULL;
    return vclock;
}
/* the time in 100 ns units since start */
uint64_t net_vtime100ns(void) {
    uint32_t f = g_dev.frames;
    if (f != vframe) { vframe = f; vcalls = 0; }
    vcalls++;
    return (uint64_t)f * 10000000ull / 60ull + (uint64_t)vcalls * 10ull;   /* + 1 us per call */
}

/* ---- the per-frame state hash ---- */
static uint64_t fnv(const uint8_t *p, size_t n, uint64_t h) {
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001B3ull; }
    return h;
}

void net_after_present(void);
void net_after_present(void) {
    static int on = -1;
    static FILE *f, *fp;
    if (on < 0) {
        const char *p = getenv("USF_STATEHASH");
        on = p != NULL;
        if (on) {
            char pn[1024];
            snprintf(pn, sizeof pn, "%s.pages", p);
            f = fopen(p, "w");
            fp = fopen(pn, "wb");
            if (!f || !fp) on = 0;
        }
    }
    if (!on) return;
    uint64_t pages[NPAGES], all = 0xCBF29CE484222325ull;
    for (uint32_t i = 0; i < NPAGES; i++) {
        pages[i] = fnv(HOST(DATA_LO + i * 4096u), 4096, 0xCBF29CE484222325ull);
        all = fnv((const uint8_t *)&pages[i], 8, all);
    }
    fprintf(f, "%u %016llx\n", g_dev.frames, (unsigned long long)all);
    fwrite(pages, 8, NPAGES, fp);
    if ((g_dev.frames & 63) == 0) { fflush(f); fflush(fp); }
}

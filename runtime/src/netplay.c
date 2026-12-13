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
 *  - USF_STATEDUMP=<f1,f2,...>: the whole .data at those frames, to <USF_STATEHASH>.<frame> (raw), for statediff.py's
 *    word-by-word comparison. USF_STOPFRAME=<n>: the process ends right after frame n (tests).
 * The session itself (USF_NET) is netplay_session.c.
 * What it does not do: the heap's state.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "hle.h"
#include "d3d9/d3d9.h"
#include "netplay.h"

#define DATA_LO 0x00A83000u                  /* .data, from the PE headers (bss included, up to .rsrc) */
#define DATA_HI 0x00B02000u
#define NPAGES ((DATA_HI - DATA_LO) / 4096u)

/* ---- the virtual clock ----
 * Per thread: the frame's start (frame * 1/60 s) + what this thread spent in it: 1 us per clock read and the length
 * of each Sleep (so "sleep until X ms have passed" loops end). Never goes back for a thread. */
static int vclock = -1;
static __thread uint64_t voff, vlast;          /* 100 ns units */
static __thread uint32_t vframe = 0xFFFFFFFFu;

int net_vclock(void) {
    if (vclock < 0) vclock = getenv("USF_VCLOCK") != NULL;
    return vclock;
}
static uint64_t vnow(void) {
    uint32_t f = g_dev.frames;
    if (f != vframe) { vframe = f; voff = 0; }
    uint64_t t = (uint64_t)f * 10000000ull / 60ull + voff;
    if (t <= vlast) t = vlast + 1;
    return vlast = t;
}
uint64_t net_vtime100ns(void) { voff += 10; return vnow(); }   /* a clock read: + 1 us */
void net_vsleep(uint32_t ms);
void net_vsleep(uint32_t ms) { if (net_vclock()) voff += (uint64_t)(ms ? ms : 0) * 10000ull + 10; }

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
    net_frame();                                         /* the session's lockstep (netplay_session.c) */
    { void net_menu_tick(void); net_menu_tick(); }       /* the online menu: rooms, input (netplay_menu.c) */
    static int stop = -1;
    if (stop < 0) stop = getenv("USF_STOPFRAME") ? atoi(getenv("USF_STOPFRAME")) : 0;
    if (stop && g_dev.frames >= (uint32_t)stop) {
        if (f) { fflush(f); fflush(fp); }
        fprintf(stderr, "usf: USF_STOPFRAME %d reached\n", stop);
        _exit(0);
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
    const char *dl = getenv("USF_STATEDUMP");
    char key[16];
    snprintf(key, sizeof key, "%u", g_dev.frames);
    for (const char *q = dl; q && *q;) {                 /* is this frame in the comma list? */
        size_t n = strcspn(q, ",");
        if (n == strlen(key) && !memcmp(q, key, n)) {
            char dn[1024];
            snprintf(dn, sizeof dn, "%s.%u", getenv("USF_STATEHASH"), g_dev.frames);
            FILE *d = fopen(dn, "wb");
            if (d) { fwrite(HOST(DATA_LO), 1, DATA_HI - DATA_LO, d); fclose(d); }
            break;
        }
        q += n + (q[n] == ',');
    }
}

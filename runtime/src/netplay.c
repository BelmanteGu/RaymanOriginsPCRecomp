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
 * Per thread, a time that only goes forward: 1 us per clock read, each Sleep's length, and never behind the current
 * frame's start (frame * 1/60 s). The game thread (the one that presents) does not really sleep while its time is
 * at most a frame ahead: that is the engine's own frame limiter waiting for its next frame (with real sleeps it was
 * ~16 ms more on every frame: 22 fps instead of 60); the port's pacer (game_pace) keeps the real rate. Longer waits
 * (for another thread) really sleep. */
#define VPERIOD (10000000ull / 60ull)                /* 100 ns units */
static int vclock = -1;
static __thread uint64_t vt;
static __thread int game_thread;

int net_vclock(void) {
    if (vclock < 0) vclock = getenv("USF_VCLOCK") != NULL;
    return vclock;
}
static uint64_t vbase(void) {
    uint64_t f0 = (uint64_t)g_dev.frames * VPERIOD;
    if (vt < f0) vt = f0;
    return vt;
}
uint64_t net_vtime100ns(void) { vbase(); return vt += 10; }   /* a clock read: + 1 us */
/* Sleep: returns 1 = skip the real sleep */
int net_vsleep(uint32_t ms);
int net_vsleep(uint32_t ms) {
    if (!net_vclock()) return 0;
    vbase();
    vt += (uint64_t)ms * 10000ull + 10;
    return game_thread && vt <= ((uint64_t)g_dev.frames + 2) * VPERIOD;
}

/* ---- the game's other threads: how many are working (not waiting) ----
 * Online, each frame begins only once they all wait (netplay_session.c): a level's loading then ends before the same
 * frame on every PC, however fast each one loads; otherwise one game started the level frames before the other. */
static int busy_workers;
static __thread int is_worker;
void net_worker_start(void);
void net_worker_start(void) { is_worker = 1; __atomic_add_fetch(&busy_workers, 1, __ATOMIC_SEQ_CST); }
void net_worker_end(void);
void net_worker_end(void) { if (is_worker) __atomic_sub_fetch(&busy_workers, 1, __ATOMIC_SEQ_CST); is_worker = 0; }
void net_block_begin(void);
void net_block_begin(void) { if (is_worker) __atomic_sub_fetch(&busy_workers, 1, __ATOMIC_SEQ_CST); }
void net_block_end(void);
void net_block_end(void) { if (is_worker) __atomic_add_fetch(&busy_workers, 1, __ATOMIC_SEQ_CST); }
int net_busy_workers(void);
int net_busy_workers(void) { return __atomic_load_n(&busy_workers, __ATOMIC_SEQ_CST); }

/* ---- the per-frame state hash ---- */
static uint64_t fnv(const uint8_t *p, size_t n, uint64_t h) {
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 0x100000001B3ull; }
    return h;
}

void net_after_present(void);
void net_after_present(void) {
    game_thread = 1;                                     /* (net_vsleep) */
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

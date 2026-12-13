/* Online co-op: every player runs their own game on their own PC; only the pads travel (lockstep). To each game the
 * remote players are just more XInput pads, so the game's own local co-op does the rest.
 *
 * How:
 *  - USF_NET=host[:port] or USF_NET=join:<address>[:port] (port 7777). The host also takes USF_NET_PLAYERS (2-4,
 *    default 2) and USF_NET_DELAY (input delay in frames, 1-30, default 3).
 *  - Before the game starts, the clients connect to the host (TCP, no Nagle; star: the host relays). The host decides:
 *    each client gets its player slot (host = pad 0, clients = pads 1..3), the frame rate, and the host's saves and
 *    registry, written to <data>/netplay; the client's drive_c (its saves) is that folder's for the session, so its
 *    own saves are never touched (its settings, GPU driver and the rest stay its own). Everyone gets the 16:9 picture
 *    (what the camera shows must be the same) and the virtual clock (netplay.c).
 *  - Every frame F (at Present): the local pad (keyboard, pad 0, touch, USF_INPUT) becomes this player's input for
 *    frame F + delay and is sent; then the game waits until it has every player's input for frame F. XInputGetState
 *    answers those inputs; the keyboard and DirectInput no longer reach the game directly (hle_user32.c,
 *    hle_dinput.c), nor does losing the focus.
 *  - Every 60 frames each player sends a hash of the game's .data without heap pointers and the known noise (particle
 *    random numbers, timers): a difference is logged as a possible desync.
 *  - A player that leaves (or 60 s with nothing) ends the session: each game goes on alone with its local pad.
 * What it does not do (yet): join after the start, repair a desync, NAT traversal (internet: open/forward the port).
 * Known: a level's loading (threads) can end one frame apart on two PCs (lists at 0xA8AB1C / 0xA8AB2C, written by
 * 0x7F2400..0x7F3050); in the tests the camera then starts a little apart and converges, the players stay the same.
 * The fix is a loading barrier (every game sees the load finished at the same frame).
 * USF_NETDUMP=<prefix> (+ USF_NETDUMP_FROM=<frame>): .data at each hash, 600 frames from there (debug).
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "hle.h"
#include "d3d9/d3d9.h"
#include "netplay.h"

#define NET_MAGIC 0x504E4F52u                   /* "RONP" */
#define NET_VERSION 1
#define MAXP 4
#define RING 1024                               /* frames of input kept per player (more than any delay) */
#define SAVE_SUB "drive_c/Users/player/Documents/My Games/Rayman Origins"

enum { M_HELLO = 1, M_WELCOME, M_FILE, M_START, M_INPUT, M_HASH, M_BYE, M_PING, M_PONG };
typedef struct { uint8_t type, slot; uint16_t zero; uint32_t len; } Hdr;
typedef struct { uint32_t magic, version, players, slot, delay; char fps[16]; int32_t lang, lines; } Welcome;
typedef struct { uint32_t delay; int32_t lang, lines; } StartMsg;     /* what everyone plays with (M_START) */
typedef struct { uint32_t frame; NetPad pad; } InputMsg;
typedef struct { uint32_t frame; uint32_t zero; uint64_t hash; } HashMsg;
typedef struct { uint64_t us; uint32_t from, zero; } PingMsg;   /* sent back as it is (M_PONG): the round trip */

/* ---- how the session goes (logged every 120 frames): the waits, the round trip, how early inputs come ---- */
static double st_wait_sum, st_wait_max, st_rtt_sum, st_rtt_max, st_bar_sum, st_bar_max;
static uint32_t st_frames, st_stalled, st_rtts, st_bar_timeouts;
static int st_lead_min = 1 << 30;
static uint64_t now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000ull + (uint64_t)t.tv_nsec / 1000ull; }

static int net_on;                              /* a session is running */
static int is_host, me, nplayers, delay;
static int fds[MAXP] = {-1, -1, -1, -1};        /* host: fds[slot] per client; client: fds[0] = the host */
static NetPad pads[MAXP][RING];
static uint32_t have[MAXP];                     /* frames [0, have[s]) of player s are known */
static uint64_t hashes[MAXP][64];               /* frame / 60 % 64 */
static uint32_t hash_frame[MAXP][64];
static uint32_t desyncs, last_desync;
typedef struct { uint8_t *b; size_t n, cap; } Buf;
static Buf rx[MAXP];

/* The inputs go over UDP (the setup, hashes and leaving stay on TCP): each packet repeats every input the other side
 * has not acknowledged yet, so a lost packet costs nothing. Over TCP a lost segment held everything behind it until
 * its retransmission (200 ms and more with so little traffic): on two phones on Wi-Fi with 5% loss that was 19 fps. */
#define UMAGIC 0x55504E52u
#define UMAX 48
enum { U_INPUT = 1, U_PING, U_PONG };
typedef struct { uint32_t magic; uint8_t kind, slot, n, zero; uint32_t first; uint32_t ack[MAXP]; uint64_t us; NetPad pads[UMAX]; } UPkt;
static int udp = -1;
static struct sockaddr_storage uaddr[MAXP];     /* host: each client's (learnt from its packets); client: [0] the host's */
static socklen_t ulen[MAXP];
static uint32_t peer_have[MAXP][MAXP];          /* what peer p has acknowledged of player s's inputs */

int net_active(void) { return net_on; }
int net_local_slot(void) { return me; }
int net_players(void) { return net_on ? nplayers : 0; }
static char names[MAXP][24];
const char *net_name(int slot) { return slot >= 0 && slot < MAXP && names[slot][0] ? names[slot] : "?"; }
static void read_names(void) {                  /* USF_NET_NAMES "A,B,C" (the lobby's, netplay_menu.c) */
    const char *e = getenv("USF_NET_NAMES");
    for (int s = 0; s < MAXP; s++) snprintf(names[s], sizeof names[s], "P%d", s + 1);
    for (int s = 0; e && *e && s < MAXP; s++) {
        size_t n = strcspn(e, ",");
        if (n && n < sizeof names[s]) { memcpy(names[s], e, n); names[s][n] = 0; }
        e += n + (e[n] == ',');
    }
}

/* ---- sockets ---- */
static int send_all(int fd, const void *p, size_t n) {
    const uint8_t *q = p;
    while (n) {
        ssize_t k = send(fd, q, n, MSG_NOSIGNAL);
        if (k < 0 && errno == EINTR) continue;
        if (k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) { struct pollfd w = {fd, POLLOUT, 0}; poll(&w, 1, 100); continue; }
        if (k <= 0) return -1;
        q += k; n -= (size_t)k;
    }
    return 0;
}
static int recv_all(int fd, void *p, size_t n) {
    uint8_t *q = p;
    while (n) {
        ssize_t k = recv(fd, q, n, 0);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return -1;
        q += k; n -= (size_t)k;
    }
    return 0;
}
static int send_msg(int fd, int type, int slot, const void *p, uint32_t n) {
    if (fd < 0) return -1;
    Hdr h = {(uint8_t)type, (uint8_t)slot, 0, n};
    uint8_t tmp[sizeof h + 64];
    if (n <= 64) {                              /* small messages in one send: one TCP segment */
        memcpy(tmp, &h, sizeof h);
        memcpy(tmp + sizeof h, p, n);
        return send_all(fd, tmp, sizeof h + n);
    }
    return send_all(fd, &h, sizeof h) || send_all(fd, p, n) ? -1 : 0;
}
static int recv_msg(int fd, Hdr *h, uint8_t **p) {      /* blocking (setup only) */
    if (recv_all(fd, h, sizeof *h)) return -1;
    if (h->len > (64u << 20)) return -1;
    *p = malloc(h->len + 1);
    return recv_all(fd, *p, h->len);
}
static void tune(int fd) {
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
}

/* ---- the host's saves, for the clients ---- */
static void send_tree(int fd, const char *root, const char *rel) {
    char path[2048];
    snprintf(path, sizeof path, "%s/%s", root, rel);
    struct stat st;
    if (stat(path, &st)) return;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        struct dirent *e;
        while (d && (e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            char sub[2048];
            snprintf(sub, sizeof sub, "%s/%s", rel, e->d_name);
            send_tree(fd, root, sub);
        }
        if (d) closedir(d);
        return;
    }
    if (!S_ISREG(st.st_mode) || st.st_size > (32 << 20)) return;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    uint32_t nl = (uint32_t)strlen(rel), n = (uint32_t)st.st_size;
    uint8_t *m = malloc(4 + nl + n);
    memcpy(m, &nl, 4);
    memcpy(m + 4, rel, nl);
    size_t got = fread(m + 4 + nl, 1, n, f);
    fclose(f);
    if (got == n) send_msg(fd, M_FILE, 0, m, 4 + nl + n);
    free(m);
    fprintf(stderr, "net: sent %s (%u bytes)\n", rel, n);
}
static void mkdirs(char *path) {                /* every folder of path (the last component is a file) */
    for (char *s = path + 1; *s; s++)
        if (*s == '/') { *s = 0; mkdir(path, 0755); *s = '/'; }
}
static void rm_tree(const char *path) {         /* only used on <data>/netplay/<save folder> */
    DIR *d = opendir(path);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char sub[2048];
        snprintf(sub, sizeof sub, "%s/%s", path, e->d_name);
        struct stat st;
        if (!lstat(sub, &st) && S_ISDIR(st.st_mode)) rm_tree(sub);
        else unlink(sub);
    }
    if (d) closedir(d);
    rmdir(path);
}

/* ---- setup, before the game starts ---- */
int port_setting(const char *key, int def);              /* touch.c: port_settings.txt */
/* this device's quality (the launcher's lines) and language; -1: none (the PC) */
static int my_lines(void) {
#ifdef __ANDROID__
    return port_setting("lines", 720);
#else
    return -1;
#endif
}
/* For the session only (environment, nothing saved: leaving it, each game is as it was): the weakest device's
 * quality and language for everyone (the lowest lines), the same screen for the game (UbiArt's gameplay reads the
 * back buffer's and the window's size, hle_advapi.c), the same time and view. Each player's picture is still
 * enlarged to their own screen, stretched or 16:9 as they chose. */
static void session_env(const char *fps, int lang, int lines) {
    setenv("USF_VCLOCK", "1", 1);               /* the same time on every PC (netplay.c) */
    setenv("USF_ASPECT", "16:9", 1);            /* the same view: what the camera shows decides what runs */
#ifdef __ANDROID__
    if (lines > 0) { char l[16]; snprintf(l, sizeof l, "%d", lines); setenv("USF_PS_lines", l, 1); }   /* told 16:9 of it */
#else
    (void)lines;
    setenv("RAYMAN_RES", "1280x720", 1);        /* the PC has no lines: a 16:9 window of 720 */
#endif
    if (lang >= 0) { char l[16]; snprintf(l, sizeof l, "%d", lang); setenv("USF_PS_lang", l, 1); }
    if (fps && fps[0]) setenv("RAYMAN_FPS", fps, 1); else unsetenv("RAYMAN_FPS");
}

static int host_setup(int port) {
    int ls = socket(AF_INET6, SOCK_STREAM, 0), zero = 0, one = 1;
    setsockopt(ls, IPPROTO_IPV6, IPV6_V6ONLY, &zero, sizeof zero);   /* IPv4 too */
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in6 a = {0};
    a.sin6_family = AF_INET6;
    a.sin6_port = htons((uint16_t)port);
    a.sin6_addr = in6addr_any;
    if (ls < 0 || bind(ls, (struct sockaddr *)&a, sizeof a) || listen(ls, 4)) {
        fprintf(stderr, "net: cannot listen on port %d: %s\n", port, strerror(errno));
        return -1;
    }
    const char *fps = getenv("RAYMAN_FPS");
    int best_lines = my_lines(), best_lang = port_setting("lang", -1);   /* the weakest device's (lowest lines) */
    for (int joined = 1; joined < nplayers; joined++) {
        fprintf(stderr, "net: host, port %d: waiting for player %d of %d\n", port, joined + 1, nplayers);
        int fd = accept(ls, NULL, NULL);
        if (fd < 0) { joined--; continue; }
        tune(fd);
        Hdr h;
        uint8_t *p = NULL;
        Welcome hello = {0};
        if (recv_msg(fd, &h, &p) || h.type != M_HELLO || h.len < sizeof hello ||
            (memcpy(&hello, p, sizeof hello), hello.magic != NET_MAGIC || hello.version != NET_VERSION)) {
            fprintf(stderr, "net: a connection that is not this game's netplay (or another version): refused\n");
            free(p); close(fd); joined--; continue;
        }
        free(p);
        int s = (int)hello.slot;                       /* the player number the lobby gave it, if free */
        if (s < 1 || s >= nplayers || fds[s] >= 0) for (s = 1; s < nplayers && fds[s] >= 0; s++) {}
        Welcome w = {NET_MAGIC, NET_VERSION, (uint32_t)nplayers, (uint32_t)s, (uint32_t)delay, "", port_setting("lang", -1), my_lines()};
        if (hello.lines > 0 && (best_lines < 0 || hello.lines < best_lines)) { best_lines = hello.lines; best_lang = hello.lang; }
        snprintf(w.fps, sizeof w.fps, "%s", fps ? fps : "");
        send_msg(fd, M_WELCOME, 0, &w, sizeof w);
        send_tree(fd, g_data_dir, SAVE_SUB);
        send_tree(fd, g_data_dir, "registry.txt");
        fds[s] = fd;
        fprintf(stderr, "net: player %d connected\n", s + 1);
    }
    close(ls);
    udp = socket(AF_INET6, SOCK_DGRAM, 0);                      /* the inputs: UDP on the same port number */
    setsockopt(udp, IPPROTO_IPV6, IPV6_V6ONLY, &zero, sizeof zero);
    setsockopt(udp, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (udp >= 0 && bind(udp, (struct sockaddr *)&a, sizeof a)) { fprintf(stderr, "net: UDP port %d: %s\n", port, strerror(errno)); close(udp); udp = -1; }
    /* the input delay: enough for the worst round trip measured to anyone (8 pings each, over this connection),
     * so the others' inputs come in time and the game never waits; USF_NET_DELAY fixes it, USF_NET_DELAY_MIN is
     * the least (a phone's Wi-Fi: 3) */
    if (!getenv("USF_NET_DELAY")) {
        double worst = 0;                                       /* the 80th percentile of 16 round trips, per player */
        for (int s = 1; s < nplayers; s++) {
            double rt[16];
            int n = 0;
            for (int i = 0; i < 16; i++) {
                PingMsg pm = {now_us(), 0, 0};
                if (send_msg(fds[s], M_PING, 0, &pm, sizeof pm)) break;
                Hdr h; uint8_t *p = NULL;
                if (recv_msg(fds[s], &h, &p) || h.type != M_PONG) { free(p); break; }
                rt[n++] = (double)(now_us() - pm.us) / 1000.0;
                free(p);
                usleep(20000);
            }
            for (int i = 1; i < n; i++) for (int j = i; j > 0 && rt[j] < rt[j - 1]; j--) { double t = rt[j]; rt[j] = rt[j - 1]; rt[j - 1] = t; }
            if (n && rt[n * 4 / 5] > worst) worst = rt[n * 4 / 5];
        }
        int lo = getenv("USF_NET_DELAY_MIN") ? atoi(getenv("USF_NET_DELAY_MIN")) : 2;
        delay = (int)(worst / (1000.0 / 60.0)) + 2;                /* (delay - 1) frames >= the round trip */
        if (delay < lo) delay = lo;
        if (delay < 2) delay = 2;
        if (delay > 10) delay = 10;
        fprintf(stderr, "net: round trip %.1f ms (80th percentile): input delay %d frames\n", worst, delay);
    }
    StartMsg st = {(uint32_t)delay, best_lang, best_lines};
    for (int s = 1; s < nplayers; s++) send_msg(fds[s], M_START, 0, &st, sizeof st);
    fprintf(stderr, "net: everyone plays with %d lines, language %d (the weakest device's)\n", best_lines, best_lang);
    session_env(fps, best_lang, best_lines);
    return 0;
}

static int client_setup(const char *addr, int port) {
    char ps[16];
    snprintf(ps, sizeof ps, "%d", port);
    struct addrinfo hints = {0}, *res = NULL;
    hints.ai_socktype = SOCK_STREAM;
    int fd = -1;
    for (int tries = 0; fd < 0 && tries < 600; tries++) {          /* the host may start later: 60 s */
        if (getaddrinfo(addr, ps, &hints, &res) == 0) {
            for (struct addrinfo *r = res; r && fd < 0; r = r->ai_next) {
                fd = socket(r->ai_family, SOCK_STREAM, 0);
                if (fd >= 0 && connect(fd, r->ai_addr, r->ai_addrlen)) { close(fd); fd = -1; }
            }
            freeaddrinfo(res);
        }
        if (fd < 0) { if (tries % 50 == 0) fprintf(stderr, "net: connecting to %s:%d...\n", addr, port); usleep(100000); }
    }
    if (fd < 0) { fprintf(stderr, "net: no host at %s:%d\n", addr, port); return -1; }
    tune(fd);
    Welcome hello = {NET_MAGIC, NET_VERSION, 0, getenv("USF_NET_SLOT") ? (uint32_t)atoi(getenv("USF_NET_SLOT")) : 0, 0, "",
                     port_setting("lang", -1), my_lines()};
    send_msg(fd, M_HELLO, 0, &hello, sizeof hello);
    /* the session's own data folder: the host's saves, never the client's own */
    char dir[1100], save[1300];
    snprintf(dir, sizeof dir, "%s/netplay", g_data_dir);
    mkdir(dir, 0755);
    snprintf(save, sizeof save, "%s/%s", dir, SAVE_SUB);
    rm_tree(save);
    Welcome w = {0};
    for (;;) {
        Hdr h;
        uint8_t *p = NULL;
        if (recv_msg(fd, &h, &p)) { fprintf(stderr, "net: the host closed the connection during setup\n"); free(p); close(fd); return -1; }
        if (h.type == M_WELCOME && h.len >= sizeof w) memcpy(&w, p, sizeof w);
        else if (h.type == M_FILE && h.len >= 4) {
            uint32_t nl;
            memcpy(&nl, p, 4);
            char rel[1024], path[2200];
            if (nl >= sizeof rel || 4 + nl > h.len || strstr((char *)p + 4, "..")) { free(p); continue; }
            memcpy(rel, p + 4, nl); rel[nl] = 0;
            if (strstr(rel, "..")) { free(p); continue; }   /* stays inside the session folder */
            snprintf(path, sizeof path, "%s/%s", dir, rel);
            mkdirs(path);
            FILE *f = fopen(path, "wb");
            if (f) { fwrite(p + 4 + nl, 1, h.len - 4 - nl, f); fclose(f); }
            fprintf(stderr, "net: got %s (%u bytes)\n", rel, h.len - 4 - nl);
        } else if (h.type == M_PING) send_msg(fd, M_PONG, 0, p, h.len);   /* the host measures the round trip */
        else if (h.type == M_START) {
            StartMsg st;
            if (h.len >= sizeof st) { memcpy(&st, p, sizeof st); w.delay = st.delay; w.lang = st.lang; w.lines = st.lines; }
            free(p);
            break;
        }
        free(p);
    }
    if (w.magic != NET_MAGIC || w.slot < 1 || w.slot >= MAXP || w.players > MAXP) { close(fd); return -1; }
    me = (int)w.slot; nplayers = (int)w.players; delay = (int)w.delay;
    fds[0] = fd;
    ulen[0] = sizeof uaddr[0];                                  /* the inputs: UDP to the host's address, same port */
    if (!getpeername(fd, (struct sockaddr *)&uaddr[0], &ulen[0])) udp = socket(uaddr[0].ss_family, SOCK_DGRAM, 0);
    else ulen[0] = 0;
    extern char g_drive_dir[1100];
    snprintf(g_drive_dir, sizeof g_drive_dir, "%s/drive_c", dir);
    w.fps[sizeof w.fps - 1] = 0;
    session_env(w.fps, w.lang, w.lines);
    return 0;
}

void net_init(void) {
    const char *e = getenv("USF_NET");
    if (!e || !*e) return;
    char spec[256];
    snprintf(spec, sizeof spec, "%s", e);
    int port = 7777;
    if (!strncmp(spec, "host", 4)) {
        if (spec[4] == ':') port = atoi(spec + 5);
        is_host = 1; me = 0;
        nplayers = getenv("USF_NET_PLAYERS") ? atoi(getenv("USF_NET_PLAYERS")) : 2;
        if (nplayers < 2 || nplayers > MAXP) nplayers = 2;
        delay = getenv("USF_NET_DELAY") ? atoi(getenv("USF_NET_DELAY")) : 3;
        if (delay < 1 || delay > 30) delay = 3;
        if (host_setup(port)) return;
    } else if (!strncmp(spec, "join:", 5)) {
        char *addr = spec + 5, *colon = strrchr(addr, ':');
        if (colon && !strchr(colon, ']') && strchr(addr, ':') == colon) { *colon = 0; port = atoi(colon + 1); }
        if (addr[0] == '[') { addr++; char *b = strchr(addr, ']'); if (b) *b = 0; }
        if (client_setup(addr, port)) return;
    } else {
        fprintf(stderr, "net: USF_NET=%s not understood (host[:port] or join:<address>[:port])\n", e);
        return;
    }
    read_names();
    for (int s = 0; s < nplayers; s++) have[s] = (uint32_t)delay;   /* frames 0..delay-1: nobody presses anything */
    for (int s = 0; s < MAXP; s++) if (fds[s] >= 0) fcntl(fds[s], F_SETFL, fcntl(fds[s], F_GETFL) | O_NONBLOCK);
    if (udp >= 0) fcntl(udp, F_SETFL, fcntl(udp, F_GETFL) | O_NONBLOCK);
    for (int p = 0; p < MAXP; p++) for (int q = 0; q < MAXP; q++) peer_have[p][q] = (uint32_t)delay;
    if (udp < 0) fprintf(stderr, "net: no UDP socket: the inputs go over TCP\n");
    net_on = 1;
    fprintf(stderr, "net: session of %d players, this PC is player %d, input delay %d frames\n", nplayers, me + 1, delay);
}

/* ---- during the game ---- */
static void end_session(const char *why) {
    if (!net_on) return;
    fprintf(stderr, "net: session over at frame %u (%s); playing on alone\n", g_dev.frames, why);
    for (int s = 0; s < MAXP; s++) if (fds[s] >= 0) { send_msg(fds[s], M_BYE, 0, NULL, 0); close(fds[s]); fds[s] = -1; }
    if (udp >= 0) { close(udp); udp = -1; }
    net_on = 0;
}

void net_leave(void);
void net_leave(void) { end_session("left from the menu"); }

static void got_input(int slot, const InputMsg *m) {
    if (slot < 0 || slot >= nplayers || slot == me) return;
    if (m->frame != have[slot]) return;                         /* TCP keeps the order: anything else is stale */
    int lead = (int)m->frame - (int)g_dev.frames;               /* frames before it is needed */
    if (lead < st_lead_min) st_lead_min = lead;
    pads[slot][m->frame % RING] = m->pad;
    have[slot] = m->frame + 1;
    if (is_host)                                                /* the star: pass it on to the other clients */
        for (int s = 1; s < nplayers; s++) if (s != slot) send_msg(fds[s], M_INPUT, slot, m, sizeof *m);
}
static void got_hash(int slot, const HashMsg *m) {
    if (slot < 0 || slot >= nplayers) return;
    int k = (int)(m->frame / 60u % 64u);
    hashes[slot][k] = m->hash;
    hash_frame[slot][k] = m->frame;
    if (is_host)
        for (int s = 1; s < nplayers; s++) if (s != slot) send_msg(fds[s], M_HASH, slot, m, sizeof *m);
    if (hash_frame[me][k] == m->frame && hashes[me][k] != m->hash) {
        desyncs++;
        if (desyncs <= 5 || m->frame - last_desync >= 3600)
            fprintf(stderr, "net: possible desync with player %d at frame %u (%u so far)\n", slot + 1, m->frame, desyncs);
        last_desync = m->frame;
    }
}

/* ---- UDP ---- */
static void udp_send(int p, UPkt *k, int n) {
    if (udp < 0 || !ulen[p]) return;
    k->magic = UMAGIC;
    for (int q = 0; q < MAXP; q++) k->ack[q] = have[q];
    sendto(udp, k, offsetof(UPkt, pads) + (size_t)n * sizeof(NetPad), 0, (struct sockaddr *)&uaddr[p], ulen[p]);
}
static void udp_inputs(int p, int s) {                          /* to peer p: what it lacks of player s */
    UPkt k;
    memset(&k, 0, offsetof(UPkt, pads));
    uint32_t from = peer_have[p][s], to = have[s];
    if (to > from + UMAX) from = to - UMAX;
    k.kind = U_INPUT; k.slot = (uint8_t)s; k.first = from; k.n = (uint8_t)(to > from ? to - from : 0);
    for (int i = 0; i < k.n; i++) k.pads[i] = pads[s][(from + (uint32_t)i) % RING];
    udp_send(p, &k, k.n);
}
static void udp_send_all(void) {
    if (udp < 0) return;
    if (is_host) { for (int p = 1; p < nplayers; p++) for (int s = 0; s < nplayers; s++) if (s != p) udp_inputs(p, s); }
    else udp_inputs(0, me);
}
static void udp_ping(void) {
    UPkt k;
    memset(&k, 0, offsetof(UPkt, pads));
    k.kind = U_PING; k.slot = (uint8_t)me; k.us = now_us();
    if (is_host) { for (int p = 1; p < nplayers; p++) udp_send(p, &k, 0); } else udp_send(0, &k, 0);
}
static void udp_read(void) {
    UPkt k;
    struct sockaddr_storage from;
    for (;;) {
        socklen_t fl = sizeof from;
        ssize_t r = recvfrom(udp, &k, sizeof k, 0, (struct sockaddr *)&from, &fl);
        if (r < 0) break;
        if (r < (ssize_t)offsetof(UPkt, pads) || k.magic != UMAGIC) continue;
        if (k.kind == U_PONG) {                                 /* our ping back: the round trip */
            if (k.slot == me) { double t = (double)(now_us() - k.us) / 1000.0; st_rtt_sum += t; st_rtts++; if (t > st_rtt_max) st_rtt_max = t; }
            continue;
        }
        int p = is_host ? k.slot : 0;                           /* (to the host: a client's packets carry its own slot) */
        if (p < 0 || p >= nplayers || p == me || (is_host && p == 0)) continue;
        if (is_host) { memcpy(&uaddr[p], &from, fl); ulen[p] = fl; }
        for (int q = 0; q < MAXP; q++) if (k.ack[q] > peer_have[p][q] && k.ack[q] <= have[q]) peer_have[p][q] = k.ack[q];
        if (k.kind == U_PING) { k.kind = U_PONG; sendto(udp, &k, offsetof(UPkt, pads), 0, (struct sockaddr *)&from, fl); continue; }
        int s = k.slot;
        if (k.kind != U_INPUT || s >= nplayers || s == me || k.n > UMAX || r < (ssize_t)(offsetof(UPkt, pads) + k.n * sizeof(NetPad))) continue;
        for (int i = 0; i < k.n; i++) {
            uint32_t fr = k.first + (uint32_t)i;
            if (fr != have[s]) continue;                        /* known already (or a gap: it comes again) */
            pads[s][fr % RING] = k.pads[i];
            have[s] = fr + 1;
            int lead = (int)fr - (int)g_dev.frames;
            if (lead < st_lead_min) st_lead_min = lead;
        }
    }
}

/* read what has arrived; 0 = fine, -1 = a peer is gone */
static int pump(int wait_ms) {
    struct pollfd pf[MAXP + 1];
    int idx[MAXP + 1], n = 0;
    for (int s = 0; s < MAXP; s++) if (fds[s] >= 0) { pf[n].fd = fds[s]; pf[n].events = POLLIN; pf[n].revents = 0; idx[n++] = s; }
    if (!n) return -1;
    if (udp >= 0) { pf[n].fd = udp; pf[n].events = POLLIN; pf[n].revents = 0; idx[n++] = -1; }
    if (poll(pf, (nfds_t)n, wait_ms) <= 0) return 0;
    for (int i = 0; i < n; i++) {
        if (!(pf[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
        if (idx[i] < 0) { udp_read(); continue; }
        int s = idx[i];
        Buf *b = &rx[s];
        for (;;) {
            if (b->cap - b->n < 4096) { b->cap = b->cap ? b->cap * 2 : 65536; b->b = realloc(b->b, b->cap); }
            ssize_t k = recv(fds[s], b->b + b->n, b->cap - b->n, 0);
            if (k > 0) { b->n += (size_t)k; continue; }
            if (k < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
            if (k < 0 && errno == EINTR) continue;
            return -1;                                          /* closed or broken */
        }
        size_t at = 0;
        while (b->n - at >= sizeof(Hdr)) {
            Hdr h;
            memcpy(&h, b->b + at, sizeof h);
            if (b->n - at < sizeof h + h.len) break;
            const uint8_t *p = b->b + at + sizeof h;
            /* a client's messages are its own; the host's carry the player they are about */
            int slot = is_host ? s : h.slot;
            if (h.type == M_INPUT && h.len == sizeof(InputMsg)) { InputMsg m; memcpy(&m, p, sizeof m); got_input(slot, &m); }
            else if (h.type == M_HASH && h.len == sizeof(HashMsg)) { HashMsg m; memcpy(&m, p, sizeof m); got_hash(slot, &m); }
            else if (h.type == M_BYE) return -1;
            else if (h.type == M_PING && h.len == sizeof(PingMsg)) send_msg(fds[s], M_PONG, me, p, sizeof(PingMsg));
            else if (h.type == M_PONG && h.len == sizeof(PingMsg)) {
                PingMsg pm; memcpy(&pm, p, sizeof pm);
                if ((int)pm.from == me) { double r = (double)(now_us() - pm.us) / 1000.0; st_rtt_sum += r; st_rtts++; if (r > st_rtt_max) st_rtt_max = r; }
            }
            at += sizeof h + h.len;
        }
        memmove(b->b, b->b + at, b->n - at);
        b->n -= at;
    }
    return 0;
}

static void broadcast(int type, const void *m, uint32_t n) {
    if (is_host) { for (int s = 1; s < nplayers; s++) send_msg(fds[s], type, 0, m, n); }
    else send_msg(fds[0], type, me, m, n);
}

/* the .data hash without what differs between two PCs playing the same game: heap pointers (every allocation's
 * address depends on the threads' timing), the particle generators' random numbers and timers */
static uint64_t sync_hash(void) {
    static const uint32_t noise[] = {0xA8A9FC, 0xA8AA14, 0xAF7FEC, 0xAFB9AC, 0xAFBF40, 0xAFDE98, 0xAFF868};
    uint64_t h = 0xCBF29CE484222325ull;
    for (uint32_t a = 0xA83000u; a < 0xB02000u; a += 4) {
        uint32_t v = R32(a);
        if (v >= 0x01000000u && v < 0x7E000000u && !(v & 3)) continue;
        int skip = 0;
        for (size_t i = 0; i < sizeof noise / sizeof noise[0]; i++) skip |= a == noise[i];
        if (skip) continue;
        h ^= v; h *= 0x100000001B3ull;
    }
    return h;
}

/* What the game would otherwise take from whichever thread comes first, set the same on every PC */
static void fixups(void) {
    /* f_00878140, "seconds since the start": its first call (from any thread, at a frame that depends on the
     * threads' timing) keeps the clock in 0xAFC008 and sets bit 0 of 0xAFC00C. Start = the virtual clock's 0. */
    W32(0xAFC008u, 0);
    W32(0xAFC00Cu, R32(0xAFC00Cu) | 1u);
}

/* at each Present: g_dev.frames has just become F */
void net_frame(void) {
    if (!net_on) return;
    uint32_t f = g_dev.frames;
    if (f == 1) fixups();
    NetPad local;
    usf_local_pad(&local);
    int net_menu_open(void);
    if (net_menu_open()) memset(&local, 0, sizeof local);       /* the menu is open: this player stands still */
    InputMsg m = {have[me], local};                             /* = F + delay - 1 + 1: this frame's own input slot */
    pads[me][m.frame % RING] = local;
    have[me] = m.frame + 1;
    if (udp >= 0) udp_send_all(); else broadcast(M_INPUT, &m, sizeof m);
    if (f % 60u == 0) {
        HashMsg hm = {f, 0, sync_hash()};
        if (getenv("USF_NETDUMP") && f >= (uint32_t)atoi(getenv("USF_NETDUMP_FROM") ? getenv("USF_NETDUMP_FROM") : "0") && f <= 600 + (uint32_t)atoi(getenv("USF_NETDUMP_FROM") ? getenv("USF_NETDUMP_FROM") : "0")) {   /* debug: the .data the hash was taken from */
            char dn[1200];
            snprintf(dn, sizeof dn, "%s.p%d.%u", getenv("USF_NETDUMP"), me, f);
            FILE *d = fopen(dn, "wb");
            if (d) { fwrite(HOST(0xA83000u), 1, 0xB02000u - 0xA83000u, d); fclose(d); }
        }
        int k = (int)(f / 60u % 64u);
        hashes[me][k] = hm.hash;
        hash_frame[me][k] = f;
        broadcast(M_HASH, &hm, sizeof hm);
        for (int s = 0; s < nplayers; s++)                      /* theirs may have come first */
            if (s != me && hash_frame[s][k] == f && hashes[s][k] != hm.hash) {
                desyncs++;
                if (desyncs <= 5 || f - last_desync >= 3600)
                    fprintf(stderr, "net: possible desync with player %d at frame %u (%u so far)\n", s + 1, f, desyncs);
                last_desync = f;
            }
    }
    if (f % 15u == 0) {                                         /* the round trip, to each one this PC talks to */
        if (udp >= 0) udp_ping();
        else { PingMsg pm = {now_us(), (uint32_t)me, 0}; for (int s = 0; s < MAXP; s++) send_msg(fds[s], M_PING, me, &pm, sizeof pm); }
    }
    struct timespec t0, t;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int warned = 0;
    for (;;) {
        int ready = 1;
        for (int s = 0; s < nplayers; s++) ready &= have[s] > f;
        if (ready) break;
        if (pump(4)) { end_session("a player left"); return; }
        udp_send_all();                                         /* again: in case it was lost */
        clock_gettime(CLOCK_MONOTONIC, &t);
        double w = (double)(t.tv_sec - t0.tv_sec) + (t.tv_nsec - t0.tv_nsec) / 1e9;
        if (w > 2.0 && !warned) { fprintf(stderr, "net: waiting for the other players (frame %u)\n", f); warned = 1; }
        if (w > 60.0) { end_session("nothing from a player for 60 s"); return; }   /* (a phone in its menu, a call) */
    }
    pump(0);                                                    /* what else has come (hashes) */
    /* the barrier: the next frame begins once the game's other threads all wait (a level's loading ends before the
     * same frame everywhere). 20 s at most: a thread that never waits must not hold the game for ever */
    {
        int net_busy_workers(void);
        struct timespec b0, b1;
        clock_gettime(CLOCK_MONOTONIC, &b0);
        double bw = 0;
        static int bar_on = -1;
        if (bar_on < 0) bar_on = !getenv("USF_NETBARRIER") || atoi(getenv("USF_NETBARRIER"));
        while (bar_on && net_busy_workers() > 0) {
            struct timespec z = {0, 200000};
            nanosleep(&z, NULL);
            clock_gettime(CLOCK_MONOTONIC, &b1);
            bw = (double)(b1.tv_sec - b0.tv_sec) * 1e3 + (b1.tv_nsec - b0.tv_nsec) / 1e6;
            if (bw > 20000.0) { st_bar_timeouts++; break; }    /* (a slow phone loading a level: seconds) */
            if (bw > 50.0 && ((int)bw % 100) < 1) pump(0), udp_send_all();   /* keep the others fed meanwhile */
        }
        st_bar_sum += bw;
        if (bw > st_bar_max) st_bar_max = bw;
    }
    clock_gettime(CLOCK_MONOTONIC, &t);
    double waited = (double)(t.tv_sec - t0.tv_sec) * 1e3 + (t.tv_nsec - t0.tv_nsec) / 1e6;
    st_wait_sum += waited; st_frames++;
    if (waited > st_wait_max) st_wait_max = waited;
    if (waited > 1.0) st_stalled++;
    if (st_frames >= 120) {
        fprintf(stderr, "net: frame %u: waited %.1f ms/frame (max %.0f), %u of %u frames waited; round trip %.0f ms (max %.0f); inputs %d frames early at least (delay %d); threads' barrier %.1f ms/frame (max %.0f, %u timeouts)\n",
                f, st_wait_sum / st_frames, st_wait_max, st_stalled, st_frames, st_rtts ? st_rtt_sum / st_rtts : -1.0, st_rtt_max,
                st_lead_min == 1 << 30 ? -1 : st_lead_min, delay, st_bar_sum / st_frames, st_bar_max, st_bar_timeouts);
        st_wait_sum = st_wait_max = st_rtt_sum = st_rtt_max = st_bar_sum = st_bar_max = 0; st_frames = st_stalled = st_rtts = st_bar_timeouts = 0; st_lead_min = 1 << 30;
    }
}

/* the pad of player `slot` for the frame the game is in; 0 = that player is not in the session */
int net_pad(uint32_t slot, NetPad *o) {
    if (!net_on || slot >= (uint32_t)nplayers) return 0;
    static int seen;
    if (!(seen & 1 << slot)) { seen |= 1 << slot; fprintf(stderr, "net: the game reads player %u's pad (frame %u)\n", slot + 1, g_dev.frames); }
    uint32_t f = g_dev.frames;
    if (f < have[slot]) *o = pads[slot][f % RING];
    else memset(o, 0, sizeof *o);
    return 1;
}

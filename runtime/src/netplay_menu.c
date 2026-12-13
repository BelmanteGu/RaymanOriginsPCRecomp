/* The online menu, drawn over the game in the port's look (touch.c's panel and font): make a room, see who joins (by
 * their device's name), start; or find the rooms on the local network (or type an address) and join one.
 *
 * How: F2 opens it (keyboard / pad: arrows or d-pad, Enter / A, Esc or B to go back; the mouse clicks too). While it
 * is open the game gets no input.
 *  - A room: the host listens on TCP 7777 and says so on the network every second (UDP broadcast to port 7778, and to
 *    127.0.0.1 for a second game on the same PC). Who joins sends its name; the host sends everyone the list.
 *  - Start (the host): everyone gets the list and their player number, and every game starts again, already in the
 *    session (USF_NET, netplay_session.c): lockstep needs every game to begin from the same state, and the session's
 *    start (the host's saves, the virtual clock) is the one already tested. The window closes and opens again.
 *  - In a session, F2 shows the players and can leave it (the game goes on alone).
 * Names: the device's (gethostname), or USF_NET_NAME; written in the 5x7 font (letters, digits, . - ).
 * What it does not do: Android (no re-exec there yet), a room over the internet without its address.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <math.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "hle.h"
#include "d3d9/d3d9.h"
#include "netplay.h"

#define LOBBY_PORT 7777
#define BEACON_PORT 7778
#define MAXP 4

void ui_rect(float x0, float y0, float x1, float y1, uint32_t rgb, float a);
void ui_text(const char *s, float cx, float cy, float px, uint32_t rgb, float a);
void ui_text_left(const char *s, float x, float cy, float px, uint32_t rgb);

enum { S_CLOSED, S_MAIN, S_HOST, S_BROWSE, S_IP, S_JOINED, S_SESSION };
static int screen = S_CLOSED, sel;
static unsigned version = 1;
static char my_name[24], status[64], ip_text[64];
static char roster[MAXP][24];                   /* the room's players, host first */
static int nroster;

typedef struct { char name[24], addr[64]; int port, count; uint32_t id; double seen; } Room;
static Room rooms[16];
static int nrooms;

/* host: the lobby's sockets; client: lob = the host */
static int lsock = -1, beacon = -1, listen_udp = -1, lob = -1;
static int peers[MAXP] = {-1, -1, -1, -1};      /* host: the clients, by roster index */
static char peer_buf[MAXP][512];
static int peer_len[MAXP];
static char lob_buf[2048];
static int lob_len;
static char host_addr[64];                      /* client: where the room is */
static uint32_t room_id;
static double last_beacon;

static void bump(void) { version++; }
unsigned net_menu_version(void);
unsigned net_menu_version(void) { return version; }
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec / 1e9; }

static void sanitize(char *d, const char *s, size_t n) {   /* what the 5x7 font can write */
    size_t k = 0;
    for (; *s && k + 1 < n; s++) {
        char ch = *s;
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
        if ((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == ' ') d[k++] = ch;
        else if (ch == '_') d[k++] = '-';
    }
    d[k] = 0;
    if (!k) snprintf(d, n, "PLAYER");
}
static const char *name(void) {
    if (!my_name[0]) {
        char h[256] = "";
        const char *e = getenv("USF_NET_NAME");
        if (e && *e) snprintf(h, sizeof h, "%s", e); else gethostname(h, sizeof h - 1);
        sanitize(my_name, h, 15);
    }
    return my_name;
}
static void local_ip(char *out, size_t n) {
    struct ifaddrs *ifs = NULL;
    snprintf(out, n, "?");
    if (getifaddrs(&ifs)) return;
    for (struct ifaddrs *i = ifs; i; i = i->ifa_next)
        if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET) {
            struct sockaddr_in *a = (struct sockaddr_in *)i->ifa_addr;
            if ((ntohl(a->sin_addr.s_addr) >> 24) == 127) continue;
            inet_ntop(AF_INET, &a->sin_addr, out, (socklen_t)n);
            break;
        }
    freeifaddrs(ifs);
}
static void nonblock(int fd) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK); }
static void say(int fd, const char *s) { if (fd >= 0) send(fd, s, strlen(s), MSG_NOSIGNAL); }
static void set_status(const char *s) { snprintf(status, sizeof status, "%s", s); bump(); }

/* ---- leaving a room / closing everything ---- */
static void close_all(void) {
    for (int i = 0; i < MAXP; i++) if (peers[i] >= 0) { say(peers[i], "BYE\n"); close(peers[i]); peers[i] = -1; }
    if (lob >= 0) { say(lob, "BYE\n"); close(lob); lob = -1; }
    if (lsock >= 0) close(lsock);
    if (beacon >= 0) close(beacon);
    if (listen_udp >= 0) close(listen_udp);
    lsock = beacon = listen_udp = -1;
    nroster = 0; nrooms = 0; lob_len = 0;
}

/* ---- the host's room ---- */
static void send_roster(void) {
    char m[512];
    int k = snprintf(m, sizeof m, "ROSTER %d", nroster);
    for (int i = 0; i < nroster; i++) k += snprintf(m + k, sizeof m - (size_t)k, "\t%s", roster[i]);
    snprintf(m + k, sizeof m - (size_t)k, "\n");
    for (int i = 1; i < MAXP; i++) say(peers[i], m);
    bump();
}
static int host_open(void) {
    close_all();
    lsock = socket(AF_INET6, SOCK_STREAM, 0);
    int zero = 0, one = 1;
    setsockopt(lsock, IPPROTO_IPV6, IPV6_V6ONLY, &zero, sizeof zero);
    setsockopt(lsock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in6 a = {0};
    a.sin6_family = AF_INET6; a.sin6_port = htons(LOBBY_PORT); a.sin6_addr = in6addr_any;
    if (lsock < 0 || bind(lsock, (struct sockaddr *)&a, sizeof a) || listen(lsock, 4)) {
        if (lsock >= 0) close(lsock);
        lsock = -1;
        set_status("PORTA 7777 OCUPADA");
        return -1;
    }
    nonblock(lsock);
    beacon = socket(AF_INET, SOCK_DGRAM, 0);
    setsockopt(beacon, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
    room_id = (uint32_t)(now_s() * 1000.0) ^ (uint32_t)getpid() << 8;
    nroster = 1;
    snprintf(roster[0], sizeof roster[0], "%s", name());
    last_beacon = 0;
    status[0] = 0;
    bump();
    return 0;
}
static void host_tick(void) {
    double t = now_s();
    if (beacon >= 0 && t - last_beacon >= 1.0) {               /* "here is a room" */
        last_beacon = t;
        char m[128];
        snprintf(m, sizeof m, "RONL1 %u %d %d %s", room_id, LOBBY_PORT, nroster, roster[0]);
        struct sockaddr_in to = {0};
        to.sin_family = AF_INET; to.sin_port = htons(BEACON_PORT);
        to.sin_addr.s_addr = htonl(INADDR_BROADCAST);
        sendto(beacon, m, strlen(m), 0, (struct sockaddr *)&to, sizeof to);
        to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);              /* a second game on this PC */
        sendto(beacon, m, strlen(m), 0, (struct sockaddr *)&to, sizeof to);
    }
    int fd;
    while (lsock >= 0 && (fd = accept(lsock, NULL, NULL)) >= 0) {
        int slot = -1;
        for (int i = 1; i < MAXP; i++) if (peers[i] < 0) { slot = i; break; }
        if (slot < 0) { say(fd, "FULL\n"); close(fd); continue; }
        int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
        nonblock(fd);
        peers[slot] = fd;
        peer_len[slot] = 0;
    }
    int changed = 0;
    for (int i = 1; i < MAXP; i++) {
        if (peers[i] < 0) continue;
        ssize_t k = recv(peers[i], peer_buf[i] + peer_len[i], sizeof peer_buf[i] - 1 - (size_t)peer_len[i], 0);
        if (k == 0 || (k < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {   /* gone */
            close(peers[i]); peers[i] = -1; changed = 1; continue;
        }
        if (k > 0) peer_len[i] += (int)k;
        peer_buf[i][peer_len[i]] = 0;
        char *nl = strchr(peer_buf[i], '\n');
        if (nl && !strncmp(peer_buf[i], "JOIN ", 5)) {
            *nl = 0;
            char nm[24];
            sanitize(nm, peer_buf[i] + 5, 15);
            snprintf(peer_buf[i], sizeof peer_buf[i], "%s", nm);   /* keeps the name there, marked joined */
            peer_len[i] = -1000;                                    /* (no more reading into it) */
            changed = 1;
        } else if (peer_len[i] < 0) peer_len[i] = -1000;
    }
    if (changed) {                                                  /* the list: host, then who joined, in order */
        nroster = 1;
        for (int i = 1; i < MAXP; i++)
            if (peers[i] >= 0 && peer_len[i] == -1000) snprintf(roster[nroster++], sizeof roster[0], "%s", peer_buf[i]);
        send_roster();
    }
}

/* everyone starts again, in the session */
static char **saved_argv;
void net_menu_set_argv(char **argv);
void net_menu_set_argv(char **argv) { saved_argv = argv; }
static void relaunch(void) {
    fprintf(stderr, "net: starting the online game again: USF_NET=%s\n", getenv("USF_NET"));
    fflush(stderr);
    close_all();
    unsetenv("USF_NETMENU");
    unsetenv("USF_SHOT");                                           /* (tests: the screenshots were of the menu) */
    if (saved_argv) execv("/proc/self/exe", saved_argv);
    fprintf(stderr, "net: could not start again (%s)\n", strerror(errno));
    set_status("NAO REINICIOU");
}
static void host_start(void) {
    if (nroster < 2) { set_status("ESPERE ALGUEM ENTRAR"); return; }
    char names[160] = "";
    for (int i = 0; i < nroster; i++) snprintf(names + strlen(names), sizeof names - strlen(names), "%s%s", i ? "," : "", roster[i]);
    int idx = 1;
    for (int i = 1; i < MAXP; i++)                                  /* each one: its player number */
        if (peers[i] >= 0 && peer_len[i] == -1000) {
            char m[256];
            snprintf(m, sizeof m, "GO %d %d %s\n", nroster, idx++, names);
            say(peers[i], m);
        }
    char e[32];
    setenv("USF_NET", "host:7777", 1);
    snprintf(e, sizeof e, "%d", nroster);
    setenv("USF_NET_PLAYERS", e, 1);
    setenv("USF_NET_NAMES", names, 1);
    unsetenv("USF_NET_SLOT");
    usleep(200000);                                                 /* the GOs leave before the sockets close */
    relaunch();
}

/* ---- finding rooms, joining one ---- */
static void browse_open(void) {
    close_all();
    listen_udp = socket(AF_INET, SOCK_DGRAM, 0);
    int one = 1;
    setsockopt(listen_udp, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET; a.sin_port = htons(BEACON_PORT); a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (listen_udp < 0 || bind(listen_udp, (struct sockaddr *)&a, sizeof a)) { set_status("NAO DA PARA PROCURAR"); return; }
    nonblock(listen_udp);
    status[0] = 0;
    bump();
}
static void browse_tick(void) {
    char m[256];
    struct sockaddr_in from;
    socklen_t fl = sizeof from;
    ssize_t k;
    double t = now_s();
    while (listen_udp >= 0 && (k = recvfrom(listen_udp, m, sizeof m - 1, 0, (struct sockaddr *)&from, &fl)) > 0) {
        m[k] = 0;
        unsigned id; int port, count, at = 0;
        if (sscanf(m, "RONL1 %u %d %d %n", &id, &port, &count, &at) != 3 || !at) continue;
        char addr[64];
        inet_ntop(AF_INET, &from.sin_addr, addr, sizeof addr);
        int r = 0;
        while (r < nrooms && rooms[r].id != id) r++;
        if (r == nrooms) { if (nrooms == 16) continue; nrooms++; snprintf(rooms[r].addr, sizeof rooms[r].addr, "%s", addr); bump(); }
        else if (!strcmp(rooms[r].addr, "127.0.0.1") && strcmp(addr, "127.0.0.1"))
            snprintf(rooms[r].addr, sizeof rooms[r].addr, "%s", addr);   /* the network's address, when both come */
        rooms[r].id = id; rooms[r].port = port; rooms[r].seen = t;
        if (rooms[r].count != count) bump();
        rooms[r].count = count;
        sanitize(rooms[r].name, m + at, 15);
    }
    for (int r = 0; r < nrooms; r++)                                 /* a room not heard of for 3 s is gone */
        if (t - rooms[r].seen > 3.0) { rooms[r] = rooms[--nrooms]; r--; bump(); }
}
static void join(const char *addr, int port) {
    close_all();
    char ps[16];
    snprintf(ps, sizeof ps, "%d", port);
    struct addrinfo hints = {0}, *res = NULL;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(addr, ps, &hints, &res)) { set_status("ENDERECO INVALIDO"); return; }
    for (struct addrinfo *r = res; r && lob < 0; r = r->ai_next) {
        int fd = socket(r->ai_family, SOCK_STREAM, 0);
        if (fd < 0) continue;
        nonblock(fd);
        if (connect(fd, r->ai_addr, r->ai_addrlen) && errno != EINPROGRESS) { close(fd); continue; }
        struct pollfd p = {fd, POLLOUT, 0};
        int err = 0;
        socklen_t el = sizeof err;
        if (poll(&p, 1, 2000) != 1 || getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el) || err) { close(fd); continue; }
        lob = fd;
    }
    freeaddrinfo(res);
    if (lob < 0) { set_status("NAO CONECTOU"); screen = S_BROWSE; browse_open(); return; }
    int one = 1;
    setsockopt(lob, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    char m[64];
    snprintf(m, sizeof m, "JOIN %s\n", name());
    say(lob, m);
    snprintf(host_addr, sizeof host_addr, "%s", addr);
    nroster = 0; lob_len = 0;
    screen = S_JOINED; sel = 0;
    set_status("");
}
static void joined_tick(void) {
    if (lob < 0) return;
    ssize_t k = recv(lob, lob_buf + lob_len, sizeof lob_buf - 1 - (size_t)lob_len, 0);
    if (k == 0 || (k < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
        close(lob); lob = -1; screen = S_BROWSE; browse_open(); set_status("O HOST FECHOU A SALA"); return;
    }
    if (k > 0) lob_len += (int)k;
    lob_buf[lob_len] = 0;
    char *nl;
    while ((nl = strchr(lob_buf, '\n'))) {
        *nl = 0;
        if (!strncmp(lob_buf, "ROSTER ", 7)) {
            nroster = 0;
            char *p = strchr(lob_buf, '\t');
            while (p && nroster < MAXP) {
                char *q = strchr(p + 1, '\t');
                if (q) *q = 0;
                snprintf(roster[nroster++], sizeof roster[0], "%s", p + 1);
                p = q;
            }
            bump();
        } else if (!strcmp(lob_buf, "FULL")) {
            close(lob); lob = -1; screen = S_BROWSE; browse_open(); set_status("SALA CHEIA"); return;
        } else if (!strncmp(lob_buf, "GO ", 3)) {
            int n = 0, slot = 0, at = 0;
            if (sscanf(lob_buf, "GO %d %d %n", &n, &slot, &at) >= 2) {
                char e[96], s[8];
                snprintf(e, sizeof e, "join:%s:%d", host_addr, LOBBY_PORT);
                setenv("USF_NET", e, 1);
                snprintf(s, sizeof s, "%d", slot);
                setenv("USF_NET_SLOT", s, 1);
                setenv("USF_NET_NAMES", lob_buf + at, 1);
                usleep(300000);                                     /* the host is closing its room: let it */
                relaunch();
                return;
            }
        } else if (!strcmp(lob_buf, "BYE")) {
            close(lob); lob = -1; screen = S_BROWSE; browse_open(); set_status("O HOST FECHOU A SALA"); return;
        }
        size_t rest = (size_t)lob_len - (size_t)(nl + 1 - lob_buf);
        memmove(lob_buf, nl + 1, rest + 1);
        lob_len = (int)rest;
    }
}

/* ---- the menu: rows of each screen ---- */
typedef struct { char text[48]; int action; } Row;
enum { A_NONE, A_HOST, A_BROWSE, A_CLOSE, A_START, A_CANCEL, A_ROOM, A_TYPEIP, A_BACK, A_CONNECT, A_LEAVE_SESSION };
static Row rows[24];
static int nrows;
static void build_rows(void) {
    nrows = 0;
#define ROW(t, a) do { snprintf(rows[nrows].text, sizeof rows[0].text, "%s", t); rows[nrows++].action = (a); } while (0)
    switch (screen) {
    case S_MAIN: ROW("CRIAR SALA", A_HOST); ROW("ENTRAR NUMA SALA", A_BROWSE); ROW("FECHAR", A_CLOSE); break;
    case S_HOST: ROW("COMECAR", A_START); ROW("FECHAR A SALA", A_CANCEL); break;
    case S_BROWSE:
        for (int r = 0; r < nrooms && nrows < 8; r++) {
            char t[48];
            snprintf(t, sizeof t, "%s  (%d/%d)", rooms[r].name, rooms[r].count, MAXP);
            ROW(t, A_ROOM + 100 * r);
        }
        ROW("DIGITAR IP", A_TYPEIP); ROW("VOLTAR", A_BACK); break;
    case S_IP: ROW("ENTRAR", A_CONNECT); ROW("VOLTAR", A_BACK); break;
    case S_JOINED: ROW("SAIR DA SALA", A_CANCEL); break;
    case S_SESSION: ROW("SAIR DA PARTIDA", A_LEAVE_SESSION); ROW("FECHAR", A_CLOSE); break;
    }
#undef ROW
    if (sel >= nrows) sel = nrows - 1;
    if (sel < 0) sel = 0;
}
static void go(int s) { screen = s; sel = 0; status[0] = 0; build_rows(); bump(); }
static void act(int a) {
    if (a >= A_ROOM && a < A_ROOM + 100 * 16 && (a - A_ROOM) % 100 == 0 && a != A_TYPEIP) {
        int r = (a - A_ROOM) / 100;
        if (r < nrooms) { char addr[64]; int port = rooms[r].port; snprintf(addr, sizeof addr, "%s", rooms[r].addr); join(addr, port); }
        return;
    }
    switch (a) {
    case A_HOST: if (!host_open()) go(S_HOST); else bump(); break;
    case A_BROWSE: browse_open(); go(S_BROWSE); break;
    case A_CLOSE: screen = S_CLOSED; bump(); break;
    case A_START: host_start(); break;
    case A_CANCEL: close_all(); go(S_MAIN); break;
    case A_TYPEIP: close_all(); ip_text[0] = 0; go(S_IP); break;
    case A_BACK: close_all(); if (screen == S_IP) { browse_open(); go(S_BROWSE); } else go(S_MAIN); break;
    case A_CONNECT: if (ip_text[0]) join(ip_text, LOBBY_PORT); else set_status("DIGITE O IP"); break;
    case A_LEAVE_SESSION: { void net_leave(void); net_leave(); screen = S_CLOSED; bump(); break; }
    }
}
static void back(void) {
    switch (screen) {
    case S_MAIN: case S_SESSION: screen = S_CLOSED; bump(); break;
    case S_HOST: case S_JOINED: close_all(); go(S_MAIN); break;
    case S_BROWSE: close_all(); go(S_MAIN); break;
    case S_IP: browse_open(); go(S_BROWSE); break;
    }
}

/* ---- input ---- */
int net_menu_open(void);
int net_menu_open(void) { return screen != S_CLOSED; }
void net_menu_toggle(void);
void net_menu_toggle(void) {
    if (screen != S_CLOSED) { if (screen == S_MAIN || screen == S_SESSION) { screen = S_CLOSED; bump(); } return; }
    go(net_active() ? S_SESSION : S_MAIN);
}
void net_menu_char(int ch);                     /* typed text (the address) */
void net_menu_char(int ch) {
    if (screen != S_IP) return;
    size_t n = strlen(ip_text);
    if (ch == '\b') { if (n) ip_text[n - 1] = 0; }
    else if (n + 1 < sizeof ip_text && ((ch >= '0' && ch <= '9') || ch == '.' || ch == ':' || (ch >= 'a' && ch <= 'z') || ch == '-'))
        { ip_text[n] = (char)ch; ip_text[n + 1] = 0; }
    bump();
}
static float px_of(int h) { return fmaxf(2.0f, (float)h / 200.0f); }
/* the rows' places, in fractions of the screen (the same for drawing and clicking) */
#define PX0 0.27f
#define PX1 0.73f
static float row_y(int i) { return 0.58f + 0.075f * (float)i - (nrows > 4 ? 0.075f * (float)(nrows - 4) * 0.5f : 0); }
void net_menu_click(float x, float y);
void net_menu_click(float x, float y) {
    if (screen == S_CLOSED) return;
    build_rows();
    for (int i = 0; i < nrows; i++)
        if (x >= PX0 + 0.03f && x <= PX1 - 0.03f && fabsf(y - row_y(i)) <= 0.03f) { sel = i; act(rows[i].action); bump(); return; }
}

/* once a frame (netplay.c, after Present): the sockets, and the pad / keys for moving in the menu */
void net_menu_tick(void);
void net_menu_tick(void) {
    if (lsock >= 0) host_tick();
    if (listen_udp >= 0) browse_tick();
    if (lob >= 0) joined_tick();
    static uint16_t prev;
    NetPad p;
    usf_local_pad(&p);
    uint16_t b = p.buttons, down = (uint16_t)(b & ~prev);
    prev = b;
    const char *auto_open = getenv("USF_NETMENU");                  /* tests: open the menu at this frame */
    if (auto_open && g_dev.frames == (uint32_t)atoi(auto_open) && screen == S_CLOSED) net_menu_toggle();
    if (screen == S_CLOSED) return;
    if (screen == S_IP && g_dev.frames % 30 == 0) bump();          /* the cursor blinks */
    build_rows();
    if (down & 0x0001) { sel = (sel + nrows - 1) % nrows; bump(); }
    if (down & 0x0002) { sel = (sel + 1) % nrows; bump(); }
    if (down & 0x1000) { act(rows[sel].action); bump(); }
    else if ((down & 0x0010) || ((down & 0x2000) && screen != S_IP)) back();   /* Esc / Start, B (not while typing) */
}

/* ---- drawing (touch.c calls it inside its picture) ---- */
int net_menu_visible(void);
int net_menu_visible(void) {
    if (screen != S_CLOSED) return 1;
    return net_active() && g_dev.frames < 600;                     /* the players, for the first 10 s of a session */
}
const char *net_name(int slot);
void net_menu_draw(int w, int h) {
    const uint32_t RED = 0x780000u, RIM = 0x3A0000u, ORANGE = 0xF89018u, WHITE = 0xF8F8F8u, FIELD = 0x5A0000u, GREY = 0xB0A090u;
    float px = px_of(h), big = fmaxf(2.0f, (float)h / 140.0f);
    if (screen == S_CLOSED) {                                         /* a session's first seconds: who plays */
        char t[160] = "ONLINE:";
        for (int s = 0; s < net_players(); s++) snprintf(t + strlen(t), sizeof t - strlen(t), "  %d %s", s + 1, net_name(s));
        ui_rect(0, 0, (float)w, h * 0.07f, 0x000000u, 0.5f);
        ui_text(t, w * 0.5f, h * 0.035f, px, WHITE, 1.0f);
        return;
    }
    build_rows();
    ui_rect(0, 0, (float)w, (float)h, 0x000000u, 0.45f);
    float X0 = PX0 * w, X1 = PX1 * w, Y0 = 0.12f * h, Y1 = 0.90f * h, e = h / 120.0f;
    ui_rect(X0 - e, Y0 - e, X1 + e, Y1 + e, RIM, 1.0f);
    ui_rect(X0, Y0, X1, Y1, RED, 1.0f);
    char title[64], line[96];
    switch (screen) {
    case S_MAIN: snprintf(title, sizeof title, "ONLINE"); break;
    case S_HOST: snprintf(title, sizeof title, "SUA SALA"); break;
    case S_BROWSE: snprintf(title, sizeof title, "SALAS NA REDE"); break;
    case S_IP: snprintf(title, sizeof title, "IP DO HOST"); break;
    case S_JOINED: snprintf(title, sizeof title, "SALA DE %s", nroster ? roster[0] : "..."); break;
    default: snprintf(title, sizeof title, "PARTIDA ONLINE"); break;
    }
    ui_text(title, (X0 + X1) / 2, Y0 + 0.07f * h, big, ORANGE, 1.0f);
    float y = Y0 + 0.15f * h;
    if (screen == S_MAIN) {
        snprintf(line, sizeof line, "SEU NOME: %s", name());
        ui_text(line, (X0 + X1) / 2, y, px, WHITE, 1.0f);
        ui_text("ATE 4 JOGADORES, CADA UM NO SEU PC", (X0 + X1) / 2, y + 0.05f * h, px * 0.8f, GREY, 1.0f);
    } else if (screen == S_HOST || screen == S_JOINED || screen == S_SESSION) {
        if (screen == S_HOST) {
            char ip[64];
            local_ip(ip, sizeof ip);
            snprintf(line, sizeof line, "IP %s  PORTA %d", ip, LOBBY_PORT);
            ui_text(line, (X0 + X1) / 2, y - 0.02f * h, px * 0.8f, GREY, 1.0f);
        }
        static const char *chars[MAXP] = {"RAYMAN", "GLOBOX", "TEENSY", "TEENSY"};
        int n = screen == S_SESSION ? net_players() : nroster;
        for (int i = 0; i < MAXP; i++) {
            float ry = y + 0.04f * h + 0.055f * h * (float)i;
            ui_rect(X0 + 0.03f * w, ry - 0.022f * h, X1 - 0.03f * w, ry + 0.022f * h, FIELD, 0.85f);
            const char *nm = screen == S_SESSION ? (i < n ? net_name(i) : NULL) : (i < n ? roster[i] : NULL);
            if (nm) {
                snprintf(line, sizeof line, "%d  %s%s", i + 1, nm, i == 0 ? "  (HOST)" : "");
                ui_text_left(line, X0 + 0.045f * w, ry, px, WHITE);
                ui_text(chars[i], X1 - 0.09f * w, ry, px * 0.8f, ORANGE, 1.0f);
            } else ui_text_left("-  LIVRE", X0 + 0.045f * w, ry, px, GREY);
        }
        if (screen == S_JOINED) ui_text("ESPERANDO O HOST COMECAR", (X0 + X1) / 2, row_y(0) - 0.06f * h, px * 0.8f, GREY, 1.0f);
    } else if (screen == S_BROWSE) {
        if (!nrooms) ui_text("PROCURANDO SALAS...", (X0 + X1) / 2, y + 0.04f * h, px, GREY, 1.0f);
    } else if (screen == S_IP) {
        ui_rect(X0 + 0.05f * w, y - 0.03f * h, X1 - 0.05f * w, y + 0.03f * h, FIELD, 0.85f);
        snprintf(line, sizeof line, "%s%s", ip_text, (g_dev.frames / 30) % 2 ? "-" : " ");
        ui_text(line, (X0 + X1) / 2, y, px * 1.2f, WHITE, 1.0f);
        ui_text("DIGITE COM O TECLADO", (X0 + X1) / 2, y + 0.06f * h, px * 0.8f, GREY, 1.0f);
    }
    for (int i = 0; i < nrows; i++) {
        float ry = row_y(i) * h;
        int on = i == sel;
        if (on) ui_rect(X0 + 0.03f * w, ry - 0.03f * h, X1 - 0.03f * w, ry + 0.03f * h, 0xA01000u, 1.0f);
        ui_text(rows[i].text, (X0 + X1) / 2, ry, px * 1.1f, on ? WHITE : ORANGE, 1.0f);
    }
    if (status[0]) ui_text(status, (X0 + X1) / 2, Y1 - 0.035f * h, px * 0.9f, 0xFFD040u, 1.0f);
}

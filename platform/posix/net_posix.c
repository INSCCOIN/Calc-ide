/* net_posix.c - net.h on a PC: real sockets, pretend Wi-Fi.
 *
 * The PC is already on a network, so "joining" just records the name
 * (the password "wrong" fails, for tests). Everything else - DNS, TCP,
 * UDP, ping - is real, so wget, httpd and wireless xfer can be tested
 * here before they reach a Pico 2 W.
 */
#include "net.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/ip_icmp.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static int fds[NET_MAX_SOCKS];
/* the PC is online from the start; `wifi off` makes it pretend not to be */
static int inited, up = 1;
static char cur_ssid[33] = "(PC network)";

static void init(void)
{
    int i;
    if (inited) return;
    for (i = 0; i < NET_MAX_SOCKS; i++) fds[i] = -1;
    inited = 1;
}

static uint32_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

static int slot(int fd)
{
    int i;
    init();
    for (i = 0; i < NET_MAX_SOCKS; i++)
        if (fds[i] < 0) { fds[i] = fd; return i; }
    close(fd);
    return NET_EFULL;
}

static int fd_of(int h)
{
    init();
    return h >= 0 && h < NET_MAX_SOCKS ? fds[h] : -1;
}

/* wait for fd to be readable/writable, checking the break key */
static int wait_fd(int fd, short ev, int timeout_ms)
{
    uint32_t end = now_ms() + (uint32_t)(timeout_ms < 0 ? 0 : timeout_ms);
    for (;;) {
        struct pollfd p = {fd, ev, 0};
        int left = (int)(end - now_ms()), r;
        if (left < 0) left = 0;
        r = poll(&p, 1, left > 50 ? 50 : left);
        if (r > 0) return 1;
        if (r < 0 && errno != EINTR) return NET_EERR;
        if (net_break_check && net_break_check()) return NET_EBREAK;
        if ((int32_t)(now_ms() - end) >= 0) return NET_ETIMEOUT;
    }
}

int net_supported(void) { return 1; }
void net_reclock(void) {}
uint32_t net_radio_khz(void) { return 0; }

int net_wifi_scan(net_ap *out, int max, int timeout_ms)
{
    static const net_ap fake[] = {{"(PC network)", -40, 6, 1}, {"HomeNet", -55, 1, 1}, {"CoffeeShop", -78, 11, 0}};
    int i, n = (int)(sizeof fake / sizeof fake[0]);
    (void)timeout_ms;
    for (i = 0; i < n && i < max; i++) out[i] = fake[i];
    return i;
}

int net_wifi_join(const char *ssid, const char *pass, int timeout_ms)
{
    (void)timeout_ms;
    if (pass && !strcmp(pass, "wrong")) { up = 0; return NET_EAUTH; }
    snprintf(cur_ssid, sizeof cur_ssid, "%s", ssid);
    up = 1;
    return NET_OK;
}

void net_wifi_leave(void) { up = 0; cur_ssid[0] = 0; }
int net_wifi_up(void) { return up; }
void net_set_hostname(const char *name) { (void)name; }

int net_wifi_info(char *ssid, uint32_t *ip, uint32_t *gw, int *rssi)
{
    if (ssid) strcpy(ssid, up ? cur_ssid : "");
    if (ip) *ip = up ? 0x7F000001 : 0;
    if (gw) *gw = 0;
    if (rssi) *rssi = up ? -40 : 0;
    return up;
}

int net_resolve(const char *host, uint32_t *ip, int timeout_ms)
{
    struct addrinfo hints, *res = 0;
    (void)timeout_ms;
    if (net_parse_ip(host, ip)) return NET_OK;
    if (!up) return NET_ENOWIFI;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    if (getaddrinfo(host, 0, &hints, &res) || !res) return NET_ENOHOST;
    *ip = ntohl(((struct sockaddr_in *)res->ai_addr)->sin_addr.s_addr);
    freeaddrinfo(res);
    return NET_OK;
}

static void sin_of(struct sockaddr_in *a, uint32_t ip, int port)
{
    memset(a, 0, sizeof *a);
    a->sin_family = AF_INET;
    a->sin_port = htons((uint16_t)port);
    a->sin_addr.s_addr = htonl(ip);
}

int net_connect(uint32_t ip, int port, int timeout_ms)
{
    struct sockaddr_in a;
    int fd, r, err = 0;
    socklen_t el = sizeof err;
    if (!up) return NET_ENOWIFI;
    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return NET_EERR;
    fcntl(fd, F_SETFL, O_NONBLOCK);
    sin_of(&a, ip, port);
    if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0 && errno != EINPROGRESS) { close(fd); return NET_EERR; }
    r = wait_fd(fd, POLLOUT, timeout_ms);
    if (r < 0) { close(fd); return r; }
    getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &el);
    if (err) { close(fd); return NET_EERR; }
    return slot(fd);
}

int net_listen(int port)
{
    struct sockaddr_in a;
    int fd = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    if (!up) { if (fd >= 0) close(fd); return NET_ENOWIFI; }
    if (fd < 0) return NET_EERR;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    fcntl(fd, F_SETFL, O_NONBLOCK);
    sin_of(&a, 0, port);
    if (bind(fd, (struct sockaddr *)&a, sizeof a) < 0 || listen(fd, 4) < 0) { close(fd); return NET_EERR; }
    return slot(fd);
}

int net_accept(int lh, int timeout_ms, uint32_t *peer)
{
    struct sockaddr_in a;
    socklen_t al = sizeof a;
    int fd = fd_of(lh), c, r;
    if (fd < 0) return NET_EERR;
    r = wait_fd(fd, POLLIN, timeout_ms);
    if (r < 0) return r;
    c = accept(fd, (struct sockaddr *)&a, &al);
    if (c < 0) return NET_ETIMEOUT;
    fcntl(c, F_SETFL, O_NONBLOCK);
    if (peer) *peer = ntohl(a.sin_addr.s_addr);
    return slot(c);
}

int net_send(int h, const void *buf, int n)
{
    int fd = fd_of(h), done = 0;
    if (fd < 0) return NET_EERR;
    while (done < n) {
        ssize_t w = send(fd, (const char *)buf + done, (size_t)(n - done), MSG_NOSIGNAL);
        if (w > 0) { done += (int)w; continue; }
        if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            int r = wait_fd(fd, POLLOUT, 10000);
            if (r < 0) return r;
            continue;
        }
        return NET_EERR;
    }
    return n;
}

int net_recv(int h, void *buf, int n, int timeout_ms)
{
    int fd = fd_of(h), r;
    ssize_t got;
    if (fd < 0) return NET_EERR;
    r = wait_fd(fd, POLLIN, timeout_ms);
    if (r < 0) return r;
    got = recv(fd, buf, (size_t)n, 0);
    if (got > 0) return (int)got;
    if (got == 0) return NET_ECLOSED;
    return errno == EAGAIN ? NET_ETIMEOUT : NET_EERR;
}

void net_close(int h)
{
    int fd = fd_of(h);
    if (fd >= 0) { close(fd); fds[h] = -1; }
}

int net_udp_open(int port)
{
    struct sockaddr_in a;
    int fd = socket(AF_INET, SOCK_DGRAM, 0), one = 1;
    if (!up) { if (fd >= 0) close(fd); return NET_ENOWIFI; }
    if (fd < 0) return NET_EERR;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
    sin_of(&a, 0, port);
    if (bind(fd, (struct sockaddr *)&a, sizeof a) < 0) { close(fd); return NET_EERR; }
    return slot(fd);
}

int net_udp_send(int h, uint32_t ip, int port, const void *buf, int n)
{
    struct sockaddr_in a;
    int fd = fd_of(h);
    if (fd < 0) return NET_EERR;
    sin_of(&a, ip, port);
    return sendto(fd, buf, (size_t)n, 0, (struct sockaddr *)&a, sizeof a) == n ? n : NET_EERR;
}

int net_udp_recv(int h, void *buf, int n, uint32_t *ip, int *port, int timeout_ms)
{
    struct sockaddr_in a;
    socklen_t al = sizeof a;
    int fd = fd_of(h), r;
    ssize_t got;
    if (fd < 0) return NET_EERR;
    r = wait_fd(fd, POLLIN, timeout_ms);
    if (r < 0) return r;
    got = recvfrom(fd, buf, (size_t)n, 0, (struct sockaddr *)&a, &al);
    if (got < 0) return NET_EERR;
    if (ip) *ip = ntohl(a.sin_addr.s_addr);
    if (port) *port = ntohs(a.sin_port);
    return (int)got;
}

static uint16_t csum(const void *p, int n)
{
    const uint8_t *b = p;
    uint32_t s = 0;
    int i;
    for (i = 0; i + 1 < n; i += 2) s += (uint32_t)(b[i] << 8 | b[i + 1]);
    if (n & 1) s += (uint32_t)b[n - 1] << 8;
    while (s >> 16) s = (s & 0xFFFF) + (s >> 16);
    return (uint16_t)~s;
}

int net_ping(uint32_t ip, int seq, int timeout_ms)
{
    struct sockaddr_in a;
    uint8_t pkt[64], in[256];
    int fd, raw = 0, r;
    uint32_t t0, end;
    uint16_t c;
    if (!up) return NET_ENOWIFI;
    /* unprivileged ICMP sockets first (Linux, macOS), raw ones as root */
    fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_ICMP);
    if (fd < 0) { fd = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP); raw = 1; }
    if (fd < 0) return NET_ENOTSUP;
    memset(pkt, 0, sizeof pkt);
    pkt[0] = 8;                                   /* echo request */
    pkt[4] = 0x43; pkt[5] = 0x49;                 /* id "CI" */
    pkt[6] = (uint8_t)(seq >> 8); pkt[7] = (uint8_t)seq;
    memcpy(pkt + 8, "CalcIDE ping", 12);
    c = csum(pkt, sizeof pkt);
    pkt[2] = (uint8_t)(c >> 8); pkt[3] = (uint8_t)c;
    sin_of(&a, ip, 0);
    t0 = now_ms();
    if (sendto(fd, pkt, sizeof pkt, 0, (struct sockaddr *)&a, sizeof a) < 0) { close(fd); return NET_EERR; }
    end = t0 + (uint32_t)timeout_ms;
    for (;;) {
        int left = (int)(end - now_ms());
        ssize_t got;
        uint8_t *icmp;
        if (left <= 0) { close(fd); return NET_ETIMEOUT; }
        r = wait_fd(fd, POLLIN, left);
        if (r < 0) { close(fd); return r; }
        got = recv(fd, in, sizeof in, 0);
        if (got <= 0) continue;
        icmp = in;
        if (raw) { int hl = (in[0] & 15) * 4; if (got < hl + 8) continue; icmp = in + hl; }
        if (icmp[0] == 0 && icmp[6] == pkt[6] && icmp[7] == pkt[7]) break;   /* echo reply */
    }
    close(fd);
    r = (int)(now_ms() - t0);
    return r;
}

uint32_t net_random(void)
{
    static int seeded;
    uint32_t v;
    FILE *f = fopen("/dev/urandom", "rb");
    if (f && fread(&v, sizeof v, 1, f) == 1) { fclose(f); return v; }
    if (f) fclose(f);
    if (!seeded) { srand((unsigned)time(0) ^ (unsigned)getpid()); seeded = 1; }
    return (uint32_t)rand() << 16 ^ (uint32_t)rand();
}

void net_diag(void (*log)(const char *fmt, ...)) { log("PC build: using the PC's network, no radio to test"); }

/* net_cyw43.c - net.h on the Pico 2 W: the CYW43439 radio and lwIP.
 *
 * lwIP runs in the background (pico_cyw43_arch_lwip_threadsafe_background):
 * its callbacks fill the per-handle queues below from a low-priority
 * interrupt, and the blocking calls here take the lwIP lock, look, and
 * sleep a millisecond between looks. The radio starts on first use.
 */
#include "net.h"
#include "hal.h"
#include <string.h>
#include <stdio.h>
#include "pico/cyw43_arch.h"
#include "pico/time.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "cyw43_internal.h"
#include "pico/cyw43_driver.h"
#include "pico/lwip_nosys.h"
#include "console.h"
#include "hardware/exception.h"
#include "hardware/timer.h"
#if PICO_RP2350
#include "hardware/structs/m33_eppb.h"
#endif
#include "hardware/structs/io_bank0.h"
#include <stdarg.h>
#include "pico/rand.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"
#include "lwip/raw.h"
#include "lwip/dns.h"
#include "lwip/icmp.h"
#include "lwip/inet_chksum.h"
#include "lwip/prot/ip4.h"

enum { S_FREE, S_TCP, S_LISTEN, S_UDP };
#define MAX_PENDING 4
#define MAX_UDPQ 4

typedef struct {
    int kind;
    struct tcp_pcb *pcb;
    struct udp_pcb *upcb;
    struct pbuf *rx;                /* received, not read yet */
    int rx_off;
    volatile int closed, failed, connected;
    int pending[MAX_PENDING];       /* listen: accepted handles */
    volatile int npending;
    struct { struct pbuf *p; uint32_t ip; uint16_t port; } uq[MAX_UDPQ];
    volatile int uqn;
} Sock;

static Sock socks[NET_MAX_SOCKS];
static int started, start_failed;
static char hostname[32] = "picocalc";
static char joined[33];             /* the network we are on */

#define LOCK()   cyw43_arch_lwip_begin()
#define UNLOCK() cyw43_arch_lwip_end()

static void catch_faults(void);
static void clear_gpio_irqs(void);

/* The SDK's PIO SPI program (spi_gap01_sample0) is timed for a fast bus:
 * the radio answers at 37.5 MHz (clk_sys / (2 * divider)) and not at half
 * that, nor at 75 MHz. So the divider follows clk_sys: 2 at 150 MHz, 4 at
 * 300 MHz, a fraction in between. net_reclock() is called on every speed
 * change and re-times a running radio too. */
#define RADIO_SPI_HZ 37500000u
typedef struct { PIO pio; uint pio_offset; uint pio_sm; } bus_head;   /* the start of the SDK's bus_data_t */
static uint32_t div256;

static void radio_div(uint32_t *d)
{
    uint64_t hz = clock_get_hz(clk_sys);
    uint32_t v = (uint32_t)((hz * 256u + 2u * RADIO_SPI_HZ - 1u) / (2u * RADIO_SPI_HZ));  /* round up: never faster */
    *d = v < 256 ? 256 : v;
}

void net_reclock(void)
{
    radio_div(&div256);
    cyw43_set_pio_clkdiv_int_frac8(div256 >> 8, (uint8_t)(div256 & 255));
    cyw43_int_t *ll = (cyw43_int_t *)&cyw43_state.cyw43_ll;
    if (ll->bus_data) {
        bus_head *b = (bus_head *)ll->bus_data;
        LOCK();
        pio_sm_set_clkdiv_int_frac8(b->pio, b->pio_sm, div256 >> 8, (uint8_t)(div256 & 255));
        UNLOCK();
    }
}

uint32_t net_radio_khz(void)
{
    uint32_t d;
    radio_div(&d);
    return (uint32_t)((uint64_t)clock_get_hz(clk_sys) * 128u / d / 1000u);
}

static int start(void)
{
    if (started) return 1;
    if (start_failed) return 0;
    net_reclock();
    catch_faults();
    clear_gpio_irqs();
    __asm volatile("cpsie i" : : : "memory");      /* see main() */
    if (cyw43_arch_init()) { start_failed = 1; return 0; }   /* -> NET_ERADIO */
    cyw43_arch_enable_sta_mode();
    started = 1;
    return 1;
}

int net_supported(void) { return 1; }

/* wait for cond() up to timeout_ms; 1 if it came true */
static int wait_for(int (*cond)(void *), void *arg, int timeout_ms)
{
    uint32_t start_ms = hal_millis(), last_brk = start_ms;
    for (;;) {
        int r;
        LOCK();
        r = cond(arg);
        UNLOCK();
        if (r) return 1;
        if ((int)(hal_millis() - start_ms) >= timeout_ms) return NET_ETIMEOUT;
        if (hal_millis() - last_brk >= 50) {
            last_brk = hal_millis();
            if (net_break_check && net_break_check()) return NET_EBREAK;
        }
        sleep_ms(1);
    }
}

static uint32_t ip_of(const ip_addr_t *a) { return lwip_ntohl(ip4_addr_get_u32(ip_2_ip4(a))); }
static void to_ip(ip_addr_t *a, uint32_t ip) { IP4_ADDR(ip_2_ip4(a), ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255); IP_SET_TYPE(a, IPADDR_TYPE_V4); }

/* ---- Wi-Fi ---------------------------------------------------------- */

typedef struct { net_ap *out; int max, n; } ScanCtx;

static int scan_cb(void *env, const cyw43_ev_scan_result_t *r)
{
    ScanCtx *s = env;
    int i, len = r->ssid_len < 32 ? r->ssid_len : 32;
    char name[33];
    if (!len) return 0;                                 /* hidden network */
    memcpy(name, r->ssid, (size_t)len);
    name[len] = 0;
    for (i = 0; i < s->n; i++)
        if (!strcmp(s->out[i].ssid, name)) {            /* the same name on another radio: keep the strongest */
            if (r->rssi > s->out[i].rssi) { s->out[i].rssi = r->rssi; s->out[i].channel = r->channel; }
            return 0;
        }
    if (s->n >= s->max) return 0;
    strcpy(s->out[s->n].ssid, name);
    s->out[s->n].rssi = r->rssi;
    s->out[s->n].channel = r->channel;
    s->out[s->n].secure = r->auth_mode != 0;
    s->n++;
    return 0;
}

static int scan_done(void *a) { (void)a; return !cyw43_wifi_scan_active(&cyw43_state); }

int net_wifi_scan(net_ap *out, int max, int timeout_ms)
{
    static net_ap results[32];
    static ScanCtx s;           /* static: a late callback must not land on a dead stack */
    cyw43_wifi_scan_options_t opts;
    int r, i;
    if (!start()) return NET_ERADIO;
    if (cyw43_wifi_scan_active(&cyw43_state)) wait_for(scan_done, 0, 3000);
    memset(&opts, 0, sizeof opts);
    LOCK();
    s.out = results;
    s.max = 32;
    s.n = 0;
    r = cyw43_wifi_scan(&cyw43_state, &opts, &s, scan_cb);
    UNLOCK();
    if (r) return NET_EERR;
    r = wait_for(scan_done, 0, timeout_ms);
    if (r == NET_EBREAK) return r;
    LOCK();
    for (i = 0; i < s.n && i < max; i++) out[i] = results[i];
    UNLOCK();
    return i;
}

static int link_settled(void *a)
{
    int st = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
    *(int *)a = st;
    return st == CYW43_LINK_UP || st == CYW43_LINK_FAIL || st == CYW43_LINK_NONET || st == CYW43_LINK_BADAUTH;
}

int net_wifi_join(const char *ssid, const char *pass, int timeout_ms)
{
    int st = 0, r;
    if (!start()) return NET_ERADIO;
    LOCK();
    netif_set_hostname(&cyw43_state.netif[CYW43_ITF_STA], hostname);
    UNLOCK();
    cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    if (cyw43_arch_wifi_connect_async(ssid, pass && *pass ? pass : 0,
                                      pass && *pass ? CYW43_AUTH_WPA2_MIXED_PSK : CYW43_AUTH_OPEN))
        return NET_EERR;
    r = wait_for(link_settled, &st, timeout_ms);
    if (r == 1 && st == CYW43_LINK_UP) { snprintf(joined, sizeof joined, "%s", ssid); return NET_OK; }
    cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    if (r == NET_EBREAK) return r;
    if (st == CYW43_LINK_BADAUTH) return NET_EAUTH;
    if (st == CYW43_LINK_NONET) return NET_ENONET;
    return r == NET_ETIMEOUT ? NET_ETIMEOUT : NET_EERR;
}

void net_wifi_leave(void)
{
    if (started) cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    joined[0] = 0;
}

int net_wifi_up(void)
{
    return started && cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) == CYW43_LINK_UP;
}

int net_wifi_info(char *ssid, uint32_t *ip, uint32_t *gw, int *rssi)
{
    struct netif *n;
    int32_t rs = 0;
    if (!net_wifi_up()) {
        if (ssid) ssid[0] = 0;
        if (ip) *ip = 0;
        if (gw) *gw = 0;
        if (rssi) *rssi = 0;
        return 0;
    }
    n = &cyw43_state.netif[CYW43_ITF_STA];
    if (ssid) strcpy(ssid, joined);
    LOCK();
    if (ip) *ip = lwip_ntohl(ip4_addr_get_u32(netif_ip4_addr(n)));
    if (gw) *gw = lwip_ntohl(ip4_addr_get_u32(netif_ip4_gw(n)));
    UNLOCK();
    cyw43_wifi_get_rssi(&cyw43_state, &rs);
    if (rssi) *rssi = (int)rs;
    return 1;
}

void net_set_hostname(const char *name)
{
    snprintf(hostname, sizeof hostname, "%s", name && *name ? name : "picocalc");
}

/* ---- DNS ------------------------------------------------------------ */

/* one lookup at a time; the context is static so that an answer arriving
 * after a timeout lands somewhere harmless (and is matched by name) */
static struct { volatile int done, ok; ip_addr_t addr; char name[DNS_MAX_NAME_LENGTH]; } dq;

static void dns_cb(const char *name, const ip_addr_t *addr, void *arg)
{
    (void)arg;
    if (!name || strcmp(name, dq.name)) return;        /* a stale answer */
    if (addr) { dq.addr = *addr; dq.ok = 1; }
    dq.done = 1;
}

static int dns_done(void *a) { (void)a; return dq.done; }

int net_resolve(const char *host, uint32_t *ip, int timeout_ms)
{
    ip_addr_t addr;
    err_t e;
    int r;
    if (net_parse_ip(host, ip)) return NET_OK;
    if (!net_wifi_up()) return NET_ENOWIFI;
    LOCK();
    snprintf(dq.name, sizeof dq.name, "%s", host);
    dq.done = dq.ok = 0;
    e = dns_gethostbyname(host, &addr, dns_cb, 0);
    UNLOCK();
    if (e == ERR_OK) { *ip = ip_of(&addr); return NET_OK; }
    if (e != ERR_INPROGRESS) return NET_ENOHOST;
    r = wait_for(dns_done, 0, timeout_ms);
    if (r != 1) return r == NET_EBREAK ? r : NET_ENOHOST;
    if (!dq.ok) return NET_ENOHOST;
    *ip = ip_of(&dq.addr);
    return NET_OK;
}

/* ---- TCP ------------------------------------------------------------ */

static int new_slot(int kind)
{
    int i;
    for (i = 0; i < NET_MAX_SOCKS; i++)
        if (socks[i].kind == S_FREE) {
            memset(&socks[i], 0, sizeof socks[i]);
            socks[i].kind = kind;
            return i;
        }
    return NET_EFULL;
}

static Sock *get(int h, int kind)
{
    if (h < 0 || h >= NET_MAX_SOCKS || socks[h].kind == S_FREE) return 0;
    if (kind >= 0 && socks[h].kind != kind) return 0;
    return &socks[h];
}

static err_t on_recv(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    Sock *s = arg;
    (void)pcb; (void)err;
    if (!s) { if (p) pbuf_free(p); return ERR_OK; }
    if (!p) { s->closed = 1; return ERR_OK; }
    if (s->rx) pbuf_cat(s->rx, p); else s->rx = p;
    return ERR_OK;
}

static void on_err(void *arg, err_t err)
{
    Sock *s = arg;
    (void)err;
    if (!s) return;
    s->pcb = 0;                 /* lwIP has freed it */
    s->failed = 1;
    s->closed = 1;
}

static err_t on_connected(void *arg, struct tcp_pcb *pcb, err_t err)
{
    Sock *s = arg;
    (void)pcb;
    if (err == ERR_OK) s->connected = 1; else s->failed = 1;
    return ERR_OK;
}

static void attach(Sock *s, struct tcp_pcb *pcb)
{
    s->pcb = pcb;
    tcp_arg(pcb, s);
    tcp_recv(pcb, on_recv);
    tcp_err(pcb, on_err);
    tcp_nagle_disable(pcb);
}

static int conn_settled(void *a) { Sock *s = a; return s->connected || s->failed; }

int net_connect(uint32_t ip, int port, int timeout_ms)
{
    ip_addr_t addr;
    struct tcp_pcb *pcb;
    int h, r;
    err_t e;
    if (!net_wifi_up()) return NET_ENOWIFI;
    LOCK();
    h = new_slot(S_TCP);
    if (h < 0) { UNLOCK(); return h; }
    pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
    if (!pcb) { socks[h].kind = S_FREE; UNLOCK(); return NET_EFULL; }
    attach(&socks[h], pcb);
    to_ip(&addr, ip);
    e = tcp_connect(pcb, &addr, (u16_t)port, on_connected);
    UNLOCK();
    if (e != ERR_OK) { net_close(h); return NET_EERR; }
    r = wait_for(conn_settled, &socks[h], timeout_ms);
    if (r != 1 || socks[h].failed) { net_close(h); return r == 1 ? NET_EERR : r; }
    return h;
}

static err_t on_accept(void *arg, struct tcp_pcb *npcb, err_t err)
{
    Sock *l = arg;
    int h;
    if (err != ERR_OK || !npcb) return ERR_VAL;
    if (l->npending >= MAX_PENDING || (h = new_slot(S_TCP)) < 0) { tcp_abort(npcb); return ERR_ABRT; }
    attach(&socks[h], npcb);
    socks[h].connected = 1;
    l->pending[l->npending++] = h;
    return ERR_OK;
}

int net_listen(int port)
{
    struct tcp_pcb *pcb, *lp;
    int h;
    if (!net_wifi_up()) return NET_ENOWIFI;
    LOCK();
    h = new_slot(S_LISTEN);
    if (h < 0) { UNLOCK(); return h; }
    pcb = tcp_new_ip_type(IPADDR_TYPE_V4);
    if (!pcb) { socks[h].kind = S_FREE; UNLOCK(); return NET_EFULL; }
    ip_set_option(pcb, SOF_REUSEADDR);
    if (tcp_bind(pcb, IP_ANY_TYPE, (u16_t)port) != ERR_OK || !(lp = tcp_listen_with_backlog(pcb, MAX_PENDING))) {
        tcp_close(pcb);
        socks[h].kind = S_FREE;
        UNLOCK();
        return NET_EERR;
    }
    socks[h].pcb = lp;
    tcp_arg(lp, &socks[h]);
    tcp_accept(lp, on_accept);
    UNLOCK();
    return h;
}

static int has_pending(void *a) { return ((Sock *)a)->npending > 0; }

int net_accept(int lh, int timeout_ms, uint32_t *peer)
{
    Sock *l = get(lh, S_LISTEN);
    int r, h;
    if (!l) return NET_EERR;
    r = wait_for(has_pending, l, timeout_ms);
    if (r != 1) return r;
    LOCK();
    h = l->pending[0];
    memmove(l->pending, l->pending + 1, sizeof l->pending[0] * (size_t)(MAX_PENDING - 1));
    l->npending--;
    if (peer && socks[h].pcb) *peer = ip_of(&socks[h].pcb->remote_ip);
    UNLOCK();
    return h;
}

typedef struct { Sock *s; int need; } SendWait;

static int can_send(void *a)
{
    SendWait *w = a;
    if (!w->s->pcb || w->s->failed) return 1;
    return tcp_sndbuf(w->s->pcb) >= (u16_t)w->need && tcp_sndqueuelen(w->s->pcb) < TCP_SND_QUEUELEN - 2;
}

int net_send(int h, const void *buf, int n)
{
    Sock *s = get(h, S_TCP);
    const uint8_t *p = buf;
    int done = 0;
    if (!s) return NET_EERR;
    while (done < n) {
        SendWait w;
        int chunk = n - done, r;
        if (chunk > TCP_MSS) chunk = TCP_MSS;
        w.s = s;
        w.need = chunk;
        r = wait_for(can_send, &w, 15000);
        if (r != 1) return r;
        LOCK();
        if (!s->pcb || s->failed) { UNLOCK(); return NET_EERR; }
        if (tcp_write(s->pcb, p + done, (u16_t)chunk, TCP_WRITE_FLAG_COPY) != ERR_OK) { UNLOCK(); sleep_ms(2); continue; }
        tcp_output(s->pcb);
        UNLOCK();
        done += chunk;
    }
    return n;
}

static int readable(void *a) { Sock *s = a; return s->rx || s->closed; }

int net_recv(int h, void *buf, int n, int timeout_ms)
{
    Sock *s = get(h, S_TCP);
    int r, got = 0;
    if (!s) return NET_EERR;
    r = wait_for(readable, s, timeout_ms);
    if (r != 1) return r;
    LOCK();
    while (s->rx && got < n) {
        struct pbuf *p = s->rx;
        int k = p->len - s->rx_off;
        if (k > n - got) k = n - got;
        memcpy((uint8_t *)buf + got, (uint8_t *)p->payload + s->rx_off, (size_t)k);
        got += k;
        s->rx_off += k;
        if (s->rx_off >= p->len) {
            s->rx = p->next;
            if (s->rx) pbuf_ref(s->rx);
            pbuf_free(p);
            s->rx_off = 0;
        }
    }
    if (got && s->pcb) tcp_recved(s->pcb, (u16_t)got);   /* open the window again */
    UNLOCK();
    if (got) return got;
    return s->failed ? NET_EERR : NET_ECLOSED;
}

void net_close(int h)
{
    Sock *s = get(h, -1);
    int i;
    if (!s) return;
    LOCK();
    if (s->kind == S_LISTEN) {
        for (i = 0; i < s->npending; i++) {
            Sock *c = &socks[s->pending[i]];
            if (c->pcb) { tcp_arg(c->pcb, 0); tcp_abort(c->pcb); }
            if (c->rx) pbuf_free(c->rx);
            c->kind = S_FREE;
        }
        if (s->pcb) { tcp_arg(s->pcb, 0); tcp_close(s->pcb); }
    } else if (s->kind == S_TCP) {
        if (s->pcb) {
            tcp_arg(s->pcb, 0);
            tcp_recv(s->pcb, 0);
            tcp_err(s->pcb, 0);
            if (tcp_close(s->pcb) != ERR_OK) tcp_abort(s->pcb);
        }
        if (s->rx) pbuf_free(s->rx);
    } else if (s->kind == S_UDP) {
        if (s->upcb) udp_remove(s->upcb);
        for (i = 0; i < s->uqn; i++) pbuf_free(s->uq[i].p);
    }
    memset(s, 0, sizeof *s);
    UNLOCK();
}

/* ---- UDP ------------------------------------------------------------ */

static void on_udp(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    Sock *s = arg;
    (void)pcb;
    if (s->uqn >= MAX_UDPQ) { pbuf_free(p); return; }     /* full: drop, as UDP does */
    s->uq[s->uqn].p = p;
    s->uq[s->uqn].ip = ip_of(addr);
    s->uq[s->uqn].port = port;
    s->uqn++;
}

int net_udp_open(int port)
{
    struct udp_pcb *u;
    int h;
    if (!net_wifi_up()) return NET_ENOWIFI;
    LOCK();
    h = new_slot(S_UDP);
    if (h < 0) { UNLOCK(); return h; }
    u = udp_new_ip_type(IPADDR_TYPE_V4);
    if (!u || udp_bind(u, IP_ANY_TYPE, (u16_t)port) != ERR_OK) {
        if (u) udp_remove(u);
        socks[h].kind = S_FREE;
        UNLOCK();
        return NET_EERR;
    }
    ip_set_option(u, SOF_BROADCAST);
    socks[h].upcb = u;
    udp_recv(u, on_udp, &socks[h]);
    UNLOCK();
    return h;
}

int net_udp_send(int h, uint32_t ip, int port, const void *buf, int n)
{
    Sock *s = get(h, S_UDP);
    struct pbuf *p;
    ip_addr_t addr;
    err_t e;
    if (!s || n < 0 || n > 1472) return NET_EERR;
    LOCK();
    p = pbuf_alloc(PBUF_TRANSPORT, (u16_t)n, PBUF_RAM);
    if (!p) { UNLOCK(); return NET_EFULL; }
    memcpy(p->payload, buf, (size_t)n);
    to_ip(&addr, ip);
    e = udp_sendto(s->upcb, p, &addr, (u16_t)port);
    pbuf_free(p);
    UNLOCK();
    return e == ERR_OK ? n : NET_EERR;
}

static int udp_ready(void *a) { return ((Sock *)a)->uqn > 0; }

int net_udp_recv(int h, void *buf, int n, uint32_t *ip, int *port, int timeout_ms)
{
    Sock *s = get(h, S_UDP);
    struct pbuf *p;
    int r, k;
    if (!s) return NET_EERR;
    r = wait_for(udp_ready, s, timeout_ms);
    if (r != 1) return r;
    LOCK();
    p = s->uq[0].p;
    if (ip) *ip = s->uq[0].ip;
    if (port) *port = s->uq[0].port;
    memmove(&s->uq[0], &s->uq[1], sizeof s->uq[0] * (size_t)(MAX_UDPQ - 1));
    s->uqn--;
    k = pbuf_copy_partial(p, buf, (u16_t)(n < p->tot_len ? n : p->tot_len), 0);
    pbuf_free(p);
    UNLOCK();
    return k;
}

/* ---- ping ----------------------------------------------------------- */

typedef struct { volatile int got; uint16_t seq; uint32_t from; } PingCtx;
#define PING_ID 0x4349

static u8_t on_icmp(void *arg, struct raw_pcb *pcb, struct pbuf *p, const ip_addr_t *addr)
{
    PingCtx *c = arg;
    struct icmp_echo_hdr e;
    (void)pcb;
    if (p->tot_len >= PBUF_IP_HLEN + sizeof e &&
        pbuf_copy_partial(p, &e, sizeof e, PBUF_IP_HLEN) == sizeof e &&
        e.type == ICMP_ER && e.id == lwip_htons(PING_ID) && e.seqno == lwip_htons(c->seq) && ip_of(addr) == c->from) {
        c->got = 1;
        pbuf_free(p);
        return 1;                                   /* ours: eaten */
    }
    return 0;
}

static int ping_back(void *a) { return ((PingCtx *)a)->got; }

int net_ping(uint32_t ip, int seq, int timeout_ms)
{
    struct raw_pcb *pcb;
    struct pbuf *p;
    struct icmp_echo_hdr *e;
    ip_addr_t addr;
    PingCtx c;
    uint32_t t0;
    int r;
    if (!net_wifi_up()) return NET_ENOWIFI;
    memset(&c, 0, sizeof c);
    c.seq = (uint16_t)seq;
    c.from = ip;
    LOCK();
    pcb = raw_new(IP_PROTO_ICMP);
    if (!pcb) { UNLOCK(); return NET_EFULL; }
    raw_recv(pcb, on_icmp, &c);
    raw_bind(pcb, IP_ADDR_ANY);
    p = pbuf_alloc(PBUF_IP, sizeof *e + 32, PBUF_RAM);
    if (!p) { raw_remove(pcb); UNLOCK(); return NET_EFULL; }
    e = p->payload;
    ICMPH_TYPE_SET(e, ICMP_ECHO);
    ICMPH_CODE_SET(e, 0);
    e->id = lwip_htons(PING_ID);
    e->seqno = lwip_htons(c.seq);
    memcpy((uint8_t *)p->payload + sizeof *e, "CalcIDE ping from a PicoCalc....", 32);
    e->chksum = 0;
    e->chksum = inet_chksum(e, (u16_t)p->len);
    to_ip(&addr, ip);
    t0 = hal_millis();
    raw_sendto(pcb, p, &addr);
    pbuf_free(p);
    UNLOCK();
    r = wait_for(ping_back, &c, timeout_ms);
    LOCK();
    raw_remove(pcb);
    UNLOCK();
    if (r != 1) return r;
    return (int)(hal_millis() - t0);
}

uint32_t net_random(void) { return get_rand_32(); }

/* ---- faults and panics -------------------------------------------- */

/* The SDK reports a panic on USB serial and then stops; a PicoCalc user
 * never sees it. Show it on the screen instead. */
void __real_panic(const char *fmt, ...);
void __attribute__((noreturn)) __wrap_panic(const char *fmt, ...)
{
    char msg[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt ? fmt : "(no message)", ap);
    va_end(ap);
    con_puts("\n!! PANIC: ");
    con_puts(msg);
    con_puts("\n!! Please photograph this screen, then restart.\n");
    con_flush();
    for (;;) __asm volatile("wfi");
}

static void hard_fault(void)
{
    uint32_t *sp;
    char msg[120];
    __asm volatile("mrs %0, msp" : "=r"(sp));
    /* the handler is a C function, so the hardware frame sits above the
     * few words the compiler pushed; report the stacked PC and LR we see */
    snprintf(msg, sizeof(msg), "\n!! HARD FAULT  pc %08lx  lr %08lx  cfsr %08lx\n", (unsigned long)sp[8],
             (unsigned long)sp[7], (unsigned long)*(volatile uint32_t *)0xE000ED28);
    con_puts(msg);
    con_puts("!! Please photograph this screen, then restart.\n");
    con_flush();
    for (;;) __asm volatile("wfi");
}

static void catch_faults(void)
{
    static int done;
    if (done) return;
    done = 1;
    exception_set_exclusive_handler(HARDFAULT_EXCEPTION, hard_fault);
}

/* A boot loader can leave GPIO interrupts switched on for other pins.
 * Once the radio driver turns on the GPIO interrupt, such a stale
 * interrupt with no handler fires forever and the calculator freezes.
 * Switch them all off and clear latched edges first; returns how many
 * enable bits were set. */
static void clear_gpio_irqs_count(int *count)
{
    int n = 0;
    for (int i = 0; i < (int)(sizeof(io_bank0_hw->proc0_irq_ctrl.inte) / 4); i++) {
        n += __builtin_popcount(io_bank0_hw->proc0_irq_ctrl.inte[i]);
        n += __builtin_popcount(io_bank0_hw->proc1_irq_ctrl.inte[i]);
        n += __builtin_popcount(io_bank0_hw->dormant_wake_irq_ctrl.inte[i]);
        for (int c = 0; c < 3; c++) {          /* forced interrupts never stop */
            n += __builtin_popcount(io_bank0_hw->irq_ctrl[c].intf[i]);
            io_bank0_hw->irq_ctrl[c].intf[i] = 0;
        }
        io_bank0_hw->proc0_irq_ctrl.inte[i] = 0;
        io_bank0_hw->proc1_irq_ctrl.inte[i] = 0;
        io_bank0_hw->dormant_wake_irq_ctrl.inte[i] = 0;
    }
    for (int i = 0; i < (int)(sizeof(io_bank0_hw->intr) / 4); i++) io_bank0_hw->intr[i] = 0xffffffffu;
    if (count) *count = n;
}

static void clear_gpio_irqs(void) { clear_gpio_irqs_count(NULL); }

/* ---- "where is it stuck" sampler (wifi diag only) ------------------ */

#if PICO_RP2350
/* A spare timer alarm routed to the NMI, which nothing can switch off
 * (not even code running with interrupts disabled). Every 3 s it prints
 * the code address that was running, so a freeze shows where it is. */
static int stuck_alarm = -1;
static volatile int stuck_on;

void __attribute__((used)) stuck_report(uint32_t *frame, uint32_t exc_return)
{
    char msg[120];
    uint32_t primask, basepri;
    timer0_hw->intr = 1u << stuck_alarm;
    if (!stuck_on) return;
    timer0_hw->alarm[stuck_alarm] = timer0_hw->timerawl + 3000000;
    __asm volatile("mrs %0, primask" : "=r"(primask));
    __asm volatile("mrs %0, basepri" : "=r"(basepri));
    snprintf(msg, sizeof(msg), "\n?? still busy: pc %08lx lr %08lx exc %lu irqs %s%s\n", (unsigned long)frame[6],
             (unsigned long)frame[5], (unsigned long)(frame[7] & 0x1ff), (primask & 1) ? "OFF" : "on",
             (exc_return & 8) ? "" : " (in a handler)");
    con_puts(msg);
    con_flush();
}

static void __attribute__((naked)) stuck_nmi(void)
{
    __asm volatile(
        "tst lr, #4\n"
        "ite eq\n"
        "mrseq r0, msp\n"
        "mrsne r0, psp\n"
        "mov r1, lr\n"
        "push {r4, lr}\n"
        "bl stuck_report\n"
        "pop {r4, pc}\n");
}

static void stuck_watch(int on)
{
    if (stuck_alarm < 0) {
        stuck_alarm = timer_hardware_alarm_claim_unused(timer0_hw, false);
        if (stuck_alarm < 0) return;
        exception_set_exclusive_handler(NMI_EXCEPTION, stuck_nmi);
        timer0_hw->inte |= 1u << stuck_alarm;
        eppb_hw->nmi_mask[0] |= 1u << (TIMER0_IRQ_0 + stuck_alarm);
    }
    stuck_on = on;
    if (on) timer0_hw->alarm[stuck_alarm] = timer0_hw->timerawl + 3000000;
    else timer0_hw->armed = 1u << stuck_alarm;          /* writing 1 disarms */
}

#else
static void stuck_watch(int on) { (void)on; }   /* the RP2040 has no NMI mask for it */
#endif

/* ---- wifi diag ------------------------------------------------------ */

void net_diag(void (*log)(const char *fmt, ...))
{
    static net_ap ap[32];
    uint8_t mac[6];
    uint32_t t0;
    int r, i, n;
    uint32_t primask;
    catch_faults();
    __asm volatile("mrs %0, primask" : "=r"(primask));
    {
        extern uint32_t hal_boot_primask;
        log("interrupts at power-on: %s; now: %s", (hal_boot_primask & 1) ? "OFF (boot loader left them off)" : "on",
            (primask & 1) ? "OFF (fixing now)" : "on");
    }
    __asm volatile("cpsie i" : : : "memory");
    net_reclock();
    log("clk_sys %u MHz, radio SPI divider %u.%02u (SPI %u MHz)", (unsigned)(clock_get_hz(clk_sys) / 1000000),
        (unsigned)(div256 >> 8), (unsigned)((div256 & 255) * 100 / 256),
        (unsigned)((uint64_t)clock_get_hz(clk_sys) * 128 / div256 / 1000000));
    log("pins: GP23 %d  GP24 %d  GP25 %d  GP29 %d   GP24 pulls: up %d down %d", gpio_get(23), gpio_get(24),
        gpio_get(25), gpio_get(29), gpio_is_pulled_up(24), gpio_is_pulled_down(24));
    if (!started) {
        async_context_t *ctx;
        log("1/4 async context...");
        ctx = cyw43_arch_init_default_async_context();
        log("    %s", ctx ? "ok" : "FAILED");
        if (!ctx) { start_failed = 1; return; }
        cyw43_arch_set_async_context(ctx);
        {
            int stale;
            uint32_t ints = 0;
            for (i = 0; i < (int)count_of(io_bank0_hw->proc0_irq_ctrl.ints); i++) ints |= io_bank0_hw->proc0_irq_ctrl.ints[i];
            clear_gpio_irqs_count(&stale);
            log("GPIO irqs left on: %d (pending %08lx), now cleared; IO_IRQ_BANK0 handler %08lx", stale,
                (unsigned long)ints, (unsigned long)(uintptr_t)irq_get_vtable_handler(IO_IRQ_BANK0));
        }
        log("2a pins and chip state (cyw43_init)...");
        cyw43_init(&cyw43_state);
        log("    ok, GP23 %d GP24 %d", gpio_get(23), gpio_get(24));
        log("2b radio interrupt (turns on the GP24 interrupt)...");
        t0 = hal_millis();
        r = cyw43_driver_init(ctx);
        log("    %s after %u ms, GP24 now %d", r ? "ok" : "FAILED", (unsigned)(hal_millis() - t0), gpio_get(24));
        stuck_watch(1);
        log("(if a step hangs, '?? still busy: pc ...' lines appear: photograph them)");
        log("3a timer test (sleep 20 ms)...");
        t0 = hal_millis();
        sleep_ms(20);
        log("    ok, %u ms", (unsigned)(hal_millis() - t0));
        log("3b random numbers (get_rand_32)...");
        log("    ok, %08lx", (unsigned long)get_rand_32());
        log("3c lwIP setup and timers (lwip_nosys_init)...");
        r = lwip_nosys_init(ctx);
        log("    %s", r ? "ok" : "FAILED");
        log("4/4 power up the radio, load its firmware (station mode)...");
        t0 = hal_millis();
        cyw43_arch_enable_sta_mode();
        started = 1;
        log("    done after %u ms", (unsigned)(hal_millis() - t0));
        stuck_watch(0);
    } else log("radio already started");
    r = cyw43_wifi_get_mac(&cyw43_state, CYW43_ITF_STA, mac);
    log("MAC %02x:%02x:%02x:%02x:%02x:%02x (%d)", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], r);
    log("link status %d (3 = up)", cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA));
    log("scanning for 10 s...");
    t0 = hal_millis();
    n = net_wifi_scan(ap, 32, 10000);
    log("scan returned %d after %u ms, still active: %d", n, (unsigned)(hal_millis() - t0), cyw43_wifi_scan_active(&cyw43_state));
    for (i = 0; i < n; i++) log("  %4d dBm ch %2d %s", ap[i].rssi, ap[i].channel, ap[i].ssid);
    log("done");
}

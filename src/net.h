/* net.h - networking: Wi-Fi, TCP, UDP, DNS and ping.
 *
 * Three implementations:
 *   platform/picocalc/net_cyw43.c   Pico 2 W (CYW43439 radio + lwIP)
 *   platform/posix/net_posix.c      PC build (the PC's own network)
 *   src/net_none.c                  boards without a radio (stubs)
 *
 * Handles are small integers. Every call that waits takes a timeout in
 * ms and returns early (NET_EBREAK) if the break key is pressed.
 * IPv4 addresses are uint32_t in host order: a.b.c.d = a<<24 | ... | d.
 */
#ifndef NET_H
#define NET_H

#include <stdint.h>

enum {
    NET_OK = 0,
    NET_ETIMEOUT = -1,      /* nothing happened in time */
    NET_ECLOSED = -2,       /* the other side closed the connection */
    NET_EERR = -3,          /* connection reset, refused or failed */
    NET_ENOWIFI = -4,       /* not connected to a network */
    NET_ENOHOST = -5,       /* the name did not resolve */
    NET_EBREAK = -6,        /* the break key was pressed */
    NET_EFULL = -7,         /* too many handles open */
    NET_ENOTSUP = -8,       /* this board has no radio */
    NET_EAUTH = -9,         /* wrong Wi-Fi password */
    NET_ENONET = -10,       /* no network with that name in range */
    NET_ERADIO = -11        /* the Wi-Fi chip did not start */
};

#define NET_MAX_SOCKS 8

int  net_supported(void);           /* 1 if this build has networking */
void net_reclock(void);             /* the CPU clock changed: re-time the radio */
uint32_t net_radio_khz(void);       /* the radio's SPI clock (0: no radio) */
const char *net_strerror(int e);

/* Wi-Fi */
typedef struct { char ssid[33]; int rssi; int channel; int secure; } net_ap;
int  net_wifi_scan(net_ap *out, int max, int timeout_ms);   /* count or error */
int  net_wifi_join(const char *ssid, const char *pass, int timeout_ms);
void net_wifi_leave(void);
int  net_wifi_up(void);             /* 1 if connected with an address */
int  net_wifi_info(char *ssid, uint32_t *ip, uint32_t *gw, int *rssi);  /* 1 if up */
void net_set_hostname(const char *name);

/* names and addresses */
int  net_resolve(const char *host, uint32_t *ip, int timeout_ms);
void net_ipstr(uint32_t ip, char *out);         /* "192.168.1.4" (16 bytes) */
int  net_parse_ip(const char *s, uint32_t *ip); /* 1 if s is a.b.c.d */

/* TCP */
int  net_connect(uint32_t ip, int port, int timeout_ms);    /* handle or error */
int  net_listen(int port);                                  /* handle or error */
int  net_accept(int lh, int timeout_ms, uint32_t *peer);    /* handle or error */
int  net_send(int h, const void *buf, int n);               /* n, or error */
/* >0 bytes; NET_ECLOSED at the end; NET_ETIMEOUT if nothing came */
int  net_recv(int h, void *buf, int n, int timeout_ms);
void net_close(int h);

/* UDP */
int  net_udp_open(int port);        /* 0 = any port */
int  net_udp_send(int h, uint32_t ip, int port, const void *buf, int n);
int  net_udp_recv(int h, void *buf, int n, uint32_t *ip, int *port, int timeout_ms);

/* ICMP echo: round trip in ms, or an error */
int  net_ping(uint32_t ip, int seq, int timeout_ms);

/* step-by-step radio start and scan, for `wifi diag`; log() gets each step */
void net_diag(void (*log)(const char *fmt, ...));

uint32_t net_random(void);          /* for PINs and TLS seeding */

/* the waits above call this every ~50 ms; nonzero aborts with NET_EBREAK.
 * The shell points it at the break key (see netcfg.c). */
extern int (*net_break_check)(void);

#endif

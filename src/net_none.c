/* net_none.c - net.h for boards without a radio (Pico 2, Pico, Pico W
 * on RP2040): every call says so. The commands still exist and explain. */
#include "net.h"

int net_supported(void) { return 0; }
void net_reclock(void) {}
uint32_t net_radio_khz(void) { return 0; }
int net_wifi_scan(net_ap *out, int max, int timeout_ms) { (void)out; (void)max; (void)timeout_ms; return NET_ENOTSUP; }
int net_wifi_join(const char *ssid, const char *pass, int timeout_ms) { (void)ssid; (void)pass; (void)timeout_ms; return NET_ENOTSUP; }
void net_wifi_leave(void) {}
int net_wifi_up(void) { return 0; }
int net_wifi_info(char *ssid, uint32_t *ip, uint32_t *gw, int *rssi)
{
    if (ssid) ssid[0] = 0;
    if (ip) *ip = 0;
    if (gw) *gw = 0;
    if (rssi) *rssi = 0;
    return 0;
}
void net_set_hostname(const char *name) { (void)name; }
int net_resolve(const char *host, uint32_t *ip, int timeout_ms) { (void)host; (void)ip; (void)timeout_ms; return NET_ENOTSUP; }
int net_connect(uint32_t ip, int port, int timeout_ms) { (void)ip; (void)port; (void)timeout_ms; return NET_ENOTSUP; }
int net_listen(int port) { (void)port; return NET_ENOTSUP; }
int net_accept(int lh, int timeout_ms, uint32_t *peer) { (void)lh; (void)timeout_ms; (void)peer; return NET_ENOTSUP; }
int net_send(int h, const void *buf, int n) { (void)h; (void)buf; (void)n; return NET_ENOTSUP; }
int net_recv(int h, void *buf, int n, int timeout_ms) { (void)h; (void)buf; (void)n; (void)timeout_ms; return NET_ENOTSUP; }
void net_close(int h) { (void)h; }
int net_udp_open(int port) { (void)port; return NET_ENOTSUP; }
int net_udp_send(int h, uint32_t ip, int port, const void *buf, int n) { (void)h; (void)ip; (void)port; (void)buf; (void)n; return NET_ENOTSUP; }
int net_udp_recv(int h, void *buf, int n, uint32_t *ip, int *port, int timeout_ms)
{ (void)h; (void)buf; (void)n; (void)ip; (void)port; (void)timeout_ms; return NET_ENOTSUP; }
int net_ping(uint32_t ip, int seq, int timeout_ms) { (void)ip; (void)seq; (void)timeout_ms; return NET_ENOTSUP; }
uint32_t net_random(void) { static uint32_t x = 2463534242u; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }
void net_diag(void (*log)(const char *fmt, ...)) { log("this build has no Wi-Fi"); }

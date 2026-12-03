/* net_common.c - the parts of net.h every implementation shares. */
#include "net.h"
#include <stdio.h>

int (*net_break_check)(void);

const char *net_strerror(int e)
{
    switch (e) {
    case NET_OK: return "ok";
    case NET_ETIMEOUT: return "timed out";
    case NET_ECLOSED: return "connection closed";
    case NET_EERR: return "connection failed";
    case NET_ENOWIFI: return "not connected to Wi-Fi (try: wifi join NAME)";
    case NET_ENOHOST: return "host not found";
    case NET_EBREAK: return "stopped";
    case NET_EFULL: return "too many connections open";
    case NET_ENOTSUP: return "this board has no Wi-Fi (needs a Pico 2 W and the rp2350w firmware)";
    case NET_EAUTH: return "wrong Wi-Fi password";
    case NET_ENONET: return "no network with that name is in range";
    case NET_ERADIO: return "the Wi-Fi chip did not start (try a lower cpu_mhz, then restart)";
    default: return "network error";
    }
}

void net_ipstr(uint32_t ip, char *out)
{
    snprintf(out, 16, "%u.%u.%u.%u", (unsigned)(ip >> 24), (unsigned)(ip >> 16) & 255, (unsigned)(ip >> 8) & 255,
             (unsigned)ip & 255);
}

int net_parse_ip(const char *s, uint32_t *ip)
{
    unsigned a, b, c, d;
    char tail;
    if (sscanf(s, "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) != 4 || a > 255 || b > 255 || c > 255 || d > 255) return 0;
    *ip = a << 24 | b << 16 | c << 8 | d;
    return 1;
}

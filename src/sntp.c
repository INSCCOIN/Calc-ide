/* sntp.c - set the clock from a time server (SNTP, RFC 4330). */
#include <stdint.h>
#include "sntp.h"
#include "net.h"
#include "netcfg.h"
#include "wallclock.h"
#include "hal.h"
#include "console.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NTP_TO_UNIX 2208988800u     /* seconds from 1900 to 1970 */

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

int sntp_sync(const char *server, int timeout_ms, char *err, int errlen)
{
    char host[96];
    const char *colon;
    int port = 123, h, r, tries;
    uint32_t ip, t0;
    uint8_t pkt[48];
    if (!server || !*server) server = "pool.ntp.org";
    snprintf(host, sizeof host, "%s", server);
    if ((colon = strrchr(server, ':')) != 0) {
        port = atoi(colon + 1);
        host[colon - server < (int)sizeof host ? colon - server : (int)sizeof host - 1] = 0;
    }
    if ((r = net_lookup(host, &ip)) != NET_OK) { snprintf(err, (size_t)errlen, "%s: %s", host, net_strerror(r)); return r; }
    if ((h = net_udp_open(0)) < 0) { snprintf(err, (size_t)errlen, "%s", net_strerror(h)); return h; }
    r = NET_ETIMEOUT;
    for (tries = 0; tries < 3; tries++) {
        uint32_t fip;
        int fport, n;
        memset(pkt, 0, sizeof pkt);
        pkt[0] = 0x23;                  /* version 4, client */
        t0 = hal_millis();
        if ((n = net_udp_send(h, ip, port, pkt, sizeof pkt)) < 0) { r = n; break; }
        n = net_udp_recv(h, pkt, sizeof pkt, &fip, &fport, timeout_ms / 3 > 500 ? timeout_ms / 3 : 500);
        if (n == NET_EBREAK) { r = n; break; }
        if (n < 48 || fip != ip || (pkt[0] & 7) != 4) continue;
        if (pkt[1] == 0 || pkt[1] > 15) { r = NET_EERR; snprintf(err, (size_t)errlen, "%s has no time to give (stratum %d)", host, pkt[1]); goto out; }
        {
            /* the server's transmit time, plus half the round trip */
            uint32_t secs = be32(pkt + 40), frac = be32(pkt + 44), rtt = hal_millis() - t0;
            uint32_t ms = (uint32_t)(((uint64_t)frac * 1000) >> 32) + rtt / 2;
            if (secs < NTP_TO_UNIX) { r = NET_EERR; snprintf(err, (size_t)errlen, "%s sent a bad time", host); goto out; }
            wc_set(secs - NTP_TO_UNIX + ms / 1000, WC_NTP);
            r = NET_OK;
            goto out;
        }
    }
    if (r != NET_OK) snprintf(err, (size_t)errlen, "%s did not answer", host);
out:
    net_close(h);
    return r;
}

void sntp_after_join(int verbose)
{
    char err[120];
    /* once, and again every 6 hours (the clock drifts a little) */
    if (!g_net.ntp || (wc_source() == WC_NTP && wc_age() < 6 * 3600) || wc_source() == WC_MANUAL ||
        wc_source() == WC_HOST) return;
    if (sntp_sync(g_net.ntp_server, 3000, err, sizeof err) == NET_OK) {
        if (verbose) {
            char t[32];
            wc_format(t, sizeof t, wc_now());
            con_printf("clock set from %s: %s\n", g_net.ntp_server, t);
        }
    }
}

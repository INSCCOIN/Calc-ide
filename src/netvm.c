/* netvm.c - networking for C programs (the net_* builtins in prelude.h).
 *
 * A program's connections - TCP, HTTPS, listening and UDP - share one
 * handle table so that tls_connect() and net_connect() handles work with
 * the same net_send/net_recv. Everything is closed when the program ends.
 */
#include <stdint.h>
#include "netvm.h"
#include "net.h"
#include "netcfg.h"
#include "tls.h"
#include "http.h"
#include "vfs.h"
#include "console.h"
#include "hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { H_FREE, H_TCP, H_TLS, H_LISTEN, H_UDP };
#define NH 8

static struct { int kind, sock; tls_conn *tls; uint8_t rbuf[256]; int rhave, rpos; } hs[NH];
static char last_err[200];

const char *netvm_error(void) { return last_err; }

static int fail(int r)
{
    snprintf(last_err, sizeof last_err, "%s", net_strerror(r));
    return r;
}

static int add(int kind, int sock, tls_conn *tls)
{
    int i;
    for (i = 0; i < NH; i++)
        if (hs[i].kind == H_FREE) {
            hs[i].kind = kind;
            hs[i].sock = sock;
            hs[i].tls = tls;
            hs[i].rhave = hs[i].rpos = 0;
            return i;
        }
    if (tls) tls_close(tls); else net_close(sock);
    return fail(NET_EFULL);
}

static int ok(int h, int kind)
{
    return h >= 0 && h < NH && hs[h].kind != H_FREE && (kind < 0 || hs[h].kind == kind);
}

int netvm_wifi_up(void) { return net_supported() && net_ensure_up(1) == NET_OK; }

int netvm_connect(const char *host, int port, int tls)
{
    uint32_t ip;
    int r, s;
    tls_conn *t = 0;
    if ((r = net_lookup(host, &ip)) != NET_OK) return fail(r);
    if ((s = net_connect(ip, port, g_net.timeout * 1000)) < 0) return fail(s);
    if (tls && !(t = tls_open(s, host, g_net.tls_verify, last_err, sizeof last_err))) return NET_EERR;
    return add(tls ? H_TLS : H_TCP, s, t);
}

int netvm_listen(int port)
{
    int s, r;
    if ((r = net_ensure_up(1)) != NET_OK) return fail(r);
    if ((s = net_listen(port)) < 0) return fail(s);
    return add(H_LISTEN, s, 0);
}

int netvm_accept(int h, int timeout_ms)
{
    int s;
    if (!ok(h, H_LISTEN)) return fail(NET_EERR);
    s = net_accept(hs[h].sock, timeout_ms, 0);
    if (s < 0) return s == NET_ETIMEOUT ? s : fail(s);
    return add(H_TCP, s, 0);
}

int netvm_send(int h, const void *buf, int n)
{
    if (!ok(h, -1) || hs[h].kind == H_LISTEN || hs[h].kind == H_UDP) return fail(NET_EERR);
    return hs[h].kind == H_TLS ? tls_send(hs[h].tls, buf, n) : net_send(hs[h].sock, buf, n);
}

int netvm_recv(int h, void *buf, int n, int timeout_ms)
{
    if (!ok(h, -1) || hs[h].kind == H_LISTEN || hs[h].kind == H_UDP || n <= 0) return fail(NET_EERR);
    if (hs[h].rpos < hs[h].rhave) {             /* left over from net_gets */
        int k = hs[h].rhave - hs[h].rpos < n ? hs[h].rhave - hs[h].rpos : n;
        memcpy(buf, hs[h].rbuf + hs[h].rpos, (size_t)k);
        hs[h].rpos += k;
        return k;
    }
    return hs[h].kind == H_TLS ? tls_recv(hs[h].tls, buf, n, timeout_ms) : net_recv(hs[h].sock, buf, n, timeout_ms);
}

int netvm_gets(int h, char *buf, int max, int timeout_ms)
{
    int n = 0;
    if (!ok(h, -1) || hs[h].kind == H_LISTEN || hs[h].kind == H_UDP) return fail(NET_EERR);
    if (max <= 0) return 0;
    while (n < max - 1) {
        if (hs[h].rpos >= hs[h].rhave) {
            int r = hs[h].kind == H_TLS ? tls_recv(hs[h].tls, hs[h].rbuf, sizeof hs[h].rbuf, timeout_ms)
                                        : net_recv(hs[h].sock, hs[h].rbuf, sizeof hs[h].rbuf, timeout_ms);
            if (r <= 0) { buf[n] = 0; return n ? n : r; }
            hs[h].rhave = r;
            hs[h].rpos = 0;
        }
        {
            char c = (char)hs[h].rbuf[hs[h].rpos++];
            if (c == '\n') break;
            if (c != '\r') buf[n++] = c;
        }
    }
    buf[n] = 0;
    return n;
}

void netvm_close(int h)
{
    if (!ok(h, -1)) return;
    if (hs[h].kind == H_TLS) tls_close(hs[h].tls); else net_close(hs[h].sock);
    hs[h].kind = H_FREE;
}

void netvm_close_all(void)
{
    int i;
    for (i = 0; i < NH; i++) netvm_close(i);
}

int netvm_udp_open(int port)
{
    int s, r;
    if ((r = net_ensure_up(1)) != NET_OK) return fail(r);
    if ((s = net_udp_open(port)) < 0) return fail(s);
    return add(H_UDP, s, 0);
}

int netvm_udp_send(int h, const char *host, int port, const void *buf, int n)
{
    uint32_t ip;
    int r;
    if (!ok(h, H_UDP)) return fail(NET_EERR);
    if ((r = net_lookup(host, &ip)) != NET_OK) return fail(r);
    return net_udp_send(hs[h].sock, ip, port, buf, n);
}

int netvm_udp_recv(int h, void *buf, int n, int timeout_ms, char *from)
{
    uint32_t ip;
    int port, r;
    if (!ok(h, H_UDP)) return fail(NET_EERR);
    r = net_udp_recv(hs[h].sock, buf, n, &ip, &port, timeout_ms);
    if (r >= 0 && from) { net_ipstr(ip, from); sprintf(from + strlen(from), ":%d", port); }
    return r;
}

/* wifi_scan(buf, max): one line per network, "RSSI CHANNEL SECURE SSID" */
int netvm_wifi_scan(char *buf, int max)
{
    static net_ap ap[24];
    int n, i, len = 0;
    if (max > 0) buf[0] = 0;
    n = net_wifi_scan(ap, 24, 8000);
    if (n < 0) return fail(n);
    for (i = 0; i < n; i++) {
        char line[64];
        int l = snprintf(line, sizeof line, "%d %d %d %s\n", ap[i].rssi, ap[i].channel, ap[i].secure, ap[i].ssid);
        if (len + l + 1 > max) break;
        memcpy(buf + len, line, (size_t)l + 1);
        len += l;
    }
    return i;
}

/* wifi_info(ssid, v): v[0] signal dBm, v[1] address, v[2] gateway; 1 if joined */
int netvm_wifi_info(char *ssid, int32_t *v)
{
    uint32_t ip = 0, gw = 0;
    int rssi = 0, up = net_supported() && net_wifi_info(ssid, &ip, &gw, &rssi);
    if (!up) ssid[0] = 0;
    v[0] = rssi; v[1] = (int32_t)ip; v[2] = (int32_t)gw;
    return up;
}

/* dns_lookup(host, ip): the time it took in ms, or an error (< 0) */
int netvm_dns(const char *host, char *out)
{
    uint32_t ip, t0 = hal_millis();
    int r;
    out[0] = 0;
    if (!net_supported()) return fail(NET_ENOTSUP);
    if (!net_wifi_up()) return fail(NET_ENOWIFI);
    if ((r = net_resolve(host, &ip, g_net.timeout * 1000)) != NET_OK) return fail(r);
    net_ipstr(ip, out);
    return (int)(hal_millis() - t0);
}

int netvm_ping(const char *host)
{
    uint32_t ip;
    int r;
    if ((r = net_lookup(host, &ip)) != NET_OK) return fail(r);
    r = net_ping(ip, 1, 2000);
    return r < 0 ? fail(r) : r;
}

int netvm_ip(char *out)
{
    uint32_t ip;
    if (!net_wifi_info(0, &ip, 0, 0)) { out[0] = 0; return 0; }
    net_ipstr(ip, out);
    return 1;
}

/* http_get: to a file */
static int file_sink(void *ctx, const void *d, int n) { return vfs_write((vfile *)ctx, d, n) == n ? 0 : -1; }

int netvm_http_get(const char *url, const char *path)
{
    char full[VFS_PATH], tmp[VFS_PATH + 8];
    vfile *f;
    int r;
    if (!vfs_resolve(path, full)) return fail(NET_EERR);
    snprintf(tmp, sizeof tmp, "%s.part", full);
    if (!(f = vfs_open(tmp, "w"))) { snprintf(last_err, sizeof last_err, "cannot create %s", full); return NET_EERR; }
    r = http_get(url, file_sink, f, 0, 0, g_net.download_limit, last_err, sizeof last_err);
    vfs_close(f);
    if (r >= 200 && r < 300) { vfs_remove(full); vfs_rename(tmp, full); }
    else vfs_remove(tmp);
    return r;
}

/* http_get_str: into a buffer, NUL terminated, cut to fit */
typedef struct { char *buf; int max, n; } StrSink;

static int str_sink(void *ctx, const void *d, int n)
{
    StrSink *s = ctx;
    int room = s->max - 1 - s->n;
    if (room > 0) {
        if (n > room) n = room;
        memcpy(s->buf + s->n, d, (size_t)n);
        s->n += n;
    }
    return 0;
}

int netvm_http_get_str(const char *url, char *buf, int max)
{
    StrSink s;
    int r;
    if (max <= 0) return fail(NET_EERR);
    s.buf = buf; s.max = max; s.n = 0;
    buf[0] = 0;
    r = http_get(url, str_sink, &s, 0, 0, g_net.download_limit, last_err, sizeof last_err);
    buf[s.n] = 0;
    if (r < 200 || r >= 300) return r < 0 ? r : -r;    /* -404 etc. */
    return s.n;
}

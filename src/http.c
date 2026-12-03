/* http.c - HTTP/1.1 GET over net.h, with HTTPS through tls.c. */
#include "http.h"
#include "net.h"
#include "netcfg.h"
#include "tls.h"
#include "hal.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HDR_MAX 4096
#define BODY_BUF 2048

typedef struct {
    int sock;
    tls_conn *tls;
    char *buf;          /* bytes read but not used yet */
    int have, pos;
} Conn;

static int c_send(Conn *c, const void *p, int n) { return c->tls ? tls_send(c->tls, p, n) : net_send(c->sock, p, n); }

static int c_recv(Conn *c, void *p, int n, int timeout)
{
    if (c->pos < c->have) {
        int k = c->have - c->pos < n ? c->have - c->pos : n;
        memcpy(p, c->buf + c->pos, (size_t)k);
        c->pos += k;
        return k;
    }
    return c->tls ? tls_recv(c->tls, p, n, timeout) : net_recv(c->sock, p, n, timeout);
}

static void c_close(Conn *c)
{
    if (c->tls) tls_close(c->tls); else if (c->sock >= 0) net_close(c->sock);
    c->tls = 0;
    c->sock = -1;
}

int http_expand_url(const char *in, char *out, int cap)
{
    int n;
    if (!strncmp(in, "gh:", 3)) {
        /* gh:user/repo/path/to/file, optionally gh:user/repo@branch/path */
        char user[64], repo[100], branch[64];
        const char *p = in + 3, *s1 = strchr(p, '/'), *s2, *at;
        if (!s1 || s1 - p >= (int)sizeof user) return 0;
        memcpy(user, p, (size_t)(s1 - p));
        user[s1 - p] = 0;
        s2 = strchr(s1 + 1, '/');
        if (!s2 || s2 - s1 - 1 >= (int)sizeof repo) return 0;
        memcpy(repo, s1 + 1, (size_t)(s2 - s1 - 1));
        repo[s2 - s1 - 1] = 0;
        snprintf(branch, sizeof branch, "%s", g_net.github_branch[0] ? g_net.github_branch : "HEAD");
        if ((at = strchr(repo, '@'))) {
            snprintf(branch, sizeof branch, "%s", at + 1);
            repo[at - repo] = 0;
        }
        n = snprintf(out, (size_t)cap, "https://raw.githubusercontent.com/%s/%s/%s/%s", user, repo, branch, s2 + 1);
    } else if (strstr(in, "://")) n = snprintf(out, (size_t)cap, "%s", in);
    else n = snprintf(out, (size_t)cap, "http://%s", in);
    return n > 0 && n < cap;
}

/* split http(s)://host[:port]/path */
static int parse_url(const char *url, int *https, char *host, int hcap, int *port, char *path, int pcap)
{
    const char *p, *slash, *colon;
    int hl;
    if (!strncmp(url, "https://", 8)) { *https = 1; *port = 443; p = url + 8; }
    else if (!strncmp(url, "http://", 7)) { *https = 0; *port = 80; p = url + 7; }
    else return 0;
    slash = strchr(p, '/');
    if (!slash) slash = p + strlen(p);
    colon = memchr(p, ':', (size_t)(slash - p));
    hl = (int)((colon ? colon : slash) - p);
    if (hl <= 0 || hl >= hcap) return 0;
    memcpy(host, p, (size_t)hl);
    host[hl] = 0;
    if (colon) *port = atoi(colon + 1);
    snprintf(path, (size_t)pcap, "%s", *slash ? slash : "/");
    return *port > 0 && *port < 65536;
}

static const char *header(const char *hdrs, const char *name)
{
    size_t n = strlen(name);
    const char *p = hdrs;
    while ((p = strchr(p, '\n'))) {
        p++;
        if (!strncasecmp(p, name, n) && p[n] == ':') {
            p += n + 1;
            while (*p == ' ') p++;
            return p;
        }
    }
    return 0;
}

typedef struct {
    http_sink sink;
    void *ctx;
    http_progress prog;
    void *pctx;
    int limit;
    uint32_t got, start, last_prog;
    int32_t total;
} Body;

/* pass n bytes on, keeping to the speed limit */
static int deliver(Body *b, const char *p, int n)
{
    uint32_t now;
    if (n <= 0) return 0;
    if (b->sink(b->ctx, p, n) < 0) return NET_EBREAK;
    b->got += (uint32_t)n;
    if (b->limit > 0) {
        /* ahead of limit KB/s? wait until the average is back under it */
        uint32_t due = (uint32_t)((uint64_t)b->got * 1000 / ((uint32_t)b->limit * 1024));
        while ((now = hal_millis() - b->start) < due) {
            if (net_break_check && net_break_check()) return NET_EBREAK;
            hal_sleep_ms(due - now > 20 ? 20 : (int)(due - now));
        }
    }
    now = hal_millis();
    if (b->prog && now - b->last_prog >= 200) {
        b->last_prog = now;
        b->prog(b->pctx, b->got, b->total, now - b->start);
    }
    return 0;
}

static int read_line(Conn *c, char *out, int cap, int timeout)
{
    int n = 0, r;
    char ch;
    for (;;) {
        r = c_recv(c, &ch, 1, timeout);
        if (r < 0) return r;
        if (ch == '\n') break;
        if (ch != '\r' && n < cap - 1) out[n++] = ch;
    }
    out[n] = 0;
    return n;
}

static int read_body(Conn *c, const char *hdrs, Body *b, int timeout)
{
    char *buf = malloc(BODY_BUF);
    const char *te = header(hdrs, "Transfer-Encoding"), *cl = header(hdrs, "Content-Length");
    int r = 0, k;
    if (!buf) return NET_EERR;
    b->total = cl ? (int32_t)strtol(cl, 0, 10) : -1;
    if (te && !strncasecmp(te, "chunked", 7)) {
        char line[40];
        b->total = -1;
        for (;;) {
            long left;
            if ((r = read_line(c, line, sizeof line, timeout)) < 0) goto done;
            left = strtol(line, 0, 16);
            if (left <= 0) { r = 0; goto done; }    /* the last chunk */
            while (left > 0) {
                k = c_recv(c, buf, left > BODY_BUF ? BODY_BUF : (int)left, timeout);
                if (k < 0) { r = k == NET_ECLOSED ? NET_EERR : k; goto done; }
                if ((r = deliver(b, buf, k)) < 0) goto done;
                left -= k;
            }
            if ((r = read_line(c, line, sizeof line, timeout)) < 0) goto done;   /* CRLF after the data */
        }
    }
    for (;;) {
        int want = BODY_BUF;
        if (b->total >= 0) {
            if ((int32_t)b->got >= b->total) { r = 0; break; }
            if (b->total - (int32_t)b->got < want) want = (int)(b->total - (int32_t)b->got);
        }
        k = c_recv(c, buf, want, timeout);
        if (k == NET_ECLOSED) { r = b->total >= 0 && (int32_t)b->got < b->total ? NET_EERR : 0; break; }
        if (k < 0) { r = k; break; }
        if ((r = deliver(b, buf, k)) < 0) break;
    }
done:
    free(buf);
    return r;
}

int http_get(const char *url_in, http_sink sink, void *ctx, http_progress prog, void *pctx, int limit_kbs,
             char *err, int errlen)
{
    char url[512], host[128], path[400], *hdrs = 0;
    int hops, https, port, r = NET_EERR, timeout = g_net.timeout * 1000;
    uint32_t ip;
    Conn c;
    if (!http_expand_url(url_in, url, sizeof url)) { snprintf(err, (size_t)errlen, "bad URL"); return NET_EERR; }
    for (hops = 0; hops < 6; hops++) {
        int status, n = 0;
        char *loc;
        Body b;
        if (!parse_url(url, &https, host, sizeof host, &port, path, sizeof path)) {
            snprintf(err, (size_t)errlen, "bad URL: %s", url);
            r = NET_EERR;
            break;
        }
        if ((r = net_lookup(host, &ip)) != NET_OK) { snprintf(err, (size_t)errlen, "%s: %s", host, net_strerror(r)); break; }
        memset(&c, 0, sizeof c);
        c.sock = net_connect(ip, port, timeout);
        if (c.sock < 0) { r = c.sock; snprintf(err, (size_t)errlen, "%s: %s", host, net_strerror(r)); break; }
        if (https && !(c.tls = tls_open(c.sock, host, g_net.tls_verify, err, errlen))) { r = NET_EERR; break; }
        {
            char req[700];
            int len = snprintf(req, sizeof req,
                               "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: CalcIDE-wget/0.4\r\nAccept: */*\r\n"
                               "Accept-Encoding: identity\r\nConnection: close\r\n\r\n", path, host);
            if (c_send(&c, req, len) != len) { r = NET_EERR; snprintf(err, (size_t)errlen, "send failed"); c_close(&c); break; }
        }
        /* headers: read until the blank line; the rest stays in c.buf */
        if (!hdrs && !(hdrs = malloc(HDR_MAX + 1))) { r = NET_EERR; snprintf(err, (size_t)errlen, "out of memory"); c_close(&c); break; }
        for (;;) {
            char *end;
            int k;
            if (n >= HDR_MAX) { r = NET_EERR; snprintf(err, (size_t)errlen, "reply headers too long"); break; }
            k = c_recv(&c, hdrs + n, HDR_MAX - n, timeout);
            if (k < 0) { r = k; snprintf(err, (size_t)errlen, "%s", k == NET_ECLOSED ? "the server closed the connection" : net_strerror(k)); break; }
            n += k;
            hdrs[n] = 0;
            if ((end = strstr(hdrs, "\r\n\r\n"))) {
                c.buf = end + 4;
                c.have = n - (int)(end + 4 - hdrs);
                c.pos = 0;
                *end = 0;
                r = 0;
                break;
            }
        }
        if (r < 0) { c_close(&c); break; }
        if (sscanf(hdrs, "HTTP/%*d.%*d %d", &status) != 1) { r = NET_EERR; snprintf(err, (size_t)errlen, "not an HTTP reply"); c_close(&c); break; }
        if (status >= 300 && status < 400 && (loc = (char *)header(hdrs, "Location"))) {
            char next[512], *e = strpbrk(loc, "\r\n");
            if (e) *e = 0;
            if (loc[0] == '/') snprintf(next, sizeof next, "%s://%s:%d%s", https ? "https" : "http", host, port, loc);
            else snprintf(next, sizeof next, "%s", loc);
            snprintf(url, sizeof url, "%s", next);
            c_close(&c);
            continue;
        }
        if (status < 200 || status >= 300) {
            r = status;
            snprintf(err, (size_t)errlen, "server answered %d", status);
            c_close(&c);
            break;
        }
        memset(&b, 0, sizeof b);
        b.sink = sink; b.ctx = ctx; b.prog = prog; b.pctx = pctx; b.limit = limit_kbs;
        b.start = b.last_prog = hal_millis();
        r = read_body(&c, hdrs, &b, timeout);
        c_close(&c);
        if (prog) prog(pctx, b.got, b.total < 0 ? (int32_t)b.got : b.total, hal_millis() - b.start);
        if (r < 0) { snprintf(err, (size_t)errlen, "%s", r == NET_EERR ? "the download was cut short" : net_strerror(r)); break; }
        r = status;
        break;
    }
    if (hops == 6) { r = NET_EERR; snprintf(err, (size_t)errlen, "too many redirects"); }
    free(hdrs);
    return r;
}

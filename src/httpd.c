/* httpd.c - the web file manager: `httpd [PORT]`.
 *
 * Serves a page (wireless/httpd.html, built into the firmware; a copy at
 * /bin/wireless/httpd.html replaces it) that lists, uploads, downloads,
 * edits, renames and deletes files on the SD card from any browser on the
 * same network. Every /api/ call needs the PIN shown on the PicoCalc,
 * in an X-PIN header or a k= parameter. It runs until a key is pressed.
 *
 *   GET  /api/ls?p=DIR          {"items":[{"n":NAME,"d":0|1,"s":SIZE}],"free":KB,"total":KB}
 *   GET  /api/get?p=FILE[&dl=1] the file (dl=1: as a download)
 *   PUT  /api/put?p=FILE        the request body becomes the file
 *   POST /api/mkdir?p=DIR, /api/rm?p=PATH (folders with their contents),
 *        /api/mv?p=FROM&to=TO
 */
#include <stdint.h>
#include "netcmds.h"
#include "net.h"
#include "netcfg.h"
#include "console.h"
#include "vfs.h"
#include "hal.h"
#include "shell.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define REQ_MAX 2048
#define IO_BUF 2048
#define PAGE_SD NET_DIR "/httpd.html"
#define PAGE_FLASH "/calcide/wireless/httpd.html"

static int sock;
static char pin[8];
static int bad_pins;
static uint8_t *iobuf;
static char *req;          /* the request: headers, then any body bytes read with them */
static int req_len, body_at, body_used;

static int out(const void *p, int n) { return net_send(sock, p, n) == n; }
static int outs(const char *s) { return out(s, (int)strlen(s)); }

static void reply(int code, const char *type, const char *body, int len, const char *extra)
{
    char h[400];
    const char *why = code == 200 ? "OK" : code == 400 ? "Bad Request" : code == 401 ? "Unauthorized" :
                      code == 404 ? "Not Found" : code == 405 ? "Method Not Allowed" : code == 413 ? "Too Large" : "Error";
    if (len < 0) len = body ? (int)strlen(body) : 0;
    snprintf(h, sizeof h, "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %d\r\nCache-Control: no-store\r\n"
             "Connection: close\r\n%s\r\n", code, why, type, len, extra ? extra : "");
    outs(h);
    if (len) out(body, len);
}

static void fail(int code, const char *text) { reply(code, "text/plain", text, -1, 0); }

static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }

/* the value of ?name= in the target, %-decoded; 0 if missing */
static int param(const char *target, const char *name, char *outp, int cap)
{
    const char *p = strchr(target, '?');
    size_t nl = strlen(name);
    while (p) {
        p++;
        if (!strncmp(p, name, nl) && p[nl] == '=') {
            int n = 0;
            p += nl + 1;
            while (*p && *p != '&' && *p != ' ' && n < cap - 1) {
                if (*p == '%' && hexv(p[1]) >= 0 && hexv(p[2]) >= 0) { outp[n++] = (char)(hexv(p[1]) * 16 + hexv(p[2])); p += 3; }
                else { outp[n++] = *p == '+' ? ' ' : *p; p++; }
            }
            outp[n] = 0;
            return 1;
        }
        p = strchr(p, '&');
    }
    return 0;
}

static const char *header(const char *name)
{
    size_t n = strlen(name);
    const char *p = req;
    while ((p = strchr(p, '\n')) && p < req + body_at) {
        p++;
        if (!strncasecmp(p, name, n) && p[n] == ':') { p += n + 1; while (*p == ' ') p++; return p; }
    }
    return 0;
}

/* a path parameter, resolved against / (never the shell's cwd) */
static int path_param(const char *target, const char *name, char *full)
{
    char raw[VFS_PATH];
    if (!param(target, name, raw, sizeof raw) || !raw[0]) return 0;
    if (raw[0] != '/' && raw[1] != ':') {
        if (strlen(raw) + 2 > sizeof raw) return 0;
        memmove(raw + 1, raw, strlen(raw) + 1);
        raw[0] = '/';
    }
    if (strstr(raw, "/../") || (strlen(raw) >= 3 && !strcmp(raw + strlen(raw) - 3, "/.."))) return 0;
    return vfs_resolve(raw, full);
}

static void json_str(char *dst, int cap, const char *s)
{
    int n = 0;
    dst[n++] = '"';
    for (; *s && n < cap - 8; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { dst[n++] = '\\'; dst[n++] = (char)c; }
        else if (c < 32) n += snprintf(dst + n, (size_t)(cap - n), "\\u%04x", c);
        else dst[n++] = (char)c;
    }
    dst[n++] = '"';
    dst[n] = 0;
}

static void api_ls(const char *target)
{
    char dir[VFS_PATH], item[200], name[140];
    void *d;
    vdirent e;
    int first = 1, n = 0;
    uint32_t tot = 0, fre = 0;
    char *buf;
    if (!path_param(target, "p", dir)) strcpy(dir, "/");
    if (!(d = vfs_opendir(dir))) { fail(404, "no such folder"); return; }
    /* chunked would be nicer; a listing fits in a few KB, so build it */
    if (!(buf = malloc(16384))) { vfs_closedir(d); fail(500, "out of memory"); return; }
    n = snprintf(buf, 16384, "{\"items\":[");
    while (vfs_readdir(d, &e) == 1) {
        json_str(name, sizeof name, e.name);
        snprintf(item, sizeof item, "%s{\"n\":%s,\"d\":%d,\"s\":%lu}", first ? "" : ",", name, e.isdir ? 1 : 0, (unsigned long)e.size);
        if (n + (int)strlen(item) + 64 >= 16384) break;
        n += snprintf(buf + n, (size_t)(16384 - n), "%s", item);
        first = 0;
    }
    vfs_closedir(d);
    if (dir[0] == '/' && vfs_space(&tot, &fre)) n += snprintf(buf + n, (size_t)(16384 - n), "],\"free\":%lu,\"total\":%lu}", (unsigned long)fre, (unsigned long)tot);
    else n += snprintf(buf + n, (size_t)(16384 - n), "]}");
    reply(200, "application/json", buf, n, 0);
    free(buf);
}

static const char *mime(const char *path)
{
    const char *e = strrchr(path, '.');
    if (!e) return "application/octet-stream";
    if (!strcasecmp(e, ".html") || !strcasecmp(e, ".htm")) return "text/html; charset=utf-8";
    if (!strcasecmp(e, ".wav")) return "audio/wav";
    if (!strcasecmp(e, ".bmp")) return "image/bmp";
    if (!strcasecmp(e, ".png")) return "image/png";
    if (!strcasecmp(e, ".jpg")) return "image/jpeg";
    if (!strcasecmp(e, ".c") || !strcasecmp(e, ".h") || !strcasecmp(e, ".txt") || !strcasecmp(e, ".song") ||
        !strcasecmp(e, ".md") || !strcasecmp(e, ".cfg") || !strcasecmp(e, ".conf") || !strcasecmp(e, ".pem"))
        return "text/plain; charset=utf-8";
    return "application/octet-stream";
}

/* a file from the SD card, with its own Content-Length */
static void send_file(const char *path, const char *type, const char *extra)
{
    char h[400];
    vfile *f = vfs_open(path, "r");
    int n;
    if (!f) { fail(404, "no such file"); return; }
    snprintf(h, sizeof h, "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %ld\r\nCache-Control: no-store\r\n"
             "Connection: close\r\n%s\r\n", type, (long)vfs_size(f), extra ? extra : "");
    outs(h);
    while ((n = vfs_read(f, iobuf, IO_BUF)) > 0)
        if (!out(iobuf, n)) break;
    vfs_close(f);
}

static void api_put(const char *target)
{
    char path[VFS_PATH], tmp[VFS_PATH + 8];
    const char *cl = header("Content-Length");
    long left;
    vfile *f;
    int ok = 1;
    if (!path_param(target, "p", path)) { fail(400, "bad path"); return; }
    if (!cl) { fail(411, "Content-Length needed"); return; }
    left = strtol(cl, 0, 10);
    snprintf(tmp, sizeof tmp, "%s.part", path);
    if (!(f = vfs_open(tmp, "w"))) { fail(500, vfs_error()); return; }
    /* body bytes that came with the headers first */
    if (req_len > body_at) {
        int k = req_len - body_at;
        if (k > left) k = (int)left;
        if (vfs_write(f, req + body_at, k) != k) ok = 0;
        left -= k;
    }
    while (left > 0 && ok) {
        int r = net_recv(sock, iobuf, left > IO_BUF ? IO_BUF : (int)left, g_net.timeout * 1000);
        if (r <= 0) { ok = -1; break; }
        if (vfs_write(f, iobuf, r) != r) ok = 0;
        left -= r;
    }
    vfs_close(f);
    if (ok <= 0) {
        vfs_remove(tmp);
        if (ok == 0) fail(500, "cannot write (SD card full?)");
        return;
    }
    vfs_remove(path);
    if (!vfs_rename(tmp, path)) { fail(500, vfs_error()); return; }
    con_printf("  uploaded %s\n", path);
    reply(200, "text/plain", "ok", -1, 0);
}

static int rm_tree(const char *path)
{
    int isdir = 0;
    if (!vfs_stat(path, &isdir, 0)) return 0;
    if (isdir) {
        void *d = vfs_opendir(path);
        vdirent e;
        char child[VFS_PATH];
        if (!d) return 0;
        while (vfs_readdir(d, &e) == 1) {
            snprintf(child, sizeof child, "%s/%s", strcmp(path, "/") ? path : "", e.name);
            vfs_closedir(d);
            if (!rm_tree(child)) return 0;
            if (!(d = vfs_opendir(path))) return 0;     /* the folder changed: start again */
        }
        vfs_closedir(d);
    }
    return vfs_remove(path);
}

static void api_post(const char *what, const char *target)
{
    char path[VFS_PATH], to[VFS_PATH];
    int ok;
    if (!path_param(target, "p", path)) { fail(400, "bad path"); return; }
    if (!strcmp(path, "/") || (strlen(path) == 3 && path[1] == ':')) { fail(400, "not the root"); return; }
    if (!strcmp(what, "mkdir")) ok = vfs_mkdir(path);
    else if (!strcmp(what, "rm")) ok = rm_tree(path);
    else if (!strcmp(what, "mv")) ok = path_param(target, "to", to) && vfs_rename(path, to);
    else { fail(404, "unknown action"); return; }
    if (!ok) { fail(500, vfs_error()); return; }
    con_printf("  %s %s\n", what, path);
    reply(200, "text/plain", "ok", -1, 0);
}

static void page(void)
{
    int i;
    if (vfs_stat(PAGE_SD, 0, 0)) { send_file(PAGE_SD, "text/html; charset=utf-8", 0); return; }
    for (i = 0; i < embedded_count; i++)
        if (!strcmp(embedded_files[i].path, PAGE_FLASH)) {
            reply(200, "text/html; charset=utf-8", (const char *)embedded_files[i].data, (int)embedded_files[i].len, 0);
            return;
        }
    fail(404, "the page is missing from this firmware");
}

static void handle(void)
{
    char method[8], target[600], k[16];
    const char *p;
    int r;
    req_len = body_at = body_used = 0;
    /* read the headers */
    for (;;) {
        char *end;
        if (req_len >= REQ_MAX) { fail(413, "request too large"); return; }
        r = net_recv(sock, req + req_len, REQ_MAX - req_len, 5000);
        if (r <= 0) return;
        req_len += r;
        req[req_len] = 0;
        if ((end = strstr(req, "\r\n\r\n"))) { body_at = (int)(end + 4 - req); break; }
    }
    if (sscanf(req, "%7s %599s", method, target) != 2) { fail(400, "bad request"); return; }
    if (!strcmp(target, "/") || !strncmp(target, "/?", 2) || !strcmp(target, "/index.html")) { page(); return; }
    if (!strcmp(target, "/favicon.ico")) { fail(404, ""); return; }
    if (strncmp(target, "/api/", 5)) { fail(404, "not found"); return; }
    /* the PIN */
    p = header("X-PIN");
    if (p) { snprintf(k, sizeof k, "%.*s", (int)strcspn(p, "\r\n "), p); }
    else if (!param(target, "k", k, sizeof k)) k[0] = 0;
    if (strcmp(k, pin)) {
        if (++bad_pins > 3) hal_sleep_ms(2000);    /* slows down guessing */
        fail(401, "wrong PIN");
        return;
    }
    bad_pins = 0;
    if (!strncmp(target, "/api/ls", 7) && !strcmp(method, "GET")) api_ls(target);
    else if (!strncmp(target, "/api/get", 8) && !strcmp(method, "GET")) {
        char path[VFS_PATH], dl[4], extra[220];
        if (!path_param(target, "p", path)) { fail(400, "bad path"); return; }
        extra[0] = 0;
        if (param(target, "dl", dl, sizeof dl))
            snprintf(extra, sizeof extra, "Content-Disposition: attachment; filename=\"%s\"\r\n", vfs_basename(path));
        send_file(path, mime(path), extra);
    } else if (!strncmp(target, "/api/put", 8) && !strcmp(method, "PUT")) api_put(target);
    else if (!strcmp(method, "POST")) {
        char what[8];
        snprintf(what, sizeof what, "%.*s", (int)strcspn(target + 5, "?"), target + 5);
        api_post(what, target);
    } else fail(405, "not allowed");
}

int c_httpd(int argc, char **argv)
{
    int port = argc > 1 ? atoi(argv[1]) : g_net.httpd_port, lh, r;
    uint32_t ip, peer;
    char ipstr[16], who[16];
    if (!net_supported()) { con_printf("httpd: %s\n", net_strerror(NET_ENOTSUP)); return 1; }
    if (port <= 0 || port > 65535) { con_puts("usage: httpd [PORT]\n"); return 1; }
    if ((r = net_ensure_up(1)) != NET_OK) { con_printf("httpd: %s\n", net_strerror(r)); return 1; }
    if ((lh = net_listen(port)) < 0) { con_printf("httpd: cannot listen on port %d: %s\n", port, net_strerror(lh)); return 1; }
    iobuf = malloc(IO_BUF);
    req = malloc(REQ_MAX + 1);
    if (!iobuf || !req) { free(iobuf); free(req); net_close(lh); con_puts("httpd: out of memory\n"); return 1; }
    snprintf(pin, sizeof pin, "%06u", (unsigned)(net_random() % 1000000u));
    bad_pins = 0;
    net_wifi_info(0, &ip, 0, 0);
    net_ipstr(ip, ipstr);
    con_printf("Web file manager is on. In a browser open\n  http://%s", ipstr);
    if (port != 80) con_printf(":%d", port);
    con_printf("/\nPIN: %s\nPress any key here to stop.\n", pin);
    con_flush();
    for (;;) {
        sock = net_accept(lh, 200, &peer);
        if (sock == NET_ETIMEOUT) { if (hal_kbd_key() >= 0) break; continue; }
        if (sock < 0) { if (sock == NET_EBREAK) break; con_printf("httpd: %s\n", net_strerror(sock)); break; }
        net_ipstr(peer, who);
        (void)who;
        handle();
        net_close(sock);
        con_flush();
    }
    net_close(lh);
    free(iobuf);
    free(req);
    iobuf = 0;
    req = 0;
    con_puts("Web file manager is off.\n");
    return 0;
}

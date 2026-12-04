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
 *
 * The web IDE (the same page) adds:
 *   POST /api/compile?p=FILE.c  {"ok":1|0,"file":F,"line":N,"out":TEXT}
 *   POST /api/run?p=PROG        starts it on the PicoCalc once this answer is sent;
 *                               the answer is the run's number
 *   GET  /api/out?since=N       {"run":R,"running":1|0,"rc":RC,"next":M,"more":0|1,
 *                               "text":TEXT}: output of run R from byte N on (4 KB
 *                               at most; more=1 if there is more)
 *   POST /api/key?t=TEXT        types TEXT into the program
 *   POST /api/stop              stops it (like the break key)
 * While a program runs, the server answers between its keyboard checks;
 * then only /api/out, /api/key and /api/stop work.
 */
#include <stdint.h>
#include "netcmds.h"
#include "net.h"
#include "netcfg.h"
#include "console.h"
#include "vfs.h"
#include "hal.h"
#include "shell.h"
#include "cron.h"
#include "wallclock.h"
#include "config.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define REQ_MAX 2048
#define IO_BUF 2048
#define PAGE_SD NET_DIR "/httpd.html"
#define PAGE_FLASH "/calcide/wireless/httpd.html"

static int sock, listen_h;
static char pin[8];
static int bad_pins;
static uint8_t *iobuf;
static char *req;          /* the request: headers, then any body bytes read with them */
static int req_len, body_at, body_used;

/* the web IDE: output of the last compile or run, kept in a ring */
#define OUT_RING 16384
static char *ring;
static uint32_t ring_total;         /* bytes ever written */
static int running, run_rc, in_hook, run_count;
static char run_path[VFS_PATH];
static uint32_t hook_last;

static void tee(const char *s, int n)
{
    int i;
    if (!ring) return;
    for (i = 0; i < n; i++) ring[ring_total++ % OUT_RING] = s[i];
}

static void ring_reset(void) { ring_total = 0; }

static void handle(void);

/* runs while a program waits for a key or checks the break key */
static void idle_hook(void)
{
    uint32_t peer;
    int s, saved = sock;
    if (in_hook || hal_millis() - hook_last < 40) return;
    in_hook = 1;
    hook_last = hal_millis();
    s = net_accept(listen_h, 0, &peer);
    if (s >= 0) {
        sock = s;
        handle();
        net_close(s);
        sock = saved;
    }
    in_hook = 0;
}

static int out(const void *p, int n) { return net_send(sock, p, n) == n; }
static int outs(const char *s) { return out(s, (int)strlen(s)); }

static void reply(int code, const char *type, const char *body, int len, const char *extra)
{
    char h[400];
    const char *why = code == 200 ? "OK" : code == 400 ? "Bad Request" : code == 401 ? "Unauthorized" :
                      code == 404 ? "Not Found" : code == 405 ? "Method Not Allowed" : code == 413 ? "Too Large" : code == 409 ? "Conflict" : code == 503 ? "Busy" : "Error";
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

/* text as a JSON string into a malloc'd buffer */
static char *json_text(const char *t, int n, int *len)
{
    char *b = malloc((size_t)n * 6 + 3);
    int i, k = 0;
    if (!b) return 0;
    b[k++] = '"';
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)t[i];
        if (c == '"' || c == '\\') { b[k++] = '\\'; b[k++] = (char)c; }
        else if (c == '\n') { b[k++] = '\\'; b[k++] = 'n'; }
        else if (c < 32 || c >= 127) k += sprintf(b + k, "\\u%04x", c);
        else b[k++] = (char)c;
    }
    b[k++] = '"';
    b[k] = 0;
    *len = k;
    return b;
}

/* the ring from byte `since` on, as JSON text */
static char *ring_json(uint32_t since, int *len, uint32_t *end)
{
    uint32_t start = since, n, i;
    char *tmp, *j;
    if (start > ring_total) start = ring_total;
    if (ring_total - start > OUT_RING) start = ring_total - OUT_RING;
    n = ring_total - start;
    if (n > 4096) n = 4096;           /* small answers: RAM is short while a program runs */
    if (end) *end = start + n;
    if (!(tmp = malloc(n + 1))) return 0;
    for (i = 0; i < n; i++) tmp[i] = ring[(start + i) % OUT_RING];
    j = json_text(tmp, (int)n, len);
    free(tmp);
    return j;
}

static void api_compile(const char *target)
{
    char path[VFS_PATH], out[VFS_PATH], head[VFS_PATH + 80], *j, *body;
    int line = 0, ok, jl, n;
    if (!path_param(target, "p", path)) { fail(400, "bad path"); return; }
    con_printf("  compile %s\n", path);
    ring_reset();
    con_tee = tee;
    ok = shell_compile(path, out, &line) == 0;
    con_tee = 0;
    if (!(j = ring_json(ring_total > 4096 ? ring_total - 4096 : 0, &jl, 0))) { fail(500, "out of memory"); return; }
    json_str(head, sizeof head, line ? shell_err_file : path);
    if (!(body = malloc((size_t)jl + strlen(head) + 64))) { free(j); fail(500, "out of memory"); return; }
    n = sprintf(body, "{\"ok\":%d,\"file\":%s,\"line\":%d,\"out\":%s}", ok, head, line, j);
    reply(200, "application/json", body, n, 0);
    free(j);
    free(body);
}

static void api_out(const char *target)
{
    char v[16], *j, *body;
    int jl, n;
    uint32_t since = param(target, "since", v, sizeof v) ? (uint32_t)strtoul(v, 0, 10) : 0, end;
    if (!(j = ring_json(since, &jl, &end))) { fail(500, "out of memory"); return; }
    if (!(body = malloc((size_t)jl + 80))) { free(j); fail(500, "out of memory"); return; }
    n = sprintf(body, "{\"run\":%d,\"running\":%d,\"rc\":%d,\"next\":%lu,\"more\":%d,\"text\":%s}", run_count,
                running, run_rc, (unsigned long)end, end < ring_total, j);
    reply(200, "application/json", body, n, 0);
    free(j);
    free(body);
}

static void api_key(const char *target)
{
    char t[256];
    int i;
    if (!running) { fail(409, "no program is running"); return; }
    if (!param(target, "t", t, sizeof t)) { fail(400, "no text"); return; }
    for (i = 0; t[i]; i++) con_unget(t[i] == '\r' ? '\n' : (unsigned char)t[i]);
    reply(200, "text/plain", "ok", -1, 0);
}

/* after the answer to /api/run has gone out */
static void run_pending(void)
{
    char out[VFS_PATH];
    int line;
    size_t l = strlen(run_path);
    const char *prog = run_path;
    ring_reset();
    running = 1;
    run_rc = 0;
    run_count++;
    con_tee = tee;
    con_printf("\n[web IDE] run %s\n", run_path);
    if (l > 2 && !strcasecmp(run_path + l - 2, ".c")) {
        if (shell_compile(run_path, out, &line) != 0) { run_rc = -1; goto done; }
        prog = out;
    }
    con_idle_hook = idle_hook;
    run_rc = shell_run_program(prog, vfs_basename(run_path));
    con_idle_hook = 0;
done:
    con_printf("[exit %d]\n", run_rc);
    con_flush();
    con_tee = 0;
    running = 0;
    run_path[0] = 0;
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

/* ------------------------------------------------------------------ */
/* /status: battery, uptime, Wi-Fi, cron jobs and recent notifications  */
/* ------------------------------------------------------------------ */

typedef struct { char *p; int n, cap; } SBuf;

static void sb(SBuf *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void sb(SBuf *b, const char *fmt, ...)
{
    va_list a;
    int k;
    if (!b->p) return;
    va_start(a, fmt);
    k = vsnprintf(b->p + b->n, (size_t)(b->cap - b->n), fmt, a);
    va_end(a);
    if (k > 0) b->n = b->n + k < b->cap - 1 ? b->n + k : b->cap - 1;
}

/* text made safe for HTML (html) or a JSON string (!html) */
static void sb_esc(SBuf *b, const char *s, int max, int html)
{
    for (; *s && max-- > 0; s++) {
        unsigned char c = (unsigned char)*s;
        if (html && c == '<') sb(b, "&lt;");
        else if (html && c == '>') sb(b, "&gt;");
        else if (html && c == '&') sb(b, "&amp;");
        else if (!html && (c == '"' || c == '\\')) sb(b, "\\%c", c);
        else if (c == '\n') sb(b, html ? "\n" : "\\n");
        else if (c >= 32 && c < 127) sb(b, "%c", c);
    }
}

/* the last `lines` lines of a file, malloc'd */
static char *tail_of(const char *path, int lines)
{
    int len, k = 0;
    char *t = vfs_load(path, &len, 0), *p;
    if (!t) return 0;
    for (p = t + len; p > t; p--) if (p[-1] == '\n' && p != t + len && ++k > lines) break;
    memmove(t, p, strlen(p) + 1);
    return t;
}

static void status(const char *target, int json)
{
    SBuf b;
    char t[40] = "not set", ssid[40] = "", ip[16] = "", w[48], cmd[100];
    int i, ch = 0, bat = hal_battery(&ch), rssi = 0, up = 0, runs, rc;
    int32_t nx;
    uint32_t s = hal_millis() / 1000, tot = 0, fr = 0, a = 0;
    char *notes = tail_of("/bin/settings/notify.log", 8), *log = tail_of(CRON_LOG, 12);
    (void)target;
    b.cap = 6144; b.n = 0; b.p = (char *)malloc((size_t)b.cap);
    if (!b.p) { free(notes); free(log); fail(503, "out of memory"); return; }
    b.p[0] = 0;
    if (wc_now()) wc_format(t, sizeof t, wc_now());
    if (net_supported() && (up = net_wifi_info(ssid, &a, 0, &rssi))) net_ipstr(a, ip);
    if (vfs_mounted()) vfs_space(&tot, &fr);
    if (json) {
        sb(&b, "{\"version\":\"%s\",\"chip\":\"%s\",\"uptime_s\":%u,\"time\":\"%s\",\"battery\":%d,\"charging\":%s,"
               "\"temp_c\":%.1f,\"ram_free\":%u,\"sd_free_kb\":%u,\"wifi\":{\"up\":%s,\"ssid\":\"",
           CALCIDE_VERSION, hal_chip(), (unsigned)s, t, bat, ch ? "true" : "false", (double)hal_temp_c(),
           (unsigned)hal_ram_free(), (unsigned)fr, up ? "true" : "false");
        sb_esc(&b, ssid, 40, 0);
        sb(&b, "\",\"ip\":\"%s\",\"rssi\":%d},\"cron\":[", ip, rssi);
        for (i = 0; cron_info(i, cmd, sizeof cmd, &nx, &runs, &rc); i++) {
            cron_when(i, w, sizeof w);
            sb(&b, "%s{\"when\":\"%s\",\"cmd\":\"", i ? "," : "", w);
            sb_esc(&b, cmd, 100, 0);
            sb(&b, "\",\"next_s\":%d,\"runs\":%d,\"last_ok\":%s}", (int)nx, runs, !runs ? "null" : rc ? "false" : "true");
        }
        sb(&b, "],\"notifications\":\"");
        sb_esc(&b, notes ? notes : "", 1500, 0);
        sb(&b, "\"}\n");
        reply(200, "application/json", b.p, b.n, 0);
    } else {
        sb(&b, "<!doctype html><html><head><meta charset=utf-8><meta name=viewport content='width=device-width'>"
               "<meta http-equiv=refresh content=10><title>PicoCalc status</title><style>"
               "body{font:15px system-ui,sans-serif;margin:16px;background:#111;color:#ddd;max-width:720px}"
               "h1{font-size:20px;color:#6cf}h2{font-size:16px;color:#6cf;margin-top:20px}"
               "table{border-collapse:collapse;width:100%%}td{padding:3px 8px 3px 0;vertical-align:top}"
               ".k{color:#888;width:130px}.ok{color:#6d6}.bad{color:#f66}pre{background:#000;padding:8px;"
               "white-space:pre-wrap;font-size:13px}</style></head><body>");
        sb(&b, "<h1>PicoCalc &middot; CalcIDE %s</h1><table>", CALCIDE_VERSION);
        sb(&b, "<tr><td class=k>Battery<td>%d%%%s", bat, ch ? " (charging)" : "");
        sb(&b, "<tr><td class=k>Up for<td>%ud %02uh %02um", (unsigned)(s / 86400), (unsigned)(s / 3600 % 24), (unsigned)(s / 60 % 60));
        sb(&b, "<tr><td class=k>Clock<td>%s", t);
        sb(&b, "<tr><td class=k>Chip<td>%s at %d MHz, %.1f &deg;C", hal_chip(), hal_cpu_khz() / 1000, (double)hal_temp_c());
        sb(&b, "<tr><td class=k>Memory<td>%u KB free", (unsigned)(hal_ram_free() / 1024));
        sb(&b, "<tr><td class=k>SD card<td>%u MB free of %u MB", (unsigned)(fr / 1024), (unsigned)(tot / 1024));
        sb(&b, "<tr><td class=k>Wi-Fi<td>");
        if (up) { sb_esc(&b, ssid, 40, 1); sb(&b, ", %s, %d dBm", ip, rssi); } else sb(&b, "not connected");
        sb(&b, "</table><h2>Scheduled commands</h2><table>");
        for (i = 0; cron_info(i, cmd, sizeof cmd, &nx, &runs, &rc); i++) {
            cron_when(i, w, sizeof w);
            sb(&b, "<tr><td class=k>%s<td>", w);
            sb_esc(&b, cmd, 100, 1);
            if (nx >= 0) sb(&b, " <span class=k>in %dm</span>", (int)(nx / 60));
            if (runs) sb(&b, " <span class=%s>%s</span>", rc ? "bad" : "ok", rc ? "last run failed" : "last run ok");
        }
        if (!i) sb(&b, "<tr><td>none (cron add ...)");
        sb(&b, "</table><h2>Recent notifications</h2><pre>");
        sb_esc(&b, notes && *notes ? notes : "none yet (the notify package logs here)\n", 1500, 1);
        sb(&b, "</pre><h2>cron log</h2><pre>");
        sb_esc(&b, log && *log ? log : "nothing yet\n", 2000, 1);
        sb(&b, "</pre><p class=k>Refreshes every 10 s. JSON: /api/status</p></body></html>");
        reply(200, "text/html; charset=utf-8", b.p, b.n, 0);
    }
    free(b.p);
    free(notes);
    free(log);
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
    if (!strcmp(target, "/status") || !strncmp(target, "/status?", 8)) {
        if (!param(target, "k", k, sizeof k) || strcmp(k, pin)) {
            static const char *ask = "<!doctype html><meta name=viewport content='width=device-width'><title>PicoCalc status</title>"
                "<body style='font:16px system-ui;background:#111;color:#ddd;margin:24px'><form>PIN shown on the PicoCalc: "
                "<input name=k size=8 autofocus> <button>Show status</button></form>";
            if (param(target, "k", k, sizeof k) && ++bad_pins > 3) hal_sleep_ms(2000);
            reply(200, "text/html; charset=utf-8", ask, -1, 0);
            return;
        }
        bad_pins = 0;
        status(target, 0);
        return;
    }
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
    if (!strncmp(target, "/api/status", 11) && !strcmp(method, "GET")) { status(target, 1); return; }
    if (!strncmp(target, "/api/out", 8) && !strcmp(method, "GET")) { api_out(target); return; }
    if (!strncmp(target, "/api/key", 8) && !strcmp(method, "POST")) { api_key(target); return; }
    if (!strncmp(target, "/api/stop", 9) && !strcmp(method, "POST")) {
        if (running) con_request_break();
        reply(200, "text/plain", running ? "stopping" : "not running", -1, 0);
        return;
    }
    if (running) { fail(503, "a program is running on the PicoCalc"); return; }
    if (!strncmp(target, "/api/compile", 12) && !strcmp(method, "POST")) api_compile(target);
    else if (!strncmp(target, "/api/run", 8) && !strcmp(method, "POST")) {
        if (!path_param(target, "p", run_path) || !vfs_stat(run_path, 0, 0)) { run_path[0] = 0; fail(404, "no such program"); return; }
        {
            char n[16];
            snprintf(n, sizeof n, "%d", run_count + 1);     /* the number this run will have */
            reply(200, "text/plain", n, -1, 0);
        }
    } else if (!strncmp(target, "/api/ls", 7) && !strcmp(method, "GET")) api_ls(target);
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
    listen_h = lh;
    iobuf = malloc(IO_BUF);
    req = malloc(REQ_MAX + 1);
    ring = malloc(OUT_RING);
    if (!iobuf || !req || !ring) { free(iobuf); free(req); free(ring); ring = 0; net_close(lh); con_puts("httpd: out of memory\n"); return 1; }
    ring_reset();
    running = 0;
    run_path[0] = 0;
    if (g_net.httpd_pin[0]) snprintf(pin, sizeof pin, "%s", g_net.httpd_pin);
    else snprintf(pin, sizeof pin, "%06u", (unsigned)(net_random() % 1000000u));
    bad_pins = 0;
    net_wifi_info(0, &ip, 0, 0);
    net_ipstr(ip, ipstr);
    con_printf("Web file manager and IDE are on. In a browser open\n  http://%s", ipstr);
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
        if (run_path[0]) run_pending();
    }
    net_close(lh);
    free(iobuf);
    free(req);
    free(ring);
    iobuf = 0;
    req = 0;
    ring = 0;
    con_puts("Web file manager is off.\n");
    return 0;
}

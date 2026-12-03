/* netcmds.c - the wireless shell commands: wifi, net, ping, wget.
 * (httpd is in httpd.c, `xfer wifi` in xfer.c.) */
#include <stdint.h>
#include "netcmds.h"
#include "net.h"
#include "netcfg.h"
#include "http.h"
#include "tls.h"
#include "console.h"
#include "vfs.h"
#include "hal.h"
#include "config.h"
#include "shell.h"
#include "wallclock.h"
#include "sntp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>

static int brk(void) { return con_poll_break(); }

static void install_certs(void)
{
    int i;
    for (i = 0; i < embedded_count; i++)
        if (!strcmp(embedded_files[i].path, NET_CERTS)) {
            if (netcfg_ensure_dir()) vfs_save(NET_CERTS, embedded_files[i].data, (int)embedded_files[i].len);
            return;
        }
}

void netcmds_init(void)
{
    net_break_check = brk;
    netcfg_certs_hook = install_certs;
    netcfg_load();
    net_set_hostname(g_net.hostname);
    /* first boot on a Pico 2 W: put the settings where they can be edited */
    if (net_supported() && vfs_mounted() && !vfs_stat(NET_CFG, 0, 0)) {
        netcfg_save();
        netcfg_install_certs();
    }
}

static int need_net(const char *who)
{
    if (net_supported()) return 1;
    con_printf("%s: %s\n", who, net_strerror(NET_ENOTSUP));
    return 0;
}

static const char *bars(int rssi)
{
    return rssi >= -55 ? "####" : rssi >= -67 ? "###." : rssi >= -75 ? "##.." : rssi >= -85 ? "#..." : "....";
}

/* a password typed with * echo; -1 if cancelled */
static int read_secret(const char *prompt, char *out, int cap)
{
    int n = 0, k;
    con_puts(prompt);
    for (;;) {
        con_flush();
        k = con_getkey();
        if (k == '\r' || k == '\n') break;
        if (k == KEY_ESC || k == KEY_CTRL('c') || k < 0) { con_puts("\n"); return -1; }
        if ((k == 8 || k == 127) && n > 0) { n--; con_puts("\b \b"); continue; }
        if (k >= 32 && k < 127 && n < cap - 1) { out[n++] = (char)k; con_putc('*'); }
    }
    out[n] = 0;
    con_puts("\n");
    return n;
}

static void wifi_status(void)
{
    char ssid[33], s[16];
    uint32_t ip, gw;
    int rssi;
    if (!net_wifi_info(ssid, &ip, &gw, &rssi)) {
        con_puts("Wi-Fi: not connected\n");
        return;
    }
    con_printf("Wi-Fi:    %s\n", ssid);
    net_ipstr(ip, s);
    con_printf("address:  %s\n", s);
    if (gw) { net_ipstr(gw, s); con_printf("gateway:  %s\n", s); }
    con_printf("signal:   %d dBm %s\n", rssi, bars(rssi));
    con_printf("hostname: %s\n", g_net.hostname);
}

static int wifi_scan(void)
{
    static net_ap ap[24];
    int n, i, j;
    con_puts("scanning...\n");
    con_flush();
    n = net_wifi_scan(ap, 24, 8000);
    if (n < 0) { con_printf("wifi: %s\n", net_strerror(n)); return 1; }
    /* strongest first */
    for (i = 1; i < n; i++)
        for (j = i; j > 0 && ap[j].rssi > ap[j - 1].rssi; j--) { net_ap t = ap[j]; ap[j] = ap[j - 1]; ap[j - 1] = t; }
    for (i = 0; i < n; i++)
        con_printf("%s %4d %2d %c %s\n", bars(ap[i].rssi), ap[i].rssi, ap[i].channel, ap[i].secure ? '*' : ' ', ap[i].ssid);
    con_printf("%d network%s (* = password)\n", n, n == 1 ? "" : "s");
    return 0;
}

static int wifi_join(const char *ssid, const char *pass_in, int save)
{
    char pass[65];
    char ssids[NET_MAX_SAVED][33], passes[NET_MAX_SAVED][65];
    int r, i, n;
    if (pass_in) snprintf(pass, sizeof pass, "%s", pass_in);
    else {
        /* a saved password, or ask */
        pass[0] = 0;
        n = netcfg_networks(ssids, passes, NET_MAX_SAVED);
        for (i = 0; i < n; i++) if (!strcmp(ssids[i], ssid)) { strcpy(pass, passes[i]); break; }
        if (i == n && read_secret("password (Enter if none): ", pass, sizeof pass) < 0) return 1;
    }
    con_printf("joining %s...\n", ssid);
    con_flush();
    r = net_wifi_join(ssid, pass[0] ? pass : 0, g_net.join_timeout * 1000);
    if (r != NET_OK) { con_printf("wifi: %s\n", net_strerror(r)); return 1; }
    sntp_after_join(0);
    if (save) {
        if (netcfg_remember(ssid, pass)) con_printf("saved in %s\n", NET_NETWORKS);
        else con_printf("wifi: could not save to %s (%s)\n", NET_NETWORKS, vfs_error());
    }
    wifi_status();
    return 0;
}

/* wifi diag: each step on the screen and in a log file, synced at once,
 * so the file shows how far it got even if the PicoCalc freezes */
#define DIAG_LOG NET_DIR "/diag.log"
static uint32_t diag_t0;

static void diag_log(const char *fmt, ...)
{
    char line[160];
    int n;
    va_list ap;
    vfile *f;
    n = snprintf(line, sizeof line, "%6u ", (unsigned)(hal_millis() - diag_t0));
    va_start(ap, fmt);
    n += vsnprintf(line + n, sizeof line - (size_t)n - 1, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof line - 2) n = (int)sizeof line - 2;
    line[n++] = '\n';
    line[n] = 0;
    con_puts(line);
    con_flush();
    if ((f = vfs_open(DIAG_LOG, "a"))) { vfs_write(f, line, n); vfs_close(f); vfs_sync(); }
}

static int wifi_diag(void)
{
    diag_t0 = hal_millis();
    netcfg_ensure_dir();
    vfs_remove(DIAG_LOG);
    diag_log("CalcIDE %s wifi diag", CALCIDE_VERSION);
    net_diag(diag_log);
    con_printf("(saved in %s)\n", DIAG_LOG);
    return 0;
}

int c_wifi(int argc, char **argv)
{
    const char *sub = argc > 1 ? argv[1] : "status";
    if (!need_net("wifi")) return 1;
    if (!strcmp(sub, "status")) { wifi_status(); return 0; }
    if (!strcmp(sub, "scan")) return wifi_scan();
    if (!strcmp(sub, "diag")) return wifi_diag();
    if (!strcmp(sub, "join") || !strcmp(sub, "connect")) {
        int nosave = argc > 2 && !strcmp(argv[argc - 1], "--nosave");
        if (nosave) argc--;
        if (argc < 3) { con_puts("usage: wifi join NAME [PASSWORD] [--nosave]\n"); return 1; }
        return wifi_join(argv[2], argc > 3 ? argv[3] : 0, !nosave);
    }
    if (!strcmp(sub, "auto")) {
        int r;
        net_wifi_leave();
        r = net_ensure_up(1);
        if (r != NET_OK) { con_printf("wifi: %s\n", r == NET_ENOWIFI ? "no saved network is in range" : net_strerror(r)); return 1; }
        wifi_status();
        return 0;
    }
    if (!strcmp(sub, "off") || !strcmp(sub, "leave")) { net_wifi_leave(); con_puts("Wi-Fi off\n"); return 0; }
    if (!strcmp(sub, "saved") || !strcmp(sub, "list")) {
        char ssids[NET_MAX_SAVED][33], passes[NET_MAX_SAVED][65];
        int n = netcfg_networks(ssids, passes, NET_MAX_SAVED), i;
        for (i = 0; i < n; i++) con_printf("%2d %s%s\n", i + 1, ssids[i], passes[i][0] ? "" : "  (open)");
        if (!n) con_puts("no saved networks (wifi join NAME saves one)\n");
        return 0;
    }
    if (!strcmp(sub, "forget")) {
        if (argc < 3) { con_puts("usage: wifi forget NAME\n"); return 1; }
        if (!netcfg_forget(argv[2])) { con_printf("wifi: %s is not saved\n", argv[2]); return 1; }
        con_printf("forgot %s\n", argv[2]);
        return 0;
    }
    con_puts("usage: wifi [status|scan|join NAME [PASS]|auto|saved|forget NAME|off|diag]\n");
    return 1;
}

int c_net(int argc, char **argv)
{
    if (argc < 2) { netcfg_print(); con_printf("(%s)\n", NET_CFG); return 0; }
    if (!strcmp(argv[1], "set") && argc > 3) {
        int r = netcfg_set(argv[2], argv[3]);
        if (!r) { con_printf("net: unknown setting %s\n", argv[2]); return 1; }
        if (r < 0) { con_printf("net: bad value for %s: %s\n", argv[2], argv[3]); return 1; }
        if (!netcfg_save()) { con_printf("net: cannot save %s: %s\n", NET_CFG, vfs_error()); return 1; }
        if (!strcmp(argv[2], "hostname")) net_set_hostname(g_net.hostname);
        return 0;
    }
    if (!strcmp(argv[1], "reload")) { netcfg_load(); tls_forget_certs(); return 0; }
    if (!strcmp(argv[1], "defaults")) { vfs_remove(NET_CFG); netcfg_load(); return !netcfg_save(); }
    con_puts("usage: net | net set KEY VALUE | net reload | net defaults\n");
    return 1;
}

int c_ping(int argc, char **argv)
{
    uint32_t ip;
    char s[16];
    int i, count = g_net.ping_count, ok = 0, r, sum = 0, mn = 1 << 30, mx = 0;
    const char *host = 0;
    if (!need_net("ping")) return 1;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-c") && i + 1 < argc) count = atoi(argv[++i]);
        else host = argv[i];
    }
    if (!host) { con_puts("usage: ping HOST [-c N]  (-c 0 = until a key is pressed)\n"); return 1; }
    if ((r = net_lookup(host, &ip)) != NET_OK) { con_printf("ping: %s: %s\n", host, net_strerror(r)); return 1; }
    net_ipstr(ip, s);
    con_printf("PING %s (%s)\n", host, s);
    for (i = 0; count <= 0 || i < count; i++) {
        uint32_t t0 = hal_millis();
        con_flush();
        r = net_ping(ip, i + 1, 2000);
        if (r == NET_EBREAK) break;
        if (r >= 0) {
            con_printf("reply from %s: seq=%d time=%d ms\n", s, i + 1, r);
            ok++; sum += r;
            if (r < mn) mn = r;
            if (r > mx) mx = r;
        } else if (r == NET_ENOTSUP) { con_printf("ping: %s\n", "ICMP is not allowed here"); return 1; }
        else con_printf("seq=%d %s\n", i + 1, net_strerror(r));
        /* one a second */
        while (hal_millis() - t0 < 1000 && (count <= 0 || i + 1 < count))
            if (con_poll_break()) { i++; goto done; } else hal_sleep_ms(20);
    }
done:
    con_printf("%d sent, %d received, %d%% lost", i, ok, i ? (i - ok) * 100 / i : 0);
    if (ok) con_printf(", %d/%d/%d ms min/avg/max", mn, sum / ok, mx);
    con_puts("\n");
    return ok ? 0 : 1;
}

/* wget ----------------------------------------------------------------- */

typedef struct { vfile *f; int failed; int quiet; int lastw; } WgetOut;

static int wget_sink(void *ctx, const void *data, int n)
{
    WgetOut *o = ctx;
    if (vfs_write(o->f, data, n) != n) { o->failed = 1; return -1; }
    return 0;
}

/* wget URL - : the body on the screen */
static int print_sink(void *ctx, const void *data, int n)
{
    (void)ctx;
    con_write(data, n);
    return con_poll_break() ? -1 : 0;
}

static void human(uint32_t n, char *out)
{
    if (n < 10240) sprintf(out, "%u B", (unsigned)n);
    else if (n < 10u * 1024 * 1024) sprintf(out, "%u KB", (unsigned)(n / 1024));
    else sprintf(out, "%u.%u MB", (unsigned)(n >> 20), (unsigned)((n & 0xFFFFF) * 10 >> 20));
}

static void wget_progress(void *ctx, uint32_t got, int32_t total, uint32_t ms)
{
    WgetOut *o = ctx;
    char a[24], b[24], line[80];
    int w;
    if (o->quiet) return;
    human(got, a);
    human((uint32_t)((uint64_t)got * 1000 / (ms ? ms : 1)), b);
    if (total > 0) {
        int cols = con_cols() - 30, fill;
        if (cols < 8) cols = 8;
        if (cols > 30) cols = 30;
        fill = (int)((int64_t)got * cols / total);
        if (fill > cols) fill = cols;
        w = snprintf(line, sizeof line, "\r[%.*s%.*s] %s %s/s", fill, "##############################",
                     cols - fill, "..............................", a, b);
    } else w = snprintf(line, sizeof line, "\r%s %s/s", a, b);
    con_puts(line);
    if (w < o->lastw) con_printf("%*s", o->lastw - w, "");
    o->lastw = w;
    con_flush();
}

int c_wget(int argc, char **argv)
{
    char url[512], out[VFS_PATH], err[160], tmp[VFS_PATH + 8];
    const char *src = 0, *dst = 0, *base;
    int i, r, quiet = 0, limit = g_net.download_limit, to_screen = 0;
    WgetOut o;
    if (!need_net("wget")) return 1;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-q")) quiet = 1;
        else if (!strcmp(argv[i], "-O") && i + 1 < argc) dst = argv[++i];
        else if (!strcmp(argv[i], "--limit") && i + 1 < argc) limit = atoi(argv[++i]);
        else if (!src) src = argv[i];
        else if (!dst) dst = argv[i];
    }
    if (!src) {
        con_puts("usage: wget URL [FILE] [-q] [--limit KB/s]\n"
                 "  URL: http://..., https://..., or gh:USER/REPO/PATH (GitHub;\n"
                 "  gh:USER/REPO@BRANCH/PATH for a branch). FILE - prints it.\n");
        return 1;
    }
    if (!http_expand_url(src, url, sizeof url)) { con_printf("wget: bad URL %s\n", src); return 1; }
    if (dst && !strcmp(dst, "-")) to_screen = 1;
    if (!to_screen) {
        int isdir = 0;
        /* the last part of the URL, without ?query */
        char name[64];
        const char *q = strrchr(url, '/');
        base = q && q[1] && strstr(url, "://") + 3 < q ? q + 1 : "index.html";
        snprintf(name, sizeof name, "%.*s", (int)strcspn(base, "?#"), base);
        if (!name[0]) strcpy(name, "index.html");
        if (!dst) dst = name;
        if (!vfs_resolve(dst, out)) { con_puts("wget: path too long\n"); return 1; }
        if (vfs_stat(out, &isdir, 0) && isdir) {
            char t[VFS_PATH + 80];
            snprintf(t, sizeof t, "%s/%s", out, name);
            if (strlen(t) >= sizeof out) { con_puts("wget: path too long\n"); return 1; }
            strcpy(out, t);
        }
        /* download to a temporary name, so a failure leaves no half file */
        snprintf(tmp, sizeof tmp, "%s.part", out);
        if (!(o.f = vfs_open(tmp, "w"))) { con_printf("wget: cannot create %s: %s\n", tmp, vfs_error()); return 1; }
    }
    if (!quiet) { con_printf("%s\n", url); con_flush(); }
    o.failed = 0;
    o.quiet = quiet || to_screen;
    o.lastw = 0;
    if (to_screen)
        r = http_get(url, print_sink, 0, 0, 0, limit, err, sizeof err);
    else
        r = http_get(url, wget_sink, &o, wget_progress, &o, limit, err, sizeof err);
    if (!to_screen) {
        vfs_close(o.f);
        if (!quiet && o.lastw) con_puts("\n");
        if (r >= 200 && r < 300 && !o.failed) {
            vfs_remove(out);
            if (!vfs_rename(tmp, out)) { con_printf("wget: cannot rename to %s: %s\n", out, vfs_error()); return 1; }
            if (!quiet) {
                uint32_t sz = 0;
                char h[24];
                vfs_stat(out, 0, &sz);
                human(sz, h);
                con_printf("saved %s (%s)\n", out, h);
            }
            return 0;
        }
        vfs_remove(tmp);
    }
    if (o.failed) con_printf("wget: cannot write %s (disk full?)\n", tmp);
    else if (r < 200 || r >= 300) con_printf("wget: %s\n", err);
    return r >= 200 && r < 300 ? 0 : 1;
}

/* downloads for pkg and update ------------------------------------------ */

int net_fetch(const char *src, const char *path, int quiet, char *err, int errlen)
{
    char url[512], tmp[VFS_PATH + 8];
    WgetOut o;
    int r;
    if (!http_expand_url(src, url, sizeof url)) { snprintf(err, (size_t)errlen, "bad URL %s", src); return 1; }
    snprintf(tmp, sizeof tmp, "%s.part", path);
    if (!(o.f = vfs_open(tmp, "w"))) { snprintf(err, (size_t)errlen, "cannot create %s: %s", tmp, vfs_error()); return 1; }
    o.failed = 0;
    o.quiet = quiet;
    o.lastw = 0;
    r = http_get(url, wget_sink, &o, wget_progress, &o, g_net.download_limit, err, errlen);
    vfs_close(o.f);
    if (o.lastw) con_puts("\n");
    if (r >= 200 && r < 300 && !o.failed) {
        vfs_remove(path);
        if (vfs_rename(tmp, path)) return 0;
        snprintf(err, (size_t)errlen, "cannot rename to %s: %s", path, vfs_error());
    } else if (o.failed) snprintf(err, (size_t)errlen, "cannot write %s (disk full?)", tmp);
    vfs_remove(tmp);
    return 1;
}

typedef struct { char *buf; int len, cap; } MemOut;

static int mem_sink(void *ctx, const void *data, int n)
{
    MemOut *m = ctx;
    if (m->len + n > m->cap) return -1;
    memcpy(m->buf + m->len, data, (size_t)n);
    m->len += n;
    return 0;
}

char *net_fetch_mem(const char *src, int max, int *len, char *err, int errlen)
{
    char url[512];
    MemOut m;
    int r;
    if (!http_expand_url(src, url, sizeof url)) { snprintf(err, (size_t)errlen, "bad URL %s", src); return 0; }
    if (!(m.buf = malloc((size_t)max + 1))) { snprintf(err, (size_t)errlen, "out of memory"); return 0; }
    m.len = 0;
    m.cap = max;
    r = http_get(url, mem_sink, &m, 0, 0, 0, err, errlen);
    if (r < 200 || r >= 300) {
        if (r >= 200) snprintf(err, (size_t)errlen, "too big (over %d KB)", max / 1024);
        free(m.buf);
        return 0;
    }
    m.buf[m.len] = 0;
    if (len) *len = m.len;
    return m.buf;
}

/* date ------------------------------------------------------------------ */

static const char *const wdays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

static void show_date(void)
{
    uint32_t now = wc_now();
    char t[32], z[16];
    wc_tm tm;
    if (!now) {
        con_puts("The time is not set.\n");
        if (net_supported()) con_puts("Join Wi-Fi (it is set from the network), or: date sync\n");
        con_puts("Set it by hand: date set 2026-12-03 14:05\n");
        return;
    }
    wc_local(now, &tm);
    wc_format(t, sizeof t, now);
    wc_zone_name(z, sizeof z, now);
    con_printf("%s %s %s%s\n", wdays[tm.wday], t, z, wc_in_dst(now) ? " (summer time)" : "");
    if (wc_source() == WC_NTP) {
        uint32_t a = wc_age();
        if (a < 120) con_printf("(from %s, %u s ago)\n", g_net.ntp_server, (unsigned)a);
        else if (a < 7200) con_printf("(from %s, %u min ago)\n", g_net.ntp_server, (unsigned)(a / 60));
        else con_printf("(from %s, %u h ago)\n", g_net.ntp_server, (unsigned)(a / 3600));
    } else con_printf("(%s)\n", wc_source_name());
}

/* at power-on, after the banner: Wi-Fi, the clock and an update check,
 * as the boot_* settings ask. Esc (the break key) skips the rest. */
void netcmds_boot(void)
{
    char err[120];
    int r;
    if (!net_supported() || !(g_net.boot_join || g_net.boot_clock || g_net.boot_update)) return;
    con_set_fg(8);
    if (!net_wifi_up()) {
        r = net_ensure_up(1);
        if (r != NET_OK) {
            con_printf("Wi-Fi at boot: %s\n", net_strerror(r));
            con_default_color();
            return;
        }
    }
    if (g_net.boot_clock && wc_source() != WC_HOST && wc_source() != WC_MANUAL &&
        !(wc_source() == WC_NTP && wc_age() < 600)) {
        if (sntp_sync(g_net.ntp_server, 3000, err, sizeof err) == NET_OK) {
            char t[32];
            wc_format(t, sizeof t, wc_now());
            con_printf("clock set: %s\n", t);
        } else con_printf("clock: %s\n", err);
    }
    con_default_color();
    if (g_net.boot_update && !con_poll_break()) update_boot_notice();
    con_flush();
}

int c_date(int argc, char **argv)
{
    if (argc < 2) { show_date(); return 0; }
    if (!strcmp(argv[1], "sync")) {
        char err[120];
        const char *srv = argc > 2 ? argv[2] : g_net.ntp_server;
        int r;
        if (!need_net("date")) return 1;
        con_printf("asking %s...\n", srv);
        con_flush();
        if ((r = sntp_sync(srv, g_net.timeout * 1000 < 9000 ? g_net.timeout * 1000 : 9000, err, sizeof err)) != NET_OK) {
            con_printf("date: %s\n", err);
            return 1;
        }
        show_date();
        return 0;
    }
    if (!strcmp(argv[1], "utc")) {
        char t[32];
        wc_tm tm;
        uint32_t now = wc_now();
        if (!now) { show_date(); return 1; }
        wc_split(now, &tm);
        snprintf(t, sizeof t, "%04d-%02d-%02d %02d:%02d:%02d", tm.year, tm.mon, tm.day, tm.hour, tm.min, tm.sec);
        con_printf("%s %s UTC  (%u)\n", wdays[tm.wday], t, (unsigned)now);
        return 0;
    }
    if (!strcmp(argv[1], "set") && argc > 2) {
        int y, mo, d, h = 0, mi = 0, se = 0, n;
        const char *tm = argc > 3 ? argv[3] : 0;
        uint32_t now = wc_now();
        if (sscanf(argv[2], "%d-%d-%d", &y, &mo, &d) == 3) {
            if (tm && sscanf(tm, "%d:%d:%d", &h, &mi, &se) < 2) goto bad;
        } else if ((n = sscanf(argv[2], "%d:%d:%d", &h, &mi, &se)) >= 2 && now) {
            wc_tm t;
            wc_local(now, &t);
            y = t.year; mo = t.mon; d = t.day;
        } else goto bad;
        if (y < 2000 || y > 2105 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || se > 59 || h < 0 || mi < 0 || se < 0) goto bad;
        wc_set(wc_from_local(y, mo, d, h, mi, se), WC_MANUAL);
        show_date();
        return 0;
    bad:
        con_puts("usage: date set YYYY-MM-DD [HH:MM[:SS]] | date set HH:MM[:SS]\n");
        return 1;
    }
    if (!strcmp(argv[1], "zone") && argc > 2) {
        char *a[4] = {"net", "set", "timezone", argv[2]};
        if (c_net(4, a)) return 1;
        if (argc > 3) { char *b[4] = {"net", "set", "dst", argv[3]}; if (c_net(4, b)) return 1; }
        show_date();
        return 0;
    }
    con_puts("usage: date | date sync [SERVER] | date set YYYY-MM-DD [HH:MM[:SS]] | date utc\n"
             "       date zone HOURS [us|eu|none]   (e.g. date zone -5 us)\n");
    return 1;
}

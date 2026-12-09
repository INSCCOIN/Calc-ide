/* netcfg.c - the wireless settings in /bin/wireless/ (see netcfg.h). */
#include <stdint.h>
#include "netcfg.h"
#include "net.h"
#include "vfs.h"
#include "console.h"
#include "wallclock.h"
#include "sntp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

NetConf g_net;

static void defaults(void)
{
    memset(&g_net, 0, sizeof g_net);
    g_net.autojoin = 1;
    g_net.download_limit = 2048;    /* 2 MB/s */
    g_net.timeout = 15;
    g_net.join_timeout = 20;
    g_net.httpd_port = 80;
    g_net.xfer_port = 7878;
    g_net.share_port = 7879;
    g_net.tls_verify = 1;
    g_net.ping_count = 4;
    strcpy(g_net.hostname, "picocalc");
    strcpy(g_net.github_branch, "HEAD");
    g_net.ntp = 1;
    strcpy(g_net.ntp_server, "pool.ntp.org");
    strcpy(g_net.timezone, "0");
    strcpy(g_net.dst, "none");
    strcpy(g_net.pkg_repo, "gh:INSCCOIN/Calc-ide/pkg");
    strcpy(g_net.update_url, "gh:INSCCOIN/Calc-ide/dist");
}

static struct { const char *key; int *i; char *s; int cap; const char *help; } keys[] = {
    {"autojoin", &g_net.autojoin, 0, 0, "join a saved network when one is needed (1/0)"},
    {"download_limit", &g_net.download_limit, 0, 0, "wget speed limit in KB/s, 0 = none (2048 = 2 MB/s)"},
    {"timeout", &g_net.timeout, 0, 0, "seconds to wait for a server"},
    {"join_timeout", &g_net.join_timeout, 0, 0, "seconds to wait when joining Wi-Fi"},
    {"httpd_port", &g_net.httpd_port, 0, 0, "web file manager port"},
    {"xfer_port", &g_net.xfer_port, 0, 0, "wireless xfer port"},
    {"share_port", &g_net.share_port, 0, 0, "share port (UDP and TCP)"},
    {"tls_verify", &g_net.tls_verify, 0, 0, "check HTTPS certificates against certs.pem (1/0)"},
    {"ping_count", &g_net.ping_count, 0, 0, "pings sent by `ping HOST`"},
    {"hostname", 0, g_net.hostname, sizeof g_net.hostname, "name shown to the router"},
    {"github_branch", 0, g_net.github_branch, sizeof g_net.github_branch, "branch for gh: URLs (HEAD = default)"},
    {"ntp", &g_net.ntp, 0, 0, "set the clock from the network after joining Wi-Fi (1/0)"},
    {"ntp_server", 0, g_net.ntp_server, sizeof g_net.ntp_server, "time server (host or host:port)"},
    {"timezone", 0, g_net.timezone, sizeof g_net.timezone, "hours from UTC: -5 New York, 0 London, +5:30 India"},
    {"dst", 0, g_net.dst, sizeof g_net.dst, "daylight saving time: us, eu or none"},
    {"pkg_repo", 0, g_net.pkg_repo, sizeof g_net.pkg_repo, "package repository for pkg (gh:USER/REPO/FOLDER or a URL)"},
    {"update_url", 0, g_net.update_url, sizeof g_net.update_url, "where update looks for new firmware"},
    {"boot_join", &g_net.boot_join, 0, 0, "join a saved Wi-Fi network at power-on (1/0)"},
    {"boot_clock", &g_net.boot_clock, 0, 0, "set the clock from the network at power-on (1/0)"},
    {"boot_update", &g_net.boot_update, 0, 0, "look for new firmware at power-on; never installs (1/0)"},
    {"httpd_pin", 0, g_net.httpd_pin, sizeof g_net.httpd_pin, "fixed web IDE PIN, 4-7 digits (empty = new each time)"},
};
#define NKEYS ((int)(sizeof keys / sizeof keys[0]))

static char *trim(char *s)
{
    char *e;
    while (*s == ' ' || *s == '\t') s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
    return s;
}

int netcfg_set(const char *key, const char *val)
{
    int i;
    for (i = 0; i < NKEYS; i++) {
        if (strcmp(key, keys[i].key)) continue;
        if (!strcmp(key, "timezone")) { int m; if (!wc_parse_zone(val, &m)) return -1; }
        if (!strcmp(key, "httpd_pin") && *val) {
            const char *c;
            if (strlen(val) < 4 || strlen(val) > 7) return -1;
            for (c = val; *c; c++) if (*c < '0' || *c > '9') return -1;
        }
        if (keys[i].i) *keys[i].i = atoi(val);
        else snprintf(keys[i].s, (size_t)keys[i].cap, "%s", val);
        netcfg_apply();
        return 1;
    }
    return 0;
}

/* the i-th wireless setting as "KEY<TAB>VALUE<TAB>net<TAB>HELP"; 0 past the end */
int netcfg_key(int i, char *out, int cap)
{
    char v[100];
    if (i < 0 || i >= NKEYS) return 0;
    if (!strcmp(keys[i].key, "httpd_port") || !strcmp(keys[i].key, "share_port") || !strcmp(keys[i].key, "httpd_pin")) v[0] = 0;
    netcfg_get(keys[i].key, v, sizeof v);
    snprintf(out, (size_t)cap, "%s\t%s\tnet\t%s", keys[i].key, v, keys[i].help);
    return 1;
}

int netcfg_get(const char *key, char *out, int cap)
{
    int i;
    for (i = 0; i < NKEYS; i++) {
        if (strcmp(key, keys[i].key)) continue;
        if (keys[i].i) snprintf(out, (size_t)cap, "%d", *keys[i].i);
        else snprintf(out, (size_t)cap, "%s", keys[i].s);
        return 1;
    }
    return 0;
}

void netcfg_apply(void)
{
    int m = 0;
    wc_parse_zone(g_net.timezone, &m);
    wc_set_zone(m, wc_parse_dst(g_net.dst));
}

int netcfg_ensure_dir(void)
{
    int isdir = 0;
    if (vfs_stat(NET_DIR, &isdir, 0) && isdir) return 1;
    vfs_mkdir("/bin");
    return vfs_mkdir(NET_DIR);
}

void netcfg_load(void)
{
    char *txt, *line, *next;
    defaults();
    netcfg_apply();
    if (!(txt = vfs_load(NET_CFG, 0, 0))) return;
    for (line = txt; line && *line; line = next) {
        char *eq;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        line = trim(line);
        if (!*line || *line == '#' || !(eq = strchr(line, '='))) continue;
        *eq = 0;
        netcfg_set(trim(line), trim(eq + 1));
    }
    free(txt);
}

int netcfg_save(void)
{
    char buf[2600];
    int i, n = snprintf(buf, sizeof buf, "# CalcIDE wireless settings (net set KEY VALUE, or edit this file)\n");
    for (i = 0; i < NKEYS; i++) {
        n += snprintf(buf + n, sizeof buf - (size_t)n, "\n# %s\n", keys[i].help);
        if (keys[i].i) n += snprintf(buf + n, sizeof buf - (size_t)n, "%s = %d\n", keys[i].key, *keys[i].i);
        else n += snprintf(buf + n, sizeof buf - (size_t)n, "%s = %s\n", keys[i].key, keys[i].s);
    }
    return netcfg_ensure_dir() && vfs_save(NET_CFG, buf, n);
}

void netcfg_print(void)
{
    int i;
    for (i = 0; i < NKEYS; i++) {
        if (keys[i].i) con_printf("%-15s %d\n", keys[i].key, *keys[i].i);
        else con_printf("%-15s %s\n", keys[i].key, keys[i].s);
    }
}

/* the shell sets this: it copies certs.pem out of the firmware */
void (*netcfg_certs_hook)(void);

void netcfg_install_certs(void)
{
    if (netcfg_certs_hook && !vfs_stat(NET_CERTS, 0, 0)) netcfg_certs_hook();
}

/* networks.cfg: "name" "password" per line; quotes may be left off
 * words without spaces; \" and \\ inside quotes */
static char *token(char **p, char *out, int cap)
{
    char *s = *p;
    int n = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (!*s) return 0;
    if (*s == '"') {
        s++;
        while (*s && *s != '"') {
            if (*s == '\\' && s[1]) s++;
            if (n < cap - 1) out[n++] = *s;
            s++;
        }
        if (*s) s++;
    } else
        while (*s && *s != ' ' && *s != '\t') { if (n < cap - 1) out[n++] = *s; s++; }
    out[n] = 0;
    *p = s;
    return out;
}

int netcfg_networks(char (*ssid)[33], char (*pass)[65], int max)
{
    char *txt = vfs_load(NET_NETWORKS, 0, 0), *line, *next;
    int n = 0;
    if (!txt) return 0;
    for (line = txt; line && *line && n < max; line = next) {
        char *p;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        p = trim(line);
        if (!*p || *p == '#') continue;
        if (!token(&p, ssid[n], 33)) continue;
        if (!token(&p, pass[n], 65)) pass[n][0] = 0;
        n++;
    }
    free(txt);
    return n;
}

static int quote(char *out, int cap, const char *s)
{
    int n = 0;
    if (cap < 4) return 0;
    out[n++] = '"';
    for (; *s && n < cap - 3; s++) {
        if (*s == '"' || *s == '\\') out[n++] = '\\';
        out[n++] = *s;
    }
    out[n++] = '"';
    out[n] = 0;
    return n;
}

static int write_networks(char (*ssid)[33], char (*pass)[65], int n)
{
    char *buf = malloc(4096);
    int i, len, ok;
    if (!buf) return 0;
    len = snprintf(buf, 4096, "# Saved Wi-Fi networks, tried in this order: \"name\" \"password\"\n"
                              "# The passwords are stored as plain text.\n");
    for (i = 0; i < n; i++) {
        len += quote(buf + len, 4096 - len, ssid[i]);
        buf[len++] = ' ';
        len += quote(buf + len, 4096 - len, pass[i]);
        buf[len++] = '\n';
    }
    ok = netcfg_ensure_dir() && vfs_save(NET_NETWORKS, buf, len);
    free(buf);
    return ok;
}

static char sv_ssid[NET_MAX_SAVED + 1][33];
static char sv_pass[NET_MAX_SAVED + 1][65];

int netcfg_remember(const char *ssid, const char *pass)
{
    int n = netcfg_networks(sv_ssid, sv_pass, NET_MAX_SAVED), i;
    /* the newest goes first, so it is tried first */
    for (i = 0; i < n; i++)
        if (!strcmp(sv_ssid[i], ssid)) { memmove(sv_ssid[i], sv_ssid[i + 1], (size_t)(n - i - 1) * 33);
                                         memmove(sv_pass[i], sv_pass[i + 1], (size_t)(n - i - 1) * 65); n--; break; }
    if (n == NET_MAX_SAVED) n--;
    memmove(sv_ssid[1], sv_ssid[0], (size_t)n * 33);
    memmove(sv_pass[1], sv_pass[0], (size_t)n * 65);
    snprintf(sv_ssid[0], 33, "%s", ssid);
    snprintf(sv_pass[0], 65, "%s", pass ? pass : "");
    return write_networks(sv_ssid, sv_pass, n + 1);
}

int netcfg_forget(const char *ssid)
{
    int n = netcfg_networks(sv_ssid, sv_pass, NET_MAX_SAVED), i;
    for (i = 0; i < n; i++)
        if (!strcmp(sv_ssid[i], ssid)) {
            memmove(sv_ssid[i], sv_ssid[i + 1], (size_t)(n - i - 1) * 33);
            memmove(sv_pass[i], sv_pass[i + 1], (size_t)(n - i - 1) * 65);
            return write_networks(sv_ssid, sv_pass, n - 1);
        }
    return 0;
}

int net_ensure_up(int verbose)
{
    static net_ap seen[24];
    int n, i, k, nseen, r = NET_ENOWIFI;
    if (!net_supported()) return NET_ENOTSUP;
    if (net_wifi_up()) return NET_OK;
    if (!g_net.autojoin) return NET_ENOWIFI;
    n = netcfg_networks(sv_ssid, sv_pass, NET_MAX_SAVED);
    if (!n) return NET_ENOWIFI;
    /* only try networks that are in range, in the saved order */
    nseen = net_wifi_scan(seen, 24, 6000);
    for (i = 0; i < n; i++) {
        int here = nseen <= 0;          /* scan failed: try them all */
        for (k = 0; k < nseen && !here; k++) here = !strcmp(seen[k].ssid, sv_ssid[i]);
        if (!here) continue;
        if (verbose) { con_printf("joining %s...\n", sv_ssid[i]); con_flush(); }
        r = net_wifi_join(sv_ssid[i], sv_pass[i], g_net.join_timeout * 1000);
        if (r == NET_OK) sntp_after_join(verbose);
        if (r == NET_OK || r == NET_EBREAK) return r;
        if (verbose) con_printf("  %s\n", net_strerror(r));
    }
    return r == NET_OK ? r : NET_ENOWIFI;
}

int net_lookup(const char *host, uint32_t *ip)
{
    int r;
    if ((r = net_ensure_up(1)) != NET_OK) return r;
    if (net_parse_ip(host, ip)) return NET_OK;
    return net_resolve(host, ip, g_net.timeout * 1000);
}

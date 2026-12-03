/* share.c - `share`: send a file to another PicoCalc on the same Wi-Fi.
 *
 *   share receive            wait for a file (it asks before saving it)
 *   share FILE               find PicoCalcs waiting nearby, send FILE
 *   share FILE HOST[:PORT]   send to that address
 *
 * Finding: a UDP broadcast "CALCIDE-SHARE?" on share_port (7879); a
 * receiver answers "CALCIDE-SHARE! NAME". Sending: a TCP connection to the
 * same port, the line "FILE NAME SIZE\n", the receiver's answer "OK\n" or
 * "NO\n", the bytes, then "DONE\n". Files arrive in /files/shared. */
#include <stdint.h>
#include "share.h"
#include "net.h"
#include "netcfg.h"
#include "console.h"
#include "vfs.h"
#include "hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define SHARE_DIR "/files/shared"
#define ASK  "CALCIDE-SHARE?"
#define TELL "CALCIDE-SHARE! "

static int port_of(void) { return g_net.share_port > 0 ? g_net.share_port : 7879; }

/* a line from a TCP connection */
static int recv_line(int h, char *buf, int cap, int timeout_ms)
{
    int n = 0, r;
    char c;
    uint32_t end = hal_millis() + (uint32_t)timeout_ms;
    while (n < cap - 1) {
        int left = (int)(end - hal_millis());
        if (left <= 0) return NET_ETIMEOUT;
        r = net_recv(h, &c, 1, left);
        if (r == NET_ETIMEOUT) continue;
        if (r < 0) return r;
        if (c == '\n') break;
        if (c != '\r') buf[n++] = c;
    }
    buf[n] = 0;
    return n;
}

static int send_all(int h, const void *p, int n)
{
    const char *b = (const char *)p;
    while (n > 0) {
        int r = net_send(h, b, n);
        if (r < 0) return r;
        b += r;
        n -= r;
    }
    return NET_OK;
}

/* a file name that cannot leave the folder */
static void safe_name(const char *in, char *out, int cap)
{
    int n = 0;
    for (; *in && n < cap - 1; in++)
        if (isalnum((unsigned char)*in) || *in == '.' || *in == '-' || *in == '_') out[n++] = *in;
    out[n] = 0;
    if (!n || out[0] == '.') snprintf(out, (size_t)cap, "file%u.bin", (unsigned)(hal_millis() % 10000));
}

static void progress(uint32_t got, uint32_t total)
{
    int w = 20, i, f = total ? (int)((uint64_t)got * w / total) : w;
    con_puts("\r[");
    for (i = 0; i < w; i++) con_putc(i < f ? '#' : '.');
    con_printf("] %u/%u", (unsigned)got, (unsigned)total);
    con_flush();
}

static int receive(int once)
{
    int uh, lh, h, r, got_files = 0;
    uint32_t ip, peer;
    char ipstr[16], line[160];
    if ((r = net_ensure_up(1)) != NET_OK) { con_printf("share: %s\n", net_strerror(r)); return 1; }
    if ((lh = net_listen(port_of())) < 0) { con_printf("share: cannot listen on port %d: %s\n", port_of(), net_strerror(lh)); return 1; }
    uh = net_udp_open(port_of());
    net_wifi_info(0, &ip, 0, 0);
    net_ipstr(ip, ipstr);
    con_printf("Waiting as %s (%s). On the other PicoCalc:\n  share FILE\nEsc stops.\n", g_net.hostname, ipstr);
    con_flush();
    for (;;) {
        if (uh >= 0) {                        /* someone looking for us? */
            char q[32];
            int port;
            r = net_udp_recv(uh, q, sizeof q - 1, &peer, &port, 50);
            if (r > 0) {
                q[r] = 0;
                if (!strncmp(q, ASK, strlen(ASK))) {
                    snprintf(line, sizeof line, TELL "%.40s", g_net.hostname);
                    net_udp_send(uh, peer, port, line, (int)strlen(line));
                }
            } else if (r == NET_EBREAK) break;
        }
        h = net_accept(lh, uh >= 0 ? 150 : 250, &peer);
        if (h == NET_ETIMEOUT) {
            int k = con_inkey();
            if (k == KEY_ESC || k == 'q' || k == KEY_CTRL('c')) break;
            continue;
        }
        if (h == NET_EBREAK) break;
        if (h < 0) continue;
        {
            char name[64], path[VFS_PATH], from[16], *buf;
            unsigned long size;
            uint32_t got = 0;
            vfile *f;
            int k, i;
            net_ipstr(peer, from);
            if (recv_line(h, line, sizeof line, 5000) <= 0 || sscanf(line, "FILE %63s %lu", name, &size) != 2) {
                net_close(h);
                continue;
            }
            safe_name(name, name, sizeof name);
            con_printf("\n%s wants to send %s (%lu bytes). Accept? (y/n) ", from, name, size);
            con_flush();
            do k = con_getkey(); while (k != 'y' && k != 'Y' && k != 'n' && k != 'N' && k != KEY_ESC);
            con_printf("%c\n", k == KEY_ESC ? 'n' : k);
            if (k != 'y' && k != 'Y') { send_all(h, "NO\n", 3); net_close(h); continue; }
            vfs_mkdirs(SHARE_DIR);
            snprintf(path, sizeof path, SHARE_DIR "/%s", name);
            for (i = 1; vfs_stat(path, 0, 0) && i < 100; i++) snprintf(path, sizeof path, SHARE_DIR "/%d-%s", i, name);
            if (!(f = vfs_open(path, "w")) || !(buf = (char *)malloc(1024))) {
                if (f) vfs_close(f);
                send_all(h, "NO\n", 3);
                net_close(h);
                con_printf("share: cannot write %s\n", path);
                continue;
            }
            send_all(h, "OK\n", 3);
            while (got < size) {
                int want = size - got > 1024 ? 1024 : (int)(size - got);
                r = net_recv(h, buf, want, 10000);
                if (r <= 0) break;
                vfs_write(f, buf, r);
                got += (uint32_t)r;
                progress(got, (uint32_t)size);
            }
            free(buf);
            vfs_close(f);
            con_puts("\n");
            if (got == size) {
                send_all(h, "DONE\n", 5);
                con_printf("saved %s\n", path);
                got_files++;
            } else {
                vfs_remove(path);
                con_puts("share: the transfer stopped part way\n");
            }
            net_close(h);
            if (once && got_files) break;
        }
    }
    if (uh >= 0) net_close(uh);
    net_close(lh);
    con_printf("%d file%s received\n", got_files, got_files == 1 ? "" : "s");
    return 0;
}

/* broadcast and collect the answers */
static int discover(uint32_t *ips, char (*names)[41], int max)
{
    int uh, n = 0, tries, r, port;
    uint32_t ip;
    char buf[80];
    if ((uh = net_udp_open(0)) < 0) return 0;
    for (tries = 0; tries < 3 && !n; tries++) {
        uint32_t end;
        net_udp_send(uh, 0xFFFFFFFFu, port_of(), ASK, (int)strlen(ASK));
        end = hal_millis() + 700;
        while ((int32_t)(end - hal_millis()) > 0) {
            int i, dup = 0;
            r = net_udp_recv(uh, buf, sizeof buf - 1, &ip, &port, 100);
            if (r == NET_EBREAK) { net_close(uh); return n; }
            if (r <= 0) continue;
            buf[r] = 0;
            if (strncmp(buf, TELL, strlen(TELL))) continue;
            for (i = 0; i < n; i++) if (ips[i] == ip) dup = 1;
            if (dup || n >= max) continue;
            ips[n] = ip;
            snprintf(names[n], 41, "%.40s", buf + strlen(TELL));
            n++;
        }
    }
    net_close(uh);
    return n;
}

static int send_file(const char *file, const char *host)
{
    char path[VFS_PATH], line[160], who[64];
    uint32_t ip, size = 0, sent = 0;
    int port = port_of(), h, r, isdir = 0;
    vfile *f;
    char *buf;
    if (!vfs_resolve(file, path) || !vfs_stat(path, &isdir, &size) || isdir) { con_printf("share: no such file: %s\n", file); return 1; }
    if ((r = net_ensure_up(1)) != NET_OK) { con_printf("share: %s\n", net_strerror(r)); return 1; }
    if (host) {
        char hn[64], *c;
        snprintf(hn, sizeof hn, "%.63s", host);
        if ((c = strchr(hn, ':'))) { *c = 0; port = atoi(c + 1); }
        if ((r = net_lookup(hn, &ip)) != NET_OK) { con_printf("share: %s: %s\n", hn, net_strerror(r)); return 1; }
        snprintf(who, sizeof who, "%s", hn);
    } else {
        uint32_t ips[9];
        char names[9][41];
        int n, k = 0;
        con_puts("looking for PicoCalcs waiting with 'share receive'...\n");
        con_flush();
        n = discover(ips, names, 9);
        if (!n) { con_puts("share: none found. Is 'share receive' running there, on the same Wi-Fi?\n"); return 1; }
        if (n > 1) {
            int i;
            for (i = 0; i < n; i++) { char a[16]; net_ipstr(ips[i], a); con_printf("  %d  %s (%s)\n", i + 1, names[i], a); }
            con_printf("send to which? (1-%d) ", n);
            con_flush();
            k = con_getkey() - '1';
            con_puts("\n");
            if (k < 0 || k >= n) return 1;
        }
        ip = ips[k];
        snprintf(who, sizeof who, "%.40s", names[k]);
    }
    if ((h = net_connect(ip, port, g_net.timeout * 1000)) < 0) { con_printf("share: cannot reach %s: %s\n", who, net_strerror(h)); return 1; }
    snprintf(line, sizeof line, "FILE %.60s %u\n", vfs_basename(path), (unsigned)size);
    send_all(h, line, (int)strlen(line));
    con_printf("waiting for %s to accept %s...\n", who, vfs_basename(path));
    con_flush();
    r = recv_line(h, line, sizeof line, 60000);
    if (r <= 0 || strcmp(line, "OK")) {
        net_close(h);
        con_printf(r == NET_ETIMEOUT ? "share: no answer\n" : "share: %s said no\n", who);
        return 1;
    }
    if (!(f = vfs_open(path, "r")) || !(buf = (char *)malloc(1024))) { if (f) vfs_close(f); net_close(h); return 1; }
    while ((r = vfs_read(f, buf, 1024)) > 0) {
        if (send_all(h, buf, r) != NET_OK) break;
        sent += (uint32_t)r;
        progress(sent, size);
    }
    free(buf);
    vfs_close(f);
    con_puts("\n");
    r = recv_line(h, line, sizeof line, 15000);
    net_close(h);
    if (r > 0 && !strcmp(line, "DONE")) { con_printf("sent %s to %s\n", vfs_basename(path), who); return 0; }
    con_puts("share: the transfer did not finish\n");
    return 1;
}

int c_share(int argc, char **argv)
{
    if (!net_supported()) { con_printf("share: %s\n", net_strerror(NET_ENOTSUP)); return 1; }
    if (argc == 2 && (!strcmp(argv[1], "receive") || !strcmp(argv[1], "get"))) return receive(0);
    if (argc == 3 && (!strcmp(argv[1], "receive") || !strcmp(argv[1], "get")) && !strcmp(argv[2], "1")) return receive(1);
    if (argc == 2 || argc == 3) return send_file(argv[1], argc == 3 ? argv[2] : 0);
    con_puts("usage: share receive | share FILE [HOST[:PORT]]\n"
             "  send a file to another PicoCalc on the same Wi-Fi; it arrives in " SHARE_DIR "\n");
    return 1;
}

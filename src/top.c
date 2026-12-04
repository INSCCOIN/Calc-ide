/* top.c - `top`: a simple task manager in the style of btop.
 *
 * CalcIDE runs one thing at a time on one core, so the "tasks" are the
 * shell, top itself, the services (SD card, page file, Wi-Fi) and the
 * scheduled commands (cron). CPU use is the share of time not spent
 * waiting (hal_idle_ms). Up/Down choose a row; on a cron job, R runs it
 * and K removes it. Esc or q quits. */
#include "top.h"
#include "cron.h"
#include "console.h"
#include "config.h"
#include "hal.h"
#include "vfs.h"
#include "pf.h"
#include "net.h"
#include "shell.h"
#include "wallclock.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HIST 64

static unsigned char cpu_hist[HIST];
static int nhist;

/* a bar of width w, filled to pct, in colour c */
static void meter(int w, int pct, int c)
{
    int i, full = pct * w / 100;
    if (pct < 0) pct = 0;
    con_set_color(8, 0);
    con_putc('[');
    for (i = 0; i < w; i++) {
        con_set_color(i < full ? c : 8, 0);
        con_putc(i < full ? (char)0xDB : (char)0xB0);
    }
    con_set_color(8, 0);
    con_putc(']');
    con_set_color(7, 0);
}

static int level_color(int pct) { return pct >= 85 ? 9 : pct >= 60 ? 11 : 10; }

static void line_end(void) { con_clear_eol(); con_putc('\n'); }

typedef struct { char name[14], state[10], info[64]; int job; } Row;

static int rows_build(Row *r, int max)
{
    int n = 0, i, runs, rc;
    int32_t nx;
    char cmd[100];
    char ssid[33];
    uint32_t ip;
    int rssi;
    snprintf(r[n].name, 14, "shell"); snprintf(r[n].state, 10, "waiting");
    snprintf(r[n].info, 64, "%.60s", vfs_cwd); r[n++].job = -1;
    snprintf(r[n].name, 14, "top"); snprintf(r[n].state, 10, "running");
    snprintf(r[n].info, 64, "this screen, every 1 s"); r[n++].job = -1;
    snprintf(r[n].name, 14, "sd card"); snprintf(r[n].state, 10, vfs_mounted() ? "mounted" : "none");
    snprintf(r[n].info, 64, "%s", vfs_mounted() ? vfs_fstype() : "no card"); r[n++].job = -1;
    snprintf(r[n].name, 14, "page file"); snprintf(r[n].state, 10, pf_available() ? "ready" : "off");
    snprintf(r[n].info, 64, "%d objects", pf_available() ? pf_count() : 0); r[n++].job = -1;
    if (net_supported()) {
        int up = net_wifi_info(ssid, &ip, 0, &rssi);
        snprintf(r[n].name, 14, "wifi"); snprintf(r[n].state, 10, up ? "up" : "down");
        if (up) { char a[16]; net_ipstr(ip, a); snprintf(r[n].info, 64, "%s %d dBm %s", ssid, rssi, a); }
        else snprintf(r[n].info, 64, "not connected");
        r[n++].job = -1;
    }
    for (i = 0; n < max && cron_info(i, cmd, sizeof cmd, &nx, &runs, &rc); i++) {
        snprintf(r[n].name, 14, "cron #%d", i + 1);
        snprintf(r[n].state, 10, "sleeping");
        if (nx == -2) snprintf(r[n].info, 64, "event: %.50s", cmd);
        else if (nx < 0) snprintf(r[n].info, 64, "%.50s (no clock)", cmd);
        else if (nx < 120) snprintf(r[n].info, 64, "%ds: %.50s", (int)nx, cmd);
        else if (nx < 7200) snprintf(r[n].info, 64, "%dm: %.50s", (int)(nx / 60), cmd);
        else snprintf(r[n].info, 64, "%dh: %.50s", (int)(nx / 3600), cmd);
        r[n++].job = i;
    }
    return n;
}

static void draw(int sel, int cpu, const char *msg)
{
    int cols = con_cols(), bw = cols >= 64 ? 30 : 16, i, n, ch = 0, bat;
    uint32_t s = hal_millis() / 1000, tot, fr;
    size_t rt = hal_ram_total(), rf = hal_ram_free();
    char t[32];
    Row rows[24];
    con_gotoxy(0, 0);
    con_set_color(0, 10);
    t[0] = 0;
    if (wc_now()) { wc_tm tm; wc_local(wc_now(), &tm); snprintf(t, sizeof t, "%02d:%02d:%02d", tm.hour, tm.min, tm.sec); }
    {
        char head[96];
        if (cols >= 64)
            snprintf(head, sizeof head, " top  CalcIDE %s   up %u:%02u:%02u   %s", CALCIDE_VERSION,
                     (unsigned)(s / 3600), (unsigned)(s / 60 % 60), (unsigned)(s % 60), t);
        else
            snprintf(head, sizeof head, " top   up %u:%02u:%02u   %s",
                     (unsigned)(s / 3600), (unsigned)(s / 60 % 60), (unsigned)(s % 60), t);
        con_printf("%-*.*s", cols - 1, cols - 1, head);
    }
    con_set_color(7, 0);
    line_end();

    con_set_color(14, 0); con_puts("CPU "); meter(bw, cpu, level_color(cpu));
    con_printf(" %3d%% %dMHz", cpu, hal_cpu_khz() / 1000);
    line_end();
    con_puts("    ");
    for (i = 0; i < bw + 2; i++) {          /* the last minute or so */
        int k = nhist - (bw + 2) + i, v = k >= 0 ? cpu_hist[k % HIST] : 0;
        static const unsigned char lv[] = {' ', '.', 0xB0, 0xB1, 0xB2, 0xDB};
        con_set_color(level_color(v), 0);
        con_putc((char)lv[k >= 0 ? (v + 19) / 20 : 0]);
    }
    con_set_color(7, 0);
    con_printf(" %.1fC", (double)hal_temp_c());
    line_end();

    {
        int pct = rt ? (int)((rt - rf) * 100 / rt) : 0;
        con_set_color(14, 0); con_puts("RAM "); meter(bw, pct, level_color(pct));
        con_printf(" %u/%uK", (unsigned)((rt - rf) / 1024), (unsigned)(rt / 1024));
        line_end();
    }
    if (vfs_mounted() && vfs_space(&tot, &fr) && tot) {
        int pct = (int)((uint64_t)(tot - fr) * 100 / tot);
        con_set_color(14, 0); con_puts("SD  "); meter(bw, pct, level_color(pct));
        con_printf(" %uM free", (unsigned)(fr / 1024));
        line_end();
    }
    if (pf_available()) {
        int pct = 100 - pf_free_pages() * 100 / 192;
        con_set_color(14, 0); con_puts("PF  "); meter(bw, pct, level_color(pct));
        con_printf(" %dK free", pf_free_pages() * 4);
        line_end();
    }
    bat = hal_battery(&ch);
    if (bat >= 0) {
        con_set_color(14, 0); con_puts("BAT "); meter(bw, bat, bat < 20 ? 9 : bat < 50 ? 11 : 10);
        con_printf(" %d%%%s", bat, ch ? " charging" : "");
        line_end();
    }
    line_end();

    n = rows_build(rows, 24);
    if (sel >= n) sel = n - 1;
    con_set_color(0, 7);
    con_printf(" %-10s %-8s %-*.*s", "TASK", "STATE", cols - 23, cols - 23, "INFO");
    con_set_color(7, 0);
    line_end();
    for (i = 0; i < n && con_y() < con_rows() - 2; i++) {
        int on = i == sel;
        con_set_color(on ? 15 : 7, on ? 1 : 0);
        con_printf(" %-10s ", rows[i].name);
        con_set_color(on ? 14 : (!strcmp(rows[i].state, "down") || !strcmp(rows[i].state, "none") || !strcmp(rows[i].state, "off")) ? 9 : 10, on ? 1 : 0);
        con_printf("%-8s ", rows[i].state);
        con_set_color(on ? 15 : 7, on ? 1 : 0);
        con_printf("%-*.*s", cols - 22, cols - 22, rows[i].info);
        con_set_color(7, 0);
        line_end();
    }
    while (con_y() < con_rows() - 1) line_end();
    con_gotoxy(0, con_rows() - 1);
    con_set_color(0, 7);
    if (msg && *msg) con_printf(" %-*.*s", cols - 2, cols - 2, msg);
    else con_printf(" %-*.*s", cols - 2, cols - 2,
                    sel >= 0 && sel < n && rows[sel].job >= 0 ? "R run K remove C cron Esc quit"
                                                              : "Up/Down choose  C cron  Esc quit");
    con_default_color();
    con_flush();
}

int c_top(int argc, char **argv)
{
    int sel = 0, k, cpu = 0, cur = con_cursor_on();
    uint32_t t0 = hal_millis(), i0 = hal_idle_ms, last = 0;
    char msg[64] = "";
    (void)argc; (void)argv;
    con_cursor(0);
    con_clear();
    for (;;) {
        uint32_t now = hal_millis();
        if (!last || now - last >= 1000) {
            uint32_t dt = now - t0, di = hal_idle_ms - i0;
            if (last) {
                cpu = dt ? 100 - (int)((di > dt ? dt : di) * 100 / dt) : 0;
                cpu_hist[nhist++ % HIST] = (unsigned char)cpu;
            }
            t0 = now; i0 = hal_idle_ms; last = now;
            draw(sel, cpu, msg);
            msg[0] = 0;
        }
        k = con_inkey();
        if (k < 0) { hal_sleep_ms(30); continue; }
        if (k == KEY_ESC || k == 'q' || k == 'Q') break;
        if (k == 'c' || k == 'C') { cron_ui(); con_clear(); last = 0; continue; }
        if (k == KEY_UP && sel > 0) sel--;
        else if (k == KEY_DOWN) sel++;
        else if (k == 'r' || k == 'R' || k == 'k' || k == 'K') {
            Row rows[24];
            int n = rows_build(rows, 24);
            if (sel < n && rows[sel].job >= 0) {
                char a[12], *av[3] = {"cron", (char *)(k == 'r' || k == 'R' ? "run" : "remove"), a};
                snprintf(a, sizeof a, "%d", rows[sel].job + 1);
                con_clear();
                {
                    int m = con_mirror(0);
                    c_cron(3, av);
                    con_mirror(m);
                }
                snprintf(msg, sizeof msg, k == 'r' || k == 'R' ? "ran cron #%s" : "removed cron #%s", a);
                con_clear();
            }
        }
        {   /* keep the selection on the list */
            Row rows[24];
            int n = rows_build(rows, 24);
            if (sel >= n) sel = n - 1;
        }
        draw(sel, cpu, msg);
    }
    con_cursor(cur);
    con_default_color();
    con_clear();
    return 0;
}

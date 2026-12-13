/* cron.c - scheduled commands (see cron.h).
 *
 *   every N[s|m|h] [DAYS] COMMAND   every N seconds, minutes or hours, counted
 *                                   from power-on (at least 10 s)
 *   at HH:MM [DAYS] COMMAND         at that local time (needs the clock)
 *   on boot COMMAND                 once, after power-on
 *   on wifi COMMAND                 each time Wi-Fi connects
 *   on fail WORD COMMAND            when a job whose command starts with
 *                                   WORD fails (e.g. on fail backup.sh notify ...)
 *
 * DAYS: mon-fri, sat,sun, mon,wed,fri, weekdays, weekends (default: every day).
 * Each run's output goes to the screen and to /bin/settings/cron.log.
 * Lines starting with # are comments. */
#include "cron.h"
#include "shell.h"
#include "console.h"
#include "config.h"
#include "vfs.h"
#include "hal.h"
#include "net.h"
#include "wallclock.h"
#include "lineedit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

enum { K_EVERY, K_AT, K_BOOT, K_WIFI, K_FAIL };

typedef struct {
    int kind;
    int every;              /* seconds */
    int hh, mm;             /* at */
    int days;               /* bit 0 = Sunday ... bit 6 = Saturday; 0 = every day */
    char match[24];         /* on fail */
    char cmd[100];
    uint32_t next_ms;       /* every: when it runs next */
    int last_day;           /* at: the day it last ran (yday + year*400) */
    int pending;            /* an event job that should run */
    int runs, last_rc;
} Job;

static Job jobs[CRON_MAX];
static int njobs, loaded, running, boot_done, wifi_was;
static uint32_t last_check;
static const char *DAY[7] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"};

static int day_index(const char *s)
{
    int i;
    for (i = 0; i < 7; i++) if (!strncasecmp(s, DAY[i], 3)) return i;
    return -1;
}

/* "mon-fri", "sat,sun", "weekdays" ... -> a mask, or -1 if it is not a day list */
static int parse_days(const char *t, int len)
{
    char w[40];
    int mask = 0;
    char *p, *q;
    if (len <= 0 || len >= (int)sizeof w) return -1;
    memcpy(w, t, (size_t)len);
    w[len] = 0;
    if (!strcasecmp(w, "weekdays")) return 0x3E;
    if (!strcasecmp(w, "weekends")) return 0x41;
    if (!strcasecmp(w, "daily")) return 0x7F;
    for (p = w; p && *p; p = q) {
        int a, b;
        q = strchr(p, ',');
        if (q) *q++ = 0;
        a = day_index(p);
        if (a < 0 || (p[3] && p[3] != '-')) return -1;
        if (p[3] == '-') {
            b = day_index(p + 4);
            if (b < 0 || p[7]) return -1;
        } else b = a;
        for (;;) { mask |= 1 << a; if (a == b) break; a = (a + 1) % 7; }
    }
    return mask == 0x7F ? 0 : mask;
}

static void days_str(int m, char *out, int cap)
{
    int i, n = 0;
    out[0] = 0;
    if (!m || m == 0x7F) return;
    if (m == 0x3E) { snprintf(out, (size_t)cap, " mon-fri"); return; }
    if (m == 0x41) { snprintf(out, (size_t)cap, " sat,sun"); return; }
    for (i = 0; i < 7; i++) if (m & (1 << i)) n += snprintf(out + n, (size_t)(cap - n), "%s%s", n ? "," : " ", DAY[i]);
}

/* the word after the schedule: a day list? then skip it */
static char *take_days(char *e, Job *j)
{
    char *w = e;
    int m;
    while (isspace((unsigned char)*w)) w++;
    { char *x = w; while (*x && !isspace((unsigned char)*x)) x++;
      m = parse_days(w, (int)(x - w));
      if (m >= 0) { j->days = m; return x; } }
    return e;
}

static int parse(char *line, Job *j)
{
    char *p = line, *e;
    memset(j, 0, sizeof *j);
    j->last_rc = -1;
    while (isspace((unsigned char)*p)) p++;
    if (!*p || *p == '#') return 0;
    if (!strncasecmp(p, "every ", 6)) {
        long n = strtol(p + 6, &e, 10);
        int mul = 60;
        if (*e == 's' || *e == 'S') mul = 1;
        else if (*e == 'h' || *e == 'H') mul = 3600;
        else if (*e == 'm' || *e == 'M') mul = 60;
        else if (!isspace((unsigned char)*e)) return 0;
        if (n <= 0 || n * mul > 7 * 24 * 3600) return 0;
        j->kind = K_EVERY;
        j->every = (int)n * mul;
        if (j->every < 10) j->every = 10;
        while (*e && !isspace((unsigned char)*e)) e++;
        e = take_days(e, j);
    } else if (!strncasecmp(p, "at ", 3)) {
        if (sscanf(p + 3, "%d:%d", &j->hh, &j->mm) != 2 || j->hh < 0 || j->hh > 23 || j->mm < 0 || j->mm > 59) return 0;
        j->kind = K_AT;
        e = p + 3;
        while (isspace((unsigned char)*e)) e++;
        while (*e && !isspace((unsigned char)*e)) e++;
        e = take_days(e, j);
    } else if (!strncasecmp(p, "on boot ", 8)) { j->kind = K_BOOT; e = p + 8; }
    else if (!strncasecmp(p, "on wifi ", 8)) { j->kind = K_WIFI; e = p + 8; }
    else if (!strncasecmp(p, "on fail ", 8)) {
        int n = 0;
        j->kind = K_FAIL;
        e = p + 8;
        while (isspace((unsigned char)*e)) e++;
        while (*e && !isspace((unsigned char)*e) && n < (int)sizeof j->match - 1) j->match[n++] = *e++;
        j->match[n] = 0;
        if (!n) return 0;
        while (*e && !isspace((unsigned char)*e)) e++;
    } else return 0;
    while (isspace((unsigned char)*e)) e++;
    if (!*e) return 0;
    snprintf(j->cmd, sizeof j->cmd, "%s", e);
    for (e = j->cmd + strlen(j->cmd); e > j->cmd && isspace((unsigned char)e[-1]); ) *--e = 0;
    return 1;
}

void cron_load(void)
{
    char *t, *line, *next;
    uint32_t now = hal_millis();
    njobs = 0;
    loaded = 1;
    if (!vfs_mounted() || !(t = vfs_load(CRON_FILE, 0, 0))) return;
    for (line = t; line && *line && njobs < CRON_MAX; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (parse(line, &jobs[njobs])) {
            jobs[njobs].next_ms = now + (uint32_t)jobs[njobs].every * 1000u;
            if (jobs[njobs].kind == K_BOOT && !boot_done) jobs[njobs].pending = 1;
            njobs++;
        }
    }
    boot_done = 1;
    free(t);
}

static int today(const wc_tm *t) { return t->year * 400 + t->yday; }

static int day_ok(const Job *j, const wc_tm *t)
{
    if (!j->days) return 1;
    return t && (j->days & (1 << t->wday));
}

static int job_due(Job *j, uint32_t ms, const wc_tm *t)
{
    if (j->kind == K_EVERY) return (int32_t)(ms - j->next_ms) >= 0 && day_ok(j, t);
    if (j->kind == K_AT) return t && t->hour == j->hh && t->min == j->mm && j->last_day != today(t) && day_ok(j, t);
    return j->pending;
}

static void wifi_check(void)
{
    int up, i;
    if (!net_supported()) return;
    up = net_wifi_up();
    if (up && !wifi_was) for (i = 0; i < njobs; i++) if (jobs[i].kind == K_WIFI) jobs[i].pending = 1;
    wifi_was = up;
}

int cron_due(void)
{
    uint32_t ms = hal_millis();
    int i, have_t = 0;
    wc_tm t;
    if (running || !njobs || ms - last_check < 1000) return 0;
    last_check = ms;
    wifi_check();
    if (wc_now()) { wc_local(wc_now(), &t); have_t = 1; }
    for (i = 0; i < njobs; i++) if (job_due(&jobs[i], ms, have_t ? &t : 0)) return 1;
    return 0;
}

/* --- the log ------------------------------------------------------- */

static void log_add(const char *cmd, int rc, const char *out, int n)
{
    vfile *f;
    char h[160], ts[24] = "no clock";
    int32_t sz = 0;
    if (wc_now()) { wc_tm t; wc_local(wc_now(), &t); snprintf(ts, sizeof ts, "%04d-%02d-%02d %02d:%02d", t.year, t.mon, t.day, t.hour, t.min); }
    if ((f = vfs_open(CRON_LOG, "r"))) { sz = vfs_size(f); vfs_close(f); }
    if (sz > 24 * 1024) {                         /* keep the newest half */
        int len;
        char *all = vfs_load(CRON_LOG, &len, 0);
        if (all) {
            char *cut = strstr(all + len / 2, "\n== ");
            if (cut) vfs_save(CRON_LOG, cut + 1, (int)strlen(cut + 1));
            free(all);
        }
    }
    vfs_mkdirs(CONF_DIR);
    if (!(f = vfs_open(CRON_LOG, "a"))) return;
    snprintf(h, sizeof h, "== %s %s %.100s\n", ts, rc ? "FAILED" : "ok", cmd);
    vfs_write(f, h, (int)strlen(h));
    if (n > 1024) { out += n - 1024; n = 1024; }
    if (n) { vfs_write(f, out, n); if (out[n - 1] != '\n') vfs_write(f, "\n", 1); }
    vfs_close(f);
}

/* runs a job: output to the screen and the log; a failure wakes "on fail" jobs */
static int run_job(int i)
{
    Job *j = &jobs[i];
    char cmd[sizeof j->cmd];
    vfile *tmp, *old;
    char *out = 0;
    int rc, n = 0;
    snprintf(cmd, sizeof cmd, "%s", j->cmd);        /* the job may change the list */
    con_set_fg(8);
    con_printf("[cron] %s\n", cmd);
    con_default_color();
    vfs_mkdirs(CONF_DIR);
    tmp = vfs_open(CRON_LOG ".tmp", "w");
    old = tmp ? con_redirect_out(tmp) : 0;
    rc = shell_exec(cmd);
    if (tmp) {
        con_redirect_out(old);
        vfs_close(tmp);
        out = vfs_load(CRON_LOG ".tmp", &n, 0);
        vfs_remove(CRON_LOG ".tmp");
        if (out && n) con_puts(out);
    }
    if (i < njobs && !strcmp(jobs[i].cmd, cmd)) { jobs[i].last_rc = rc; jobs[i].runs++; }
    log_add(cmd, rc, out ? out : "", out ? n : 0);
    free(out);
    con_flush();
    if (rc) {
        int k;
        for (k = 0; k < njobs; k++) {
            size_t l = strlen(jobs[k].match);
            if (jobs[k].kind == K_FAIL && j->kind != K_FAIL && l && !strncmp(cmd, jobs[k].match, l)
                && (!cmd[l] || isspace((unsigned char)cmd[l]))) jobs[k].pending = 1;
        }
    }
    return rc;
}

void cron_run_due(void)
{
    uint32_t ms = hal_millis();
    int i, have_t = 0, pass;
    wc_tm t;
    if (running) return;
    running = 1;
    if (wc_now()) { wc_local(wc_now(), &t); have_t = 1; }
    for (pass = 0; pass < 2; pass++)                /* the second pass: on fail jobs */
        for (i = 0; i < njobs; i++) {
            Job *j = &jobs[i];
            if (!job_due(j, ms, have_t ? &t : 0)) continue;
            if (j->kind == K_EVERY) j->next_ms = ms + (uint32_t)j->every * 1000u;
            else if (j->kind == K_AT) j->last_day = today(&t);
            else j->pending = 0;
            run_job(i);
        }
    running = 0;
}

int cron_info(int i, char *cmd, int cap, int32_t *next, int *runs, int *last_rc)
{
    Job *j;
    if (!loaded) cron_load();
    if (i < 0 || i >= njobs) return 0;
    j = &jobs[i];
    if (cmd) snprintf(cmd, (size_t)cap, "%s", j->cmd);
    if (next) {
        if (j->kind == K_EVERY) *next = (int32_t)(j->next_ms - hal_millis()) / 1000;
        else if (j->kind != K_AT) *next = -2;
        else if (!wc_now()) *next = -1;
        else {
            wc_tm t;
            int32_t d;
            int k;
            wc_local(wc_now(), &t);
            d = (j->hh * 3600 + j->mm * 60) - (t.hour * 3600 + t.min * 60 + t.sec);
            if (d < 0) d += 24 * 3600;
            for (k = 0; k < 7 && j->days && !(j->days & (1 << ((t.wday + (d + t.hour * 3600 + t.min * 60 + t.sec) / 86400) % 7))); k++)
                d += 24 * 3600;
            *next = d;
        }
    }
    if (runs) *runs = j->runs;
    if (last_rc) *last_rc = j->last_rc;
    return 1;
}

static void when(const Job *j, char *out, int cap)
{
    char d[40];
    days_str(j->days, d, sizeof d);
    if (j->kind == K_BOOT) snprintf(out, (size_t)cap, "on boot");
    else if (j->kind == K_WIFI) snprintf(out, (size_t)cap, "on wifi");
    else if (j->kind == K_FAIL) snprintf(out, (size_t)cap, "on fail %s", j->match);
    else if (j->kind == K_AT) snprintf(out, (size_t)cap, "at %02d:%02d%s", j->hh, j->mm, d);
    else if (j->every % 3600 == 0) snprintf(out, (size_t)cap, "every %dh%s", j->every / 3600, d);
    else if (j->every % 60 == 0) snprintf(out, (size_t)cap, "every %dm%s", j->every / 60, d);
    else snprintf(out, (size_t)cap, "every %ds%s", j->every, d);
}

void cron_when(int i, char *out, int cap)
{
    if (i < 0 || i >= njobs) { out[0] = 0; return; }
    when(&jobs[i], out, cap);
}

static int save(void)
{
    char buf[CRON_MAX * 160 + 300], w[48];
    int i, n;
    n = snprintf(buf, sizeof buf, "# CalcIDE scheduled commands (cron): every N[s|m|h] [DAYS] CMD, at HH:MM [DAYS] CMD,\n"
                                  "# on boot CMD, on wifi CMD, on fail WORD CMD.  DAYS: mon-fri, sat,sun, mon,wed ...\n");
    for (i = 0; i < njobs; i++) {
        when(&jobs[i], w, sizeof w);
        n += snprintf(buf + n, sizeof buf - (size_t)n, "%s %s\n", w, jobs[i].cmd);
    }
    vfs_mkdirs(CONF_DIR);
    return vfs_save(CRON_FILE, buf, n);
}

static void show_next(int32_t s)
{
    if (s == -2) con_puts("  waits for its event");
    else if (s < 0) con_puts("  (clock not set)");
    else if (s < 120) con_printf("  in %ds", (int)s);
    else if (s < 7200) con_printf("  in %dm", (int)(s / 60));
    else if (s < 48 * 3600) con_printf("  in %dh%02dm", (int)(s / 3600), (int)(s / 60 % 60));
    else con_printf("  in %dd%02dh", (int)(s / 86400), (int)(s / 3600 % 24));
}

/* job k's log entries, newest first, into a malloc'd text (or 0) */
static char *job_log(const char *cmd)
{
    int len, n = 0, cap;
    char *all = vfs_load(CRON_LOG, &len, 0), *out, *p, *ends[256];
    int cnt = 0, i;
    if (!all) return 0;
    cap = len + 64;
    if (!(out = (char *)malloc((size_t)cap))) { free(all); return 0; }
    for (p = all; p && *p && cnt < 256; ) {      /* the entries for this command */
        char *nl = strchr(p, '\n');
        if (!strncmp(p, "== ", 3) && nl) {
            char *c = p + 3;
            int sp = 0;
            while (c < nl && sp < 3) { if (*c == ' ') sp++; c++; }
            if ((int)(nl - c) == (int)strlen(cmd) && !strncmp(c, cmd, strlen(cmd))) ends[cnt++] = p;
        }
        p = nl ? nl + 1 : 0;
    }
    for (i = cnt - 1; i >= 0; i--) {
        char *e = strstr(ends[i] + 3, "\n== ");
        int l = e ? (int)(e + 1 - ends[i]) : (int)strlen(ends[i]);
        if (n + l >= cap) break;
        memcpy(out + n, ends[i] + 3, (size_t)(l - 3));   /* without the "== " */
        n += l - 3;
    }
    out[n] = 0;
    free(all);
    return out;
}

/* shows a job's log with more */
static void show_log(const char *cmd)
{
    char *t = job_log(cmd);
    con_default_color();
    con_clear();
    con_cursor(1);
    if (!t || !*t) con_printf("no runs logged for: %s\n", cmd);
    else {
        vfs_save(CRON_LOG ".view", t, (int)strlen(t));
        shell_exec("more " CRON_LOG ".view");
        vfs_remove(CRON_LOG ".view");
    }
    free(t);
    con_cursor(0);
    con_puts("\n-- press any key --");
    con_getkey();
    con_clear();
}

/* ------------------------------------------------------------------ */
/* cron edit: the scheduled commands on one screen                     */
/* ------------------------------------------------------------------ */

static void ui_bar(int y, const char *text, int fg, int bg)
{
    con_gotoxy(0, y);
    con_set_color(fg, bg);
    con_printf(" %-*.*s", con_cols() - 2, con_cols() - 2, text);
    con_set_color(7, 0);
}

/* asks for a line at the bottom; 1 if Enter */
static int ui_ask(const char *label, char *buf, int cap)
{
    int r, rows = con_rows();
    ui_bar(rows - 1, "Enter keeps it, Esc cancels", 0, 11);
    con_gotoxy(0, rows - 3);
    con_set_color(15, 0);
    con_printf(" %-*.*s", con_cols() - 2, con_cols() - 2, label);
    con_gotoxy(0, rows - 2);
    con_printf("%*s", con_cols() - 1, "");
    con_gotoxy(1, rows - 2);
    con_set_color(14, 1);
    con_cursor(1);
    le_keep_text = 1;
    r = le_readline(buf, cap, "", 0);
    con_cursor(0);
    con_set_color(7, 0);
    return r >= 0;
}

/* edit job k (or a new one when k == njobs); 1 if it changed */
static int ui_edit(int k, char *msg)
{
    char sched[48], cmd[sizeof jobs[0].cmd], line[160];
    Job j;
    if (k < njobs) { when(&jobs[k], sched, sizeof sched); snprintf(cmd, sizeof cmd, "%s", jobs[k].cmd); }
    else { if (njobs >= CRON_MAX) { snprintf(msg, 60, "at most %d commands", CRON_MAX); return 0; }
           snprintf(sched, sizeof sched, "every 1h"); cmd[0] = 0; }
    if (!ui_ask("When: every N[s|m|h] [mon-fri], at HH:MM [sat,sun], on boot, on wifi, on fail WORD", sched, sizeof sched)) return 0;
    if (!ui_ask("Command (a shell command or script)", cmd, sizeof cmd) || !cmd[0]) return 0;
    snprintf(line, sizeof line, "%s %s", sched, cmd);
    if (!parse(line, &j)) { snprintf(msg, 60, "not a schedule: %.40s", sched); return 0; }
    j.next_ms = hal_millis() + (uint32_t)j.every * 1000u;
    if (k < njobs) { j.runs = jobs[k].runs; j.last_rc = jobs[k].last_rc; jobs[k] = j; }
    else jobs[njobs++] = j;
    snprintf(msg, 60, save() ? "saved" : "could not save " CRON_FILE);
    return 1;
}

static void ui_draw(int sel, const char *msg)
{
    int i, cols = con_cols(), rows = con_rows(), wide = cols >= 64;
    char w[48], nx[16];
    ui_bar(0, "CRON  scheduled commands", 0, 10);
    con_gotoxy(0, 1);
    con_clear_eol();
    con_gotoxy(0, 2);
    con_set_color(0, 7);
    if (wide) con_printf(" %-2s %-10s %-8s %-5s %-*s", "#", "WHEN", "NEXT", "RUNS", cols - 32, "COMMAND");
    else con_printf(" %-2s %-10s %-7s %-*s", "#", "WHEN", "NEXT", cols - 25, "COMMAND");
    for (i = 0; i < rows - 7; i++) {
        con_gotoxy(0, 3 + i);
        con_set_color(7, 0);
        if (i >= njobs) { con_clear_eol(); continue; }
        {
            int32_t n;
            int on = i == sel;
            when(&jobs[i], w, sizeof w);
            cron_info(i, 0, 0, &n, 0, 0);
            if (n == -2) snprintf(nx, sizeof nx, "event");
            else if (n < 0) snprintf(nx, sizeof nx, "no clock");
            else if (n >= 48 * 3600) snprintf(nx, sizeof nx, "%dd", (int)(n / 86400));
            else if (n < 120) snprintf(nx, sizeof nx, "%ds", (int)n);
            else if (n < 7200) snprintf(nx, sizeof nx, "%dm", (int)(n / 60));
            else snprintf(nx, sizeof nx, "%dh%02dm", (int)(n / 3600), (int)(n / 60 % 60));
            con_set_color(on ? 15 : 7, on ? 1 : 0);
            con_printf(" %-2d %-10.10s ", i + 1, w);
            con_set_color(on ? 14 : 8, on ? 1 : 0);
            con_printf(wide ? "%-8s " : "%-7s ", nx);
            if (wide) {
                con_set_color(on ? 14 : (jobs[i].runs && jobs[i].last_rc ? 9 : 10), on ? 1 : 0);
                con_printf("%-5d ", jobs[i].runs);
            }
            con_set_color(on ? 15 : 7, on ? 1 : 0);
            con_printf("%-*.*s", cols - (wide ? 32 : 25), cols - (wide ? 32 : 25), jobs[i].cmd);
            con_set_color(7, 0);
        }
    }
    if (!njobs) { con_gotoxy(1, 4); con_set_color(8, 0); con_puts("No scheduled commands. A adds one."); }
    con_set_color(8, 0);
    con_gotoxy(0, rows - 3);
    if (njobs && sel < njobs)
        { char ln[96]; when(&jobs[sel], w, sizeof w);
          snprintf(ln, sizeof ln, "%s - %s", w, jobs[sel].runs ? (jobs[sel].last_rc ? "last run failed" : "last run ok") : "not run yet");
          con_printf(" %-*.*s", cols - 2, cols - 2, ln); }
    else con_clear_eol();
    con_gotoxy(0, rows - 2);
    con_set_color(msg && *msg ? 11 : 8, 0);
    con_printf(" %-*.*s", cols - 2, cols - 2, msg && *msg ? msg : "they run while the shell prompt waits");
    ui_bar(rows - 1, wide ? "A add  Enter edit  D delete  R run now  L log  Esc quit" : "A add Enter edit D del R run L log", 0, 7);
    con_default_color();
    con_flush();
}

int cron_ui(void)
{
    int sel = 0, k, cur = con_cursor_on();
    uint32_t last = 0;
    char msg[64] = "";
    if (!loaded) cron_load();
    con_cursor(0);
    con_clear();
    for (;;) {
        if (sel >= njobs) sel = njobs ? njobs - 1 : 0;
        ui_draw(sel, msg);
        msg[0] = 0;
        last = hal_millis();
        while ((k = con_inkey()) < 0) {
            hal_sleep_ms(30);
            if (hal_millis() - last >= 1000) { ui_draw(sel, msg); last = hal_millis(); }   /* the NEXT column */
        }
        if (k == KEY_ESC || k == 'q' || k == 'Q') break;
        if (k == KEY_UP && sel > 0) sel--;
        else if (k == KEY_DOWN && sel + 1 < njobs) sel++;
        else if (k == 'a' || k == 'A' || k == KEY_INS) { if (ui_edit(njobs, msg)) sel = njobs - 1; con_clear(); }
        else if ((k == '\n' || k == '\r' || k == 'e' || k == 'E') && njobs) { ui_edit(sel, msg); con_clear(); }
        else if ((k == 'd' || k == 'D' || k == KEY_DEL) && njobs) {
            ui_bar(con_rows() - 1, "Delete this command? (y/n)", 15, 4);
            con_flush();
            k = con_getkey();
            if (k == 'y' || k == 'Y') {
                memmove(&jobs[sel], &jobs[sel + 1], (size_t)(njobs - sel - 1) * sizeof jobs[0]);
                njobs--;
                snprintf(msg, sizeof msg, save() ? "deleted" : "could not save");
            }
        } else if ((k == 'r' || k == 'R') && njobs) {
            con_default_color();
            con_clear();
            con_cursor(1);
            run_job(sel);
            con_cursor(0);
            con_default_color();
            con_puts("\n-- press any key --");
            con_getkey();
            con_clear();
            snprintf(msg, sizeof msg, jobs[sel].last_rc ? "it failed (result %d)" : "it ran fine", jobs[sel].last_rc);
        } else if ((k == 'l' || k == 'L') && njobs) show_log(jobs[sel].cmd);
    }
    con_cursor(cur);
    con_default_color();
    con_clear();
    return 0;
}

int c_cron(int argc, char **argv)
{
    int i;
    if (!loaded) cron_load();
    if (argc < 2 || !strcmp(argv[1], "list")) {
        if (!njobs) {
            con_puts("no scheduled commands. Add one:\n"
                     "  cron add every 30m mqtt pub home/calc alive\n"
                     "  cron add at 07:30 date sync\n");
            return 0;
        }
        for (i = 0; i < njobs; i++) {
            char w[48];
            int32_t nx;
            when(&jobs[i], w, sizeof w);
            cron_info(i, 0, 0, &nx, 0, 0);
            con_printf("%d  %s  %s\n", i + 1, w, jobs[i].cmd);
            con_set_fg(8);
            show_next(nx);
            con_printf(", ran %d time%s", jobs[i].runs, jobs[i].runs == 1 ? "" : "s");
            if (jobs[i].runs) con_printf(", last %s", jobs[i].last_rc ? "failed" : "ok");
            con_puts("\n");
            con_default_color();
        }
        con_puts("They run while the prompt waits. cron edit opens the editor.\n");
        return 0;
    }
    if (!strcmp(argv[1], "add") && argc >= 4) {
        char line[160];
        int n = 0;
        Job j;
        for (i = 2; i < argc && n < (int)sizeof line - 2; i++)
            n += snprintf(line + n, sizeof line - (size_t)n, "%s%s", i > 2 ? " " : "", argv[i]);
        if (njobs >= CRON_MAX) { con_printf("cron: at most %d commands\n", CRON_MAX); return 1; }
        if (!parse(line, &j)) {
            con_puts("usage: cron add every N[s|m|h] [DAYS] CMD | at HH:MM [DAYS] CMD\n"
                     "       cron add on boot CMD | on wifi CMD | on fail WORD CMD\n"
                     "  DAYS: mon-fri, sat,sun, mon,wed,fri, weekdays, weekends\n");
            return 1;
        }
        j.next_ms = hal_millis() + (uint32_t)j.every * 1000u;
        jobs[njobs++] = j;
        if (!save()) { con_printf("cron: cannot save %s\n", CRON_FILE); return 1; }
        con_printf("added %d: %s\n", njobs, j.cmd);
        return 0;
    }
    if ((!strcmp(argv[1], "remove") || !strcmp(argv[1], "rm")) && argc == 3 && !isdigit((unsigned char)argv[2][0])) {
        int k, n = 0;                   /* cron remove WORD: every job whose command starts with it */
        size_t l = strlen(argv[2]);
        for (k = njobs - 1; k >= 0; k--)
            if (!strncmp(jobs[k].cmd, argv[2], l) && (jobs[k].cmd[l] == 0 || jobs[k].cmd[l] == ' ')) {
                con_printf("removed: %s\n", jobs[k].cmd);
                memmove(&jobs[k], &jobs[k + 1], (size_t)(njobs - k - 1) * sizeof jobs[0]);
                njobs--;
                n++;
            }
        if (!n) return 0;
        return save() ? 0 : 1;
    }
    if ((!strcmp(argv[1], "remove") || !strcmp(argv[1], "rm")) && argc == 3) {
        int k = atoi(argv[2]) - 1;
        if (k < 0 || k >= njobs) { con_puts("cron: no such number (cron list)\n"); return 1; }
        con_printf("removed: %s\n", jobs[k].cmd);
        memmove(&jobs[k], &jobs[k + 1], (size_t)(njobs - k - 1) * sizeof jobs[0]);
        njobs--;
        return save() ? 0 : 1;
    }
    if (!strcmp(argv[1], "run") && argc == 3) {
        int k = atoi(argv[2]) - 1;
        char cmd[100];
        if (k < 0 || k >= njobs) { con_puts("cron: no such number (cron list)\n"); return 1; }
        (void)cmd;
        return run_job(k);
    }
    if (!strcmp(argv[1], "edit") || !strcmp(argv[1], "ui")) return cron_ui();
    if (!strcmp(argv[1], "log")) {
        char *t;
        if (argc == 3) {
            int k = atoi(argv[2]) - 1;
            if (k < 0 || k >= njobs) { con_puts("cron: no such number (cron list)\n"); return 1; }
            t = job_log(jobs[k].cmd);
        } else t = vfs_load(CRON_LOG, 0, 0);
        if (!t || !*t) con_puts("nothing logged yet\n"); else con_puts(t);
        free(t);
        return 0;
    }
    if (!strcmp(argv[1], "reload")) { cron_load(); con_printf("%d command%s\n", njobs, njobs == 1 ? "" : "s"); return 0; }
    con_puts("usage: cron [list] | cron edit | cron add every N[s|m|h] CMD | cron add at HH:MM CMD\n"
             "       cron add on boot|on wifi CMD | cron add on fail WORD CMD\n"
             "       cron remove N | cron remove CMD (all of its jobs) | cron run N | cron log [N]\n"
             "       cron reload\n"
             "  scheduled commands, in " CRON_FILE "\n");
    return 1;
}

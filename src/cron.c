/* cron.c - scheduled commands (see cron.h).
 *
 *   every N[s|m|h] COMMAND    every N seconds, minutes or hours, counted
 *                             from power-on (at least 10 s)
 *   at HH:MM COMMAND          once a day at that local time (needs the clock)
 *
 * Lines starting with # are comments. */
#include "cron.h"
#include "shell.h"
#include "console.h"
#include "config.h"
#include "vfs.h"
#include "hal.h"
#include "wallclock.h"
#include "lineedit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

typedef struct {
    int every;              /* seconds, or 0 for "at" */
    int hh, mm;             /* at */
    char cmd[100];
    uint32_t next_ms;       /* every: when it runs next */
    int last_day;           /* at: the day it last ran (yday + year*400) */
    int runs, last_rc;
} Job;

static Job jobs[CRON_MAX];
static int njobs, loaded, running;
static uint32_t last_check;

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
        j->every = (int)n * mul;
        if (j->every < 10) j->every = 10;
        while (*e && !isspace((unsigned char)*e)) e++;
    } else if (!strncasecmp(p, "at ", 3)) {
        if (sscanf(p + 3, "%d:%d", &j->hh, &j->mm) != 2 || j->hh < 0 || j->hh > 23 || j->mm < 0 || j->mm > 59) return 0;
        e = p + 3;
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
            njobs++;
        }
    }
    free(t);
}

static int today(const wc_tm *t) { return t->year * 400 + t->yday; }

static int job_due(Job *j, uint32_t ms, const wc_tm *t)
{
    if (j->every) return (int32_t)(ms - j->next_ms) >= 0;
    return t && t->hour == j->hh && t->min == j->mm && j->last_day != today(t);
}

int cron_due(void)
{
    uint32_t ms = hal_millis();
    int i, have_t = 0;
    wc_tm t;
    if (running || !njobs || ms - last_check < 1000) return 0;
    last_check = ms;
    if (wc_now()) { wc_local(wc_now(), &t); have_t = 1; }
    for (i = 0; i < njobs; i++) if (job_due(&jobs[i], ms, have_t ? &t : 0)) return 1;
    return 0;
}

void cron_run_due(void)
{
    uint32_t ms = hal_millis();
    int i, have_t = 0;
    wc_tm t;
    if (running) return;
    running = 1;
    if (wc_now()) { wc_local(wc_now(), &t); have_t = 1; }
    for (i = 0; i < njobs; i++) {
        Job *j = &jobs[i];
        char cmd[sizeof j->cmd];
        if (!job_due(j, ms, have_t ? &t : 0)) continue;
        if (j->every) j->next_ms = ms + (uint32_t)j->every * 1000u;
        else j->last_day = today(&t);
        con_set_fg(8);
        con_printf("[cron] %s\n", j->cmd);
        con_default_color();
        snprintf(cmd, sizeof cmd, "%s", j->cmd);     /* the job may change the list */
        j->last_rc = shell_exec(cmd);
        j->runs++;
        con_flush();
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
        if (j->every) *next = (int32_t)(j->next_ms - hal_millis()) / 1000;
        else if (!wc_now()) *next = -1;
        else {
            wc_tm t;
            int32_t d;
            wc_local(wc_now(), &t);
            d = (j->hh * 3600 + j->mm * 60) - (t.hour * 3600 + t.min * 60 + t.sec);
            if (d < 0) d += 24 * 3600;
            *next = d;
        }
    }
    if (runs) *runs = j->runs;
    if (last_rc) *last_rc = j->last_rc;
    return 1;
}

static void when(const Job *j, char *out, int cap)
{
    if (!j->every) snprintf(out, (size_t)cap, "at %02d:%02d", j->hh, j->mm);
    else if (j->every % 3600 == 0) snprintf(out, (size_t)cap, "every %dh", j->every / 3600);
    else if (j->every % 60 == 0) snprintf(out, (size_t)cap, "every %dm", j->every / 60);
    else snprintf(out, (size_t)cap, "every %ds", j->every);
}

static int save(void)
{
    char buf[CRON_MAX * 120 + 200], w[24];
    int i, n;
    n = snprintf(buf, sizeof buf, "# CalcIDE scheduled commands (cron): every N[s|m|h] CMD, or at HH:MM CMD\n");
    for (i = 0; i < njobs; i++) {
        when(&jobs[i], w, sizeof w);
        n += snprintf(buf + n, sizeof buf - (size_t)n, "%s %s\n", w, jobs[i].cmd);
    }
    vfs_mkdirs(CONF_DIR);
    return vfs_save(CRON_FILE, buf, n);
}

static void show_next(int32_t s)
{
    if (s < 0) con_puts("  (clock not set)");
    else if (s < 120) con_printf("  in %ds", (int)s);
    else if (s < 7200) con_printf("  in %dm", (int)(s / 60));
    else con_printf("  in %dh%02dm", (int)(s / 3600), (int)(s / 60 % 60));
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
    char sched[24], cmd[sizeof jobs[0].cmd], line[160];
    Job j;
    if (k < njobs) { when(&jobs[k], sched, sizeof sched); snprintf(cmd, sizeof cmd, "%s", jobs[k].cmd); }
    else { if (njobs >= CRON_MAX) { snprintf(msg, 60, "at most %d commands", CRON_MAX); return 0; }
           snprintf(sched, sizeof sched, "every 1h"); cmd[0] = 0; }
    if (!ui_ask("When: every N[s|m|h], or at HH:MM", sched, sizeof sched)) return 0;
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
    char w[24], nx[16];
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
            if (n < 0) snprintf(nx, sizeof nx, "no clock");
            else if (n < 120) snprintf(nx, sizeof nx, "%ds", (int)n);
            else if (n < 7200) snprintf(nx, sizeof nx, "%dm", (int)(n / 60));
            else snprintf(nx, sizeof nx, "%dh%02dm", (int)(n / 3600), (int)(n / 60 % 60));
            con_set_color(on ? 15 : 7, on ? 1 : 0);
            con_printf(" %-2d %-10s ", i + 1, w);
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
        con_printf(" %-*.*s", cols - 2, cols - 2, jobs[sel].runs ? (jobs[sel].last_rc ? "last run: failed" : "last run: ok") : "not run yet");
    else con_clear_eol();
    con_gotoxy(0, rows - 2);
    con_set_color(msg && *msg ? 11 : 8, 0);
    con_printf(" %-*.*s", cols - 2, cols - 2, msg && *msg ? msg : "they run while the shell prompt waits");
    ui_bar(rows - 1, wide ? "A add  Enter edit  D delete  R run now  Esc quit" : "A add Enter edit D del R run Esc", 0, 7);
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
            char cmd[sizeof jobs[0].cmd];
            snprintf(cmd, sizeof cmd, "%s", jobs[sel].cmd);
            con_default_color();
            con_clear();
            con_cursor(1);
            con_printf("[cron] %s\n", cmd);
            jobs[sel].last_rc = shell_exec(cmd);
            jobs[sel].runs++;
            con_cursor(0);
            con_default_color();
            con_puts("\n-- press any key --");
            con_getkey();
            con_clear();
            snprintf(msg, sizeof msg, jobs[sel].last_rc ? "it failed (result %d)" : "it ran fine", jobs[sel].last_rc);
        }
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
            char w[24];
            int32_t nx;
            when(&jobs[i], w, sizeof w);
            cron_info(i, 0, 0, &nx, 0, 0);
            con_printf("%d  %-10s %s\n", i + 1, w, jobs[i].cmd);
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
            con_puts("usage: cron add every N[s|m|h] COMMAND | cron add at HH:MM COMMAND\n");
            return 1;
        }
        j.next_ms = hal_millis() + (uint32_t)j.every * 1000u;
        jobs[njobs++] = j;
        if (!save()) { con_printf("cron: cannot save %s\n", CRON_FILE); return 1; }
        con_printf("added %d: %s\n", njobs, j.cmd);
        return 0;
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
        snprintf(cmd, sizeof cmd, "%s", jobs[k].cmd);
        jobs[k].last_rc = shell_exec(cmd);
        jobs[k].runs++;
        return jobs[k].last_rc;
    }
    if (!strcmp(argv[1], "edit") || !strcmp(argv[1], "ui")) return cron_ui();
    if (!strcmp(argv[1], "reload")) { cron_load(); con_printf("%d command%s\n", njobs, njobs == 1 ? "" : "s"); return 0; }
    con_puts("usage: cron [list] | cron edit | cron add every N[s|m|h] CMD | cron add at HH:MM CMD\n"
             "       cron remove N | cron run N | cron reload\n"
             "  scheduled commands, in " CRON_FILE "\n");
    return 1;
}

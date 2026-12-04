// calendar.c - a month view, with events kept in a plain text file.
//   calendar               the month: arrows pick a day, Enter its events,
//                          PgUp/PgDn months, T today, A add, Esc quits
//   calendar YYYY-MM       start at that month
//   calendar today         today's events and the next 7 days
//   calendar add YYYY-MM-DD [HH:MM] TEXT
//   calendar remind        send today's events with notify (for cron:
//                          cron add at 07:30 calendar remind)
// Events: /pkg/calendar/events.txt, one per line:
//   2026-12-24 18:00 Dinner at Sam's
//   *-07-14 Mum's birthday          (* = every year)
// The file is yours: pkg upgrade and pkg remove keep it.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ui.h>
#include <notify.h>

#define EV "/pkg/calendar/events.txt"
#define MAXEV 300

char ev_date[MAXEV][11], ev_time[MAXEV][6], ev_text[MAXEV][64];
int nev, ty, tm, td;            // today
char *WD3[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
char *WD2[7] = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};
char *MONTH[12] = {"January", "February", "March", "April", "May", "June", "July",
                   "August", "September", "October", "November", "December"};

int leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
int mdays(int y, int m) { int d[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31}; return m == 2 && leap(y) ? 29 : d[m - 1]; }

// 0 = Sunday (Sakamoto)
int wday(int y, int m, int d)
{
    int t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

void trim(char *s)
{
    int n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ')) s[--n] = 0;
}

void load(void)
{
    char line[120];
    FILE *f = fopen(EV, "r");
    nev = 0;
    if (!f) return;
    while (nev < MAXEV && fgets(line, sizeof line, f)) {
        char *p = line;
        trim(line);
        if (line[0] == '#') continue;
        if (line[0] == '*') { if (strlen(line) < 9 || line[1] != '-' || line[7] != ' ') continue; }
        else if (strlen(line) < 12 || !isdigit(line[0]) || line[4] != '-' || line[10] != ' ') continue;
        if (line[0] == '*') { strcpy(ev_date[nev], "****"); strncat(ev_date[nev], line + 1, 6); p = line + 8; }
        else { strncpy(ev_date[nev], line, 10); ev_date[nev][10] = 0; p = line + 11; }
        if (line[0] == '*') p = line + 8;
        while (*p == ' ') p++;
        ev_time[nev][0] = 0;
        if (isdigit(p[0]) && isdigit(p[1]) && p[2] == ':' && isdigit(p[3]) && isdigit(p[4]) && (p[5] == ' ' || !p[5])) {
            strncpy(ev_time[nev], p, 5);
            ev_time[nev][5] = 0;
            p += 5;
            while (*p == ' ') p++;
        }
        strncpy(ev_text[nev], p, 63);
        ev_text[nev][63] = 0;
        nev++;
    }
    fclose(f);
}

int save(void)
{
    FILE *f = fopen(EV, "w");
    int i;
    if (!f) { mkdir("/pkg"); mkdir("/pkg/calendar"); f = fopen(EV, "w"); }
    if (!f) return 0;
    fprintf(f, "# calendar events: YYYY-MM-DD [HH:MM] text     (*-MM-DD = every year)\n");
    for (i = 0; i < nev; i++) {
        if (!strncmp(ev_date[i], "****", 4)) fprintf(f, "*%s", ev_date[i] + 4);
        else fprintf(f, "%s", ev_date[i]);
        if (ev_time[i][0]) fprintf(f, " %s", ev_time[i]);
        fprintf(f, " %s\n", ev_text[i]);
    }
    fclose(f);
    return 1;
}

int on_day(int i, int y, int m, int d)
{
    char s[11];
    sprintf(s, "%04d-%02d-%02d", y, m, d);
    if (!strncmp(ev_date[i], "****", 4)) return !strcmp(ev_date[i] + 4, s + 4);
    return !strcmp(ev_date[i], s);
}

// the events of a day, by time; returns how many
int day_events(int y, int m, int d, int *idx)
{
    int i, j, n = 0, t;
    for (i = 0; i < nev; i++) if (on_day(i, y, m, d)) idx[n++] = i;
    for (i = 1; i < n; i++)
        for (j = i; j > 0 && strcmp(ev_time[idx[j - 1]], ev_time[idx[j]]) > 0; j--) { t = idx[j]; idx[j] = idx[j - 1]; idx[j - 1] = t; }
    return n;
}

void add_event(char *date, char *time, char *text)
{
    if (nev == MAXEV) return;
    strcpy(ev_date[nev], date);
    strcpy(ev_time[nev], time);
    strncpy(ev_text[nev], text, 63);
    nev++;
}

void draw_month(int y, int m, int sel)
{
    int first = wday(y, m, 1), n = mdays(y, m), d, row, col, idx[40], cw = screen_cols() >= 64 ? 8 : 5, x0;
    char t[48];
    x0 = (screen_cols() - cw * 7) / 2;
    cls();
    sprintf(t, "%s %d", MONTH[m - 1], y);
    ui_title(t);
    textcolor(GRAY);
    for (col = 0; col < 7; col++) { gotoxy(x0 + col * cw, 2); printf("%*s", cw - 1, cw >= 8 ? WD3[col] : WD2[col]); }
    for (d = 1; d <= n; d++) {
        int has = day_events(y, m, d, idx) > 0, today = y == ty && m == tm && d == td;
        row = (first + d - 1) / 7;
        col = (first + d - 1) % 7;
        gotoxy(x0 + col * cw, 4 + row * 2);
        textbackground(d == sel ? WHITE : BLACK);
        textcolor(d == sel ? BLACK : today ? BRIGHT_YELLOW : has ? BRIGHT_CYAN : col == 0 || col == 6 ? GRAY : WHITE);
        printf("%*d%c", cw - 2, d, has ? '*' : ' ');
        textbackground(BLACK);
    }
    // the selected day's events under the grid
    {
        int k = day_events(y, m, sel, idx), i, yy = 4 + 6 * 2 + 1;
        textcolor(BRIGHT_CYAN);
        gotoxy(1, yy);
        printf("%d %s %d: %s", sel, MONTH[m - 1], y, k ? "" : "nothing");
        textcolor(WHITE);
        for (i = 0; i < k && yy + 1 + i < screen_rows() - 2; i++) {
            gotoxy(1, yy + 1 + i);
            textcolor(GRAY);
            printf("%-6s", ev_time[idx[i]][0] ? ev_time[idx[i]] : "");
            textcolor(WHITE);
            printf("%.*s", screen_cols() - 9, ev_text[idx[i]]);
        }
    }
    ui_status("Enter day  A add  T today  PgUp/PgDn month");
    refresh();
}

// a day's events: A add, D delete
void day_screen(int y, int m, int d)
{
    int idx[40], n, i, k = 0;
    char *items[40], lines[40][80], title[40], date[11], tim[8], text[64];
    for (;;) {
        n = day_events(y, m, d, idx);
        for (i = 0; i < n; i++) {
            sprintf(lines[i], "%-6s%s%s", ev_time[idx[i]][0] ? ev_time[idx[i]] : "", ev_text[idx[i]],
                    !strncmp(ev_date[idx[i]], "****", 4) ? " (yearly)" : "");
            items[i] = lines[i];
        }
        sprintf(title, "%d %s %d", d, MONTH[m - 1], y);
        ui_hint = "A add  D delete  Esc back";
        k = ui_list(title, items, n, k, "ad");
        if (k == -1) return;
        if (ui_key == 'a' || ui_key == 'A') {
            tim[0] = text[0] = 0;
            if (ui_input("Time (HH:MM or empty):", tim, 6) != 1) continue;
            if (tim[0] && !(isdigit(tim[0]) && isdigit(tim[1]) && tim[2] == ':' && isdigit(tim[3]) && isdigit(tim[4]))) continue;
            if (ui_input("What:", text, sizeof text) != 1 || !text[0]) continue;
            sprintf(date, "%04d-%02d-%02d", y, m, d);
            if (ui_confirm("Every year?")) { strcpy(date, "****"); sprintf(date + 4, "-%02d-%02d", m, d); }
            add_event(date, tim, text);
            save();
        } else if ((ui_key == 'd' || ui_key == 'D') && k >= 0 && n) {
            if (ui_confirm("Delete this event?")) {
                for (i = idx[k]; i < nev - 1; i++) {
                    strcpy(ev_date[i], ev_date[i + 1]); strcpy(ev_time[i], ev_time[i + 1]); strcpy(ev_text[i], ev_text[i + 1]);
                }
                nev--;
                save();
                if (k > 0) k--;
            }
        }
        if (k < 0) k = 0;
    }
}

void next_day(int *y, int *m, int *d)
{
    if (++*d > mdays(*y, *m)) { *d = 1; if (++*m > 12) { *m = 1; ++*y; } }
}

int main(int argc, char **argv)
{
    int v[8], y, m, d, k, i, idx[40], n;
    load();
    if (date_now(v)) { ty = v[0]; tm = v[1]; td = v[2]; }
    else { ty = 2026; tm = 1; td = 1; }
    y = ty; m = tm; d = td;
    if (argc >= 2 && !strcmp(argv[1], "add") && argc >= 4) {
        char text[64] = "", tim[6] = "";
        int a = 3;
        if (strlen(argv[2]) != 10 || argv[2][4] != '-' || argv[2][7] != '-') { printf("calendar: the date is YYYY-MM-DD\n"); return 1; }
        if (strlen(argv[3]) == 5 && argv[3][2] == ':') { strcpy(tim, argv[3]); a = 4; }
        for (; a < argc; a++) { if (text[0]) strcat(text, " "); strncat(text, argv[a], 60 - strlen(text)); }
        if (!text[0]) { printf("calendar: what is it?\n"); return 1; }
        add_event(argv[2], tim, text);
        if (!save()) { printf("calendar: cannot write %s\n", EV); return 1; }
        printf("added: %s %s%s%s\n", argv[2], tim, tim[0] ? " " : "", text);
        return 0;
    }
    if (argc >= 2 && (!strcmp(argv[1], "today") || !strcmp(argv[1], "remind"))) {
        char msg[400] = "", line[100];
        if (!ty || !date_now(v)) { printf("calendar: the clock is not set (date sync)\n"); return 1; }
        for (i = 0; i < 8; i++) {
            n = day_events(y, m, d, idx);
            if (n && (i == 0 || argv[1][0] == 't')) {
                textcolor(BRIGHT_CYAN);
                printf("%s %d %s:\n", i == 0 ? "Today," : i == 1 ? "Tomorrow," : "", d, MONTH[m - 1]);
                textcolor(WHITE);
                for (k = 0; k < n; k++) {
                    printf("  %-6s%s\n", ev_time[idx[k]], ev_text[idx[k]]);
                    if (i == 0) {
                        sprintf(line, "%s%s%s", ev_time[idx[k]], ev_time[idx[k]][0] ? " " : "", ev_text[idx[k]]);
                        if (strlen(msg) + strlen(line) + 3 < sizeof msg) { if (msg[0]) strcat(msg, "; "); strcat(msg, line); }
                    }
                }
            }
            if (argv[1][0] == 'r') break;
            next_day(&y, &m, &d);
        }
        if (argv[1][0] == 'r') {
            if (!msg[0]) { printf("nothing today\n"); return 0; }
            if (notify_send("Today", msg)) { printf("notify: %s\n", nt_err); return 1; }
            printf("sent\n");
        } else if (!nev) printf("no events (calendar add, or press A in calendar)\n");
        return 0;
    }
    if (argc >= 2 && strlen(argv[1]) == 7 && argv[1][4] == '-') {
        y = atoi(argv[1]); m = atoi(argv[1] + 5); d = 1;
        if (m < 1 || m > 12) { printf("calendar: YYYY-MM\n"); return 1; }
    }
    for (;;) {
        draw_month(y, m, d);
        k = getkey();
        if (k == KEY_ESC || k == 'q') break;
        if (k == KEY_LEFT) d--;
        else if (k == KEY_RIGHT) d++;
        else if (k == KEY_UP) d -= 7;
        else if (k == KEY_DOWN) d += 7;
        else if (k == KEY_PGUP) { if (--m < 1) { m = 12; y--; } }
        else if (k == KEY_PGDN) { if (++m > 12) { m = 1; y++; } }
        else if (k == 't' || k == 'T') { y = ty; m = tm; d = td; }
        else if (k == KEY_ENTER || k == '\r' || k == '\n') day_screen(y, m, d);
        else if (k == 'a' || k == 'A') day_screen(y, m, d);
        if (d < 1) { if (--m < 1) { m = 12; y--; } d += mdays(y, m); }
        if (d > mdays(y, m)) { d -= mdays(y, m); if (++m > 12) { m = 1; y++; } }
    }
    cls();
    return 0;
}

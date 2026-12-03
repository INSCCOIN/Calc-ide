// timer.c - a stopwatch and a countdown timer.
//   timer          stopwatch: Space start/stop, L lap, R reset, Esc quits
//   timer 5m       count down 5 minutes (also 90s, 1:30, 1h, 1h30m)
// Tab switches between the two. The countdown beeps when it reaches zero.
#include <stdio.h>
#include <stdlib.h>
#include <picocalc.h>

char *font[11][5] = {
    {"###", "# #", "# #", "# #", "###"}, {"  #", "  #", "  #", "  #", "  #"},
    {"###", "  #", "###", "#  ", "###"}, {"###", "  #", "###", "  #", "###"},
    {"# #", "# #", "###", "  #", "  #"}, {"###", "#  ", "###", "  #", "###"},
    {"###", "#  ", "###", "# #", "###"}, {"###", "  #", "  #", "  #", "  #"},
    {"###", "# #", "###", "# #", "###"}, {"###", "# #", "###", "  #", "###"},
    {"   ", " # ", "   ", " # ", "   "}};

int color = BRIGHT_GREEN;
int laps[8], nlaps;

void glyph(int g, int x, int y)
{
    int r, c;
    for (r = 0; r < 5; r++) {
        gotoxy(x, y + r);
        for (c = 0; c < 3; c++) {
            if (font[g][r][c] == '#') { textbackground(color); printf("  "); textbackground(BLACK); }
            else printf("  ");
        }
    }
}

// MM:SS in big digits (HH:MM above an hour), tenths beside them
void big(int ms)
{
    int x = (screen_cols() - 38) / 2, y = 6, a, b, s = ms / 1000;
    if (s >= 3600) { a = s / 3600; b = s / 60 % 60; }
    else { a = s / 60; b = s % 60; }
    glyph(a / 10 % 10, x, y);
    glyph(a % 10, x + 7, y);
    glyph(10, x + 13, y);
    glyph(b / 10, x + 17, y);
    glyph(b % 10, x + 24, y);
    gotoxy(x + 31, y + 4);
    textcolor(color);
    if (s >= 3600) printf(":%02d ", s % 60);
    else printf(".%d  ", ms / 100 % 10);
    textcolor(WHITE);
}

void title(char *name, char *keys)
{
    cls();
    textcolor(BLACK);
    textbackground(WHITE);
    gotoxy(0, 0);
    printf(" %-*s", screen_cols() - 2, name);
    textbackground(BLACK);
    textcolor(GRAY);
    gotoxy(0, screen_rows() - 1);
    printf("%s", keys);
    textcolor(WHITE);
}

void fmt(char *buf, int ms)
{
    int s = ms / 1000;
    if (s >= 3600) sprintf(buf, "%d:%02d:%02d.%d", s / 3600, s / 60 % 60, s % 60, ms / 100 % 10);
    else sprintf(buf, "%02d:%02d.%d", s / 60, s % 60, ms / 100 % 10);
}

// returns 0 to quit, 1 to switch to the countdown
int stopwatch(void)
{
    int running = 0, start = 0, total = 0, k, now, i, shown = -1;
    char buf[24];
    nlaps = 0;
    color = BRIGHT_GREEN;
    title("STOPWATCH", " Space start/stop  L lap  R reset  Tab timer");
    for (;;) {
        now = running ? total + millis() - start : total;
        if (now / 100 != shown) { shown = now / 100; big(now); refresh(); }
        k = inkey();
        if (k == KEY_ESC || k == 'q') return 0;
        if (k == KEY_TAB) return 1;
        if (k == ' ' || k == KEY_ENTER) {
            if (running) total += millis() - start;
            else start = millis();
            running = !running;
            gotoxy((screen_cols() - 7) / 2, 13);
            textcolor(running ? BRIGHT_GREEN : BRIGHT_YELLOW);
            printf(running ? "running" : "stopped");
            textcolor(WHITE);
            beep(running ? 1000 : 600, 30);
        }
        if ((k == 'r' || k == 'R') && !running) {
            total = 0;
            nlaps = 0;
            title("STOPWATCH", " Space start/stop  L lap  R reset  Tab timer");
            shown = -1;
        }
        if ((k == 'l' || k == 'L') && running) {
            if (nlaps == 8) { for (i = 0; i < 7; i++) laps[i] = laps[i + 1]; nlaps--; }
            laps[nlaps++] = now;
            for (i = 0; i < nlaps; i++) {
                gotoxy((screen_cols() - 30) / 2, 16 + i);
                fmt(buf, laps[i]);
                printf("lap %d  %s", i + 1, buf);
                fmt(buf, laps[i] - (i ? laps[i - 1] : 0));
                textcolor(GRAY);
                printf("  (+%s)   ", buf);
                textcolor(WHITE);
            }
            beep(1500, 20);
        }
        delay(10);
    }
}

// "90" or "90s", "5m", "1h30m", "1:30", "1:02:03" -> milliseconds
int parse_time(char *s)
{
    int total = 0, n = 0, parts = 0, any = 0;
    int colon[3];
    char *p;
    if (strchr(s, ':')) {
        for (p = s; ; p++) {
            if (*p >= '0' && *p <= '9') n = n * 10 + *p - '0';
            else {
                if (parts < 3) colon[parts++] = n;
                n = 0;
                if (!*p) break;
            }
        }
        if (parts == 2) return (colon[0] * 60 + colon[1]) * 1000;
        if (parts == 3) return (colon[0] * 3600 + colon[1] * 60 + colon[2]) * 1000;
        return -1;
    }
    for (p = s; *p; p++) {
        if (*p >= '0' && *p <= '9') { n = n * 10 + *p - '0'; any = 1; continue; }
        if (*p == 'h') total += n * 3600;
        else if (*p == 'm') total += n * 60;
        else if (*p == 's') total += n;
        else return -1;
        n = 0;
    }
    if (!any) return -1;
    return (total + n) * 1000;
}

int ask_time(void)
{
    char line[32];
    int ms;
    for (;;) {
        title("TIMER", " e.g. 5m, 90s, 1:30, 1h30m   empty = back");
        gotoxy(2, 4);
        cursor(1);
        printf("Count down from: ");
        refresh();
        if (!gets(line) || !line[0]) { cursor(0); return -1; }
        cursor(0);
        ms = parse_time(line);
        if (ms > 0 && ms < 100 * 3600 * 1000) return ms;
        gotoxy(2, 6);
        textcolor(BRIGHT_RED);
        printf("Not a time: %s", line);
        textcolor(WHITE);
        refresh();
        delay(1200);
    }
}

// returns 0 to quit, 1 to switch to the stopwatch
int countdown(int ms)
{
    int end, left, k, paused = 0, shown = -1, i;
    if (ms <= 0 && (ms = ask_time()) <= 0) return 1;
    color = BRIGHT_CYAN;
    title("TIMER", " Space pause  R restart  Tab stopwatch");
    end = millis() + ms;
    left = ms;
    for (;;) {
        if (!paused) left = end - millis();
        if (left <= 0) break;
        if ((left + 99) / 100 != shown) { shown = (left + 99) / 100; big(left + 99); refresh(); }
        k = inkey();
        if (k == KEY_ESC || k == 'q') return 0;
        if (k == KEY_TAB) return 1;
        if (k == ' ') {
            paused = !paused;
            if (!paused) end = millis() + left;
            gotoxy((screen_cols() - 6) / 2, 13);
            textcolor(BRIGHT_YELLOW);
            printf(paused ? "paused" : "      ");
            textcolor(WHITE);
        }
        if (k == 'r' || k == 'R') { end = millis() + ms; paused = 0; shown = -1; }
        delay(10);
    }
    color = BRIGHT_RED;
    big(0);
    gotoxy((screen_cols() - 22) / 2, 14);
    textcolor(BRIGHT_RED);
    printf("TIME'S UP - any key");
    textcolor(WHITE);
    refresh();
    for (i = 0; !kbhit(); i++) {        // beep until a key, for at most a minute
        if (i < 60) { beep(1760, 120); delay(80); beep(1760, 120); }
        delay(800);
    }
    k = getkey();
    return k == KEY_ESC ? 0 : 1;
}

int main(int argc, char **argv)
{
    int mode = 0, ms = 0;
    if (argc > 1) {
        ms = parse_time(argv[1]);
        if (ms <= 0) {
            printf("usage: timer            stopwatch\n");
            printf("       timer 5m|90s|1:30  count down\n");
            return 1;
        }
        mode = 1;
    }
    cursor(0);
    for (;;) {
        if (mode == 0) { if (!stopwatch()) break; mode = 1; ms = 0; }
        else { if (!countdown(ms)) break; mode = 0; ms = 0; }
    }
    textcolor(WHITE);
    textbackground(BLACK);
    cls();
    cursor(1);
    return 0;
}

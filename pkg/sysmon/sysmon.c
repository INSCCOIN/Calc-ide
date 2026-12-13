// sysmon - live graphs of free memory, CPU temperature and battery.
//
//   sysmon             a reading every 2 seconds
//   sysmon SECONDS     a reading every SECONDS (1 to 3600)
//   sysmon -l FILE     also write each reading to FILE (CSV)
//   sysmon -1          print one reading and stop
//
// Keys: + - faster/slower readings, C clears the graphs, Esc quits.
#include <gfx.h>

#define NP 148          // points on a graph

int ram[NP], temp10[NP], batt[NP], np;
int every = 2;
FILE *logf;

int ram_free(void) { char b[16]; return sysinfo("ram_free", b, 16) > 0 ? atoi(b) : 0; }

void reading(int *r, int *t, int *b)
{
    *r = ram_free();
    *t = (int)(temperature() * 10);
    *b = battery();
}

void add(void)
{
    int r, t, b, v[8];
    reading(&r, &t, &b);
    if (np == NP) {
        memmove(ram, ram + 1, (NP - 1) * 4);
        memmove(temp10, temp10 + 1, (NP - 1) * 4);
        memmove(batt, batt + 1, (NP - 1) * 4);
        np--;
    }
    ram[np] = r; temp10[np] = t; batt[np] = b;
    np++;
    if (logf) {
        if (date_now(v)) fprintf(logf, "%04d-%02d-%02d %02d:%02d:%02d", v[0], v[1], v[2], v[3], v[4], v[5]);
        else fprintf(logf, "%d", millis() / 1000);
        fprintf(logf, ",%d,%.1f,%d\n", r, t / 10.0, b);
        fflush(logf);
    }
}

// one graph: a box, the line, its scale, and the latest value
void graph(int y, int h, int *d, int lo, int hi, int col, char *label, char *now)
{
    int i, x0 = 6, py = 0, v, yy, mn = 99999, mx = -99999;
    g_rect(x0, y, NP + 2, h, 16);
    g_box(x0, y, NP + 2, h, G_DARKGRAY);
    for (i = 1; i < 4; i++) g_hline(x0 + 1, y + h * i / 4, NP, 17);
    for (i = 0; i < np; i++) { if (d[i] < mn) mn = d[i]; if (d[i] > mx) mx = d[i]; }
    // the scale fits the readings, with a little room
    if (np) { if (mn - (mx - mn) / 4 > lo) lo = mn - (mx - mn) / 4 - 1; if (mx + (mx - mn) / 4 < hi) hi = mx + (mx - mn) / 4 + 1; }
    if (hi <= lo) hi = lo + 1;
    for (i = 0; i < np; i++) {
        v = d[i];
        yy = y + h - 2 - (v - lo) * (h - 4) / (hi - lo);
        if (i) g_line(x0 + i, py, x0 + 1 + i, yy, col);
        py = yy;
    }
    g_text(x0, y - 7, label, G_GRAY);
    g_text(x0 + NP + 2 - g_text_width(now, 1), y - 7, now, col);
}

void draw(void)
{
    char s[32];
    int n = np ? np - 1 : 0;
    g_clear(G_BLACK);
    sprintf(s, "%d KB", ram[n]);
    graph(10, 38, ram, 0, 520, G_LGREEN, "FREE MEMORY", s);
    sprintf(s, "%.1f C", temp10[n] / 10.0);
    graph(60, 38, temp10, 0, 900, G_LRED, "CPU TEMPERATURE", s);
    sprintf(s, "%d%%%s", batt[n], battery_charging() ? " CHARGING" : "");
    graph(110, 38, batt, 0, 100, G_YELLOW, "BATTERY", s);
    sprintf(s, "EVERY %dS  %d READINGS", every, np);
    g_text(6, 152, s, G_DARKGRAY);
    if (logf) g_text(130, 152, "LOG", G_LCYAN);
}

int main(int argc, char **argv)
{
    int i, k, next, r, t, b;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-1")) {
            reading(&r, &t, &b);
            printf("free memory %d KB, CPU %.1f C, battery %d%%%s\n", r, t / 10.0, b, battery_charging() ? " (charging)" : "");
            return 0;
        }
        if (!strcmp(argv[i], "-l") && i + 1 < argc) {
            logf = fopen(argv[++i], "a");
            if (!logf) { printf("sysmon: can't write %s\n", argv[i]); return 1; }
        } else if (atoi(argv[i]) > 0) every = atoi(argv[i]);
    }
    if (every > 3600) every = 3600;
    g_init(160, 160, 2);
    g_color(16, 16, 20, 28);
    g_color(17, 28, 32, 44);
    add();
    next = millis() + every * 1000;
    while (1) {
        k = inkey();
        if (k == KEY_ESC || k == 'q') break;
        if (k == '+' && every > 1) every = every > 10 ? every / 2 : every - 1;
        if (k == '-' && every < 3600) every = every < 10 ? every + 1 : every * 2;
        if (k == 'c' || k == 'C') np = 0;
        if (millis() - next >= 0 || !np) { add(); next = millis() + every * 1000; }
        draw();
        g_frame(10);
    }
    if (logf) fclose(logf);
    cls();
    return 0;
}

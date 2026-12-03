// worldclock.c - the time around the world, with summer time.
//   worldclock               all cities, updating every second (Esc quits)
//   worldclock tokyo paris   just these (names can be shortened)
//   worldclock list          the cities it knows
// The clock comes from the network (or: date set ...).
#include <stdio.h>
#include <stdlib.h>
#include <picocalc.h>

// summer time rules
#define NONE 0
#define US 1        // 2nd Sunday March - 1st Sunday November
#define EU 2        // last Sunday March - last Sunday October (01:00 UTC)
#define AU 3        // 1st Sunday October - 1st Sunday April (south)
#define NZ 4        // last Sunday September - 1st Sunday April (south)
#define CL 5        // 1st Sunday September - 1st Sunday April (south, Chile)

struct city { char *name; int offset; int rule; };   // offset: minutes from UTC
struct city cities[] = {
    {"Honolulu", -600, NONE}, {"Anchorage", -540, US}, {"Los Angeles", -480, US},
    {"Denver", -420, US}, {"Chicago", -360, US}, {"Mexico City", -360, NONE},
    {"New York", -300, US}, {"Santiago", -240, CL}, {"Sao Paulo", -180, NONE},
    {"Reykjavik", 0, NONE}, {"London", 0, EU}, {"Paris", 60, EU}, {"Berlin", 60, EU},
    {"Lagos", 60, NONE}, {"Cairo", 120, NONE}, {"Johannesburg", 120, NONE},
    {"Athens", 120, EU}, {"Moscow", 180, NONE}, {"Istanbul", 180, NONE},
    {"Dubai", 240, NONE}, {"Karachi", 300, NONE}, {"New Delhi", 330, NONE},
    {"Kathmandu", 345, NONE}, {"Dhaka", 360, NONE}, {"Bangkok", 420, NONE},
    {"Singapore", 480, NONE}, {"Beijing", 480, NONE}, {"Tokyo", 540, NONE},
    {"Sydney", 600, AU}, {"Auckland", 720, NZ},
};
int ncities = sizeof cities / sizeof cities[0];
int shown[40], nshown;
char *days[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

// days since 1970-01-01 for a date, and back (Howard Hinnant's algorithms)
int days_from(int y, int m, int d)
{
    int era, yoe, doy, doe;
    y -= m <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = y - era * 400;
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

void civil(int z, int *y, int *m, int *d)
{
    int era, doe, yoe, doy, mp;
    z += 719468;
    era = (z >= 0 ? z : z - 146096) / 146097;
    doe = z - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    *y = yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp + (mp < 10 ? 3 : -9);
    if (*m <= 2) (*y)++;
}

int weekday(int days) { return (days % 7 + 11) % 7; }   // 1970-01-01 was a Thursday

// the n-th (1..) Sunday of a month, or the last one (n = 0), as a day count
int sunday(int y, int m, int n)
{
    int first = days_from(y, m, 1), d;
    if (n > 0) return first + (7 - weekday(first)) % 7 + (n - 1) * 7;
    d = days_from(m == 12 ? y + 1 : y, m == 12 ? 1 : m + 1, 1) - 1;    // last day
    return d - weekday(d);
}

// is summer time on at UTC time t (seconds) for this city?
int summer(struct city *c, int t)
{
    int y, m, d, day = t / 86400, start, end;
    long long lt = (long long)t + c->offset * 60;           // standard local time
    civil(day, &y, &m, &d);
    if (c->rule == NONE) return 0;
    if (c->rule == EU) {
        start = sunday(y, 3, 0) * 86400 + 3600;
        end = sunday(y, 10, 0) * 86400 + 3600;
        return t >= start && t < end;
    }
    if (c->rule == US) {
        start = sunday(y, 3, 2) * 86400 + 7200;
        end = sunday(y, 11, 1) * 86400 + 3600;              // 2:00 summer = 1:00 standard
        return lt >= start && lt < end;
    }
    // southern rules: summer runs over the new year
    if (c->rule == AU) { start = sunday(y, 10, 1) * 86400 + 7200; end = sunday(y, 4, 1) * 86400 + 7200; }
    else if (c->rule == NZ) { start = sunday(y, 9, 0) * 86400 + 7200; end = sunday(y, 4, 1) * 86400 + 7200; }
    else { start = sunday(y, 9, 1) * 86400; end = sunday(y, 4, 1) * 86400; }
    return lt >= start || lt < end;
}

int match(char *name, char *want)
{
    int i;
    for (i = 0; want[i]; i++) {
        int a = tolower(name[i]), b = tolower(want[i]);
        if (b == '_' || b == '-') b = ' ';
        if (a != b) return 0;
    }
    return 1;
}

void draw(int t, int top)
{
    int i, r, rows = screen_rows() - 3, wide = screen_cols() >= 64;
    int today = t / 86400;
    char head[48];
    gotoxy(0, 0);
    textcolor(BLACK);
    textbackground(BRIGHT_CYAN);
    sprintf(head, "WORLD CLOCK   UTC %02d:%02d:%02d", t / 3600 % 24, t / 60 % 60, t % 60);
    printf(" %-*s", screen_cols() - 2, head);
    textbackground(BLACK);
    for (r = 0; r < rows; r++) {
        gotoxy(0, r + 2);
        i = top + r;
        if (i >= nshown) { printf("%*s", screen_cols() - 1, ""); continue; }
        struct city *c = &cities[shown[i]];
        int dst = summer(c, t), off = c->offset + dst * 60;
        int lt = t + off * 60, day = (lt >= 0 ? lt / 86400 : (lt - 86399) / 86400);
        int h = (lt % 86400 + 86400) % 86400 / 3600, mi = (lt % 3600 + 3600) % 3600 / 60;
        int y, m, d;
        civil(day, &y, &m, &d);
        textcolor(h >= 7 && h < 19 ? BRIGHT_YELLOW : BLUE);
        printf(h >= 7 && h < 19 ? " * " : " . ");
        textcolor(WHITE);
        printf("%-13s", c->name);
        textcolor(BRIGHT_WHITE);
        printf("%02d:%02d ", h, mi);
        textcolor(day > today ? BRIGHT_GREEN : day < today ? BRIGHT_MAGENTA : GRAY);
        printf("%s %2d", days[weekday(day)], d);
        textcolor(GRAY);
        if (wide) printf("  UTC%c%d:%02d %s", off < 0 ? '-' : '+', abs(off) / 60, abs(off) % 60, dst ? "summer" : "      ");
        else printf(" %s", dst ? "s" : " ");
        printf("   ");
    }
    gotoxy(0, screen_rows() - 1);
    textcolor(GRAY);
    printf(" * day  . night  s summer time  Esc");
    textcolor(WHITE);
    refresh();
}

int main(int argc, char **argv)
{
    int i, j, t, last = -1, top = 0, k, v[8];
    if (argc > 1 && !strcmp(argv[1], "list")) {
        for (i = 0; i < ncities; i++) printf("%s%s", cities[i].name, i + 1 < ncities ? ", " : "\n");
        return 0;
    }
    for (i = 1; i < argc; i++) {
        for (j = 0; j < ncities; j++) if (match(cities[j].name, argv[i])) break;
        if (j == ncities) { printf("worldclock: no city called %s (worldclock list)\n", argv[i]); return 1; }
        shown[nshown++] = j;
    }
    if (!nshown) for (i = 0; i < ncities; i++) shown[nshown++] = i;
    if (!date_now(v)) {
        printf("The time is not set.\n");
        printf("Join Wi-Fi (wifi join NAME), or: date set 2026-12-03 14:05\n");
        return 1;
    }
    cursor(0);
    cls();
    for (;;) {
        t = time(0);
        if (t != last) { last = t; draw(t, top); }
        k = inkey();
        if (k == KEY_ESC || k == 'q') break;
        if (k == KEY_DOWN && top + screen_rows() - 3 < nshown) { top++; last = -1; }
        if (k == KEY_UP && top > 0) { top--; last = -1; }
        delay(50);
    }
    textcolor(WHITE);
    cls();
    cursor(1);
    return 0;
}

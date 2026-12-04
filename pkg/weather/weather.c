// weather.c - the weather from wttr.in.
//   weather [PLACE]            a dashboard: now, wind, rain, sun times
//   weather line [PLACE]       one line, for scripts
//   weather summary [PLACE]    the morning summary, sent with notify;
//                              for cron: cron add at 07:00 weather summary
// PLACE is a town ("New York"), an airport code or a postcode; without it,
// the place in settings -> weather, or wttr.in guesses from your address.
#include <stdio.h>
#include <string.h>
#include <picocalc.h>
#include <notify.h>

#define CFG "/bin/settings/weather.cfg"

char url[240], body[2048], err[120], place[64], units[8] = "m", server[100] = "https://wttr.in";
char *field[12];
int nfield;

void load(void)
{
    char line[120], *v;
    FILE *f = fopen(CFG, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        int n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        v = strchr(line, ' ');
        if (!v) continue;
        *v++ = 0;
        if (!strcmp(line, "place")) strncpy(place, v, 63);
        else if (!strcmp(line, "server") && *v) strncpy(server, v, 99);   // another wttr.in
        else if (!strcmp(line, "units")) strcpy(units, !strcmp(v, "us") ? "u" : "m");
    }
    fclose(f);
}

// spaces in a place name become +
void add_place(char *dst, char *s)
{
    while (*dst) dst++;
    while (*s) {
        *dst++ = *s == ' ' ? '+' : *s;
        s++;
    }
    *dst = 0;
}

// fetch the fields, separated by | ; returns how many
int fetch(char *fmt)
{
    int i, n;
    char *p;
    sprintf(url, "%s/", server);
    add_place(url, place);
    strcat(url, "?format=");
    strcat(url, fmt);
    strcat(url, "&");
    strcat(url, units);
    n = http_get_str(url, body, sizeof(body) - 1);
    if (n < 0) { net_error(err, sizeof(err)); return -1; }
    body[n] = 0;
    for (i = 0; body[i]; i++) {                 // characters the font does not have
        unsigned char c = body[i];
        if (c == 0xC2 && (unsigned char)body[i + 1] == 0xB0) { body[i] = ' '; body[i + 1] = 1; i++; }   // the degree sign
        else if (c >= 128) body[i] = 1;
    }
    for (i = 0, n = 0; body[i]; i++) if (body[i] != 1) body[n++] = body[i] == '\n' ? 0 : body[i];
    body[n] = 0;
    if (!strncmp(body, "Unknown location", 16) || strstr(body, "<html")) { strcpy(err, "unknown place"); return -1; }
    nfield = 0;
    p = body;
    while (nfield < 12) {
        char *bar = strchr(p, '|');
        while (*p == ' ') p++;
        field[nfield++] = p;
        if (!bar) break;
        *bar = 0;
        p = bar + 1;
    }
    for (i = 0; i < nfield; i++) {             // trim
        n = strlen(field[i]);
        while (n && field[i][n - 1] == ' ') field[i][--n] = 0;
    }
    return nfield;
}

// "+12 C" -> "12 C" (wttr adds + to warm temperatures)
char *temp(char *s) { return s[0] == '+' ? s + 1 : s; }

void box(int y, char *label, char *value, int colour)
{
    gotoxy(1, y);
    textcolor(GRAY);
    printf("%-11s", label);
    textcolor(colour);
    printf("%-27.27s", value);
}

int dashboard(void)
{
    int rows;
    // place | condition | temp | feels | wind | humidity | rain mm | pressure | uv | sunrise | sunset | moon
    if (fetch("%l|%C|%t|%f|%w|%h|%p|%P|%u|%S|%s") < 11) { printf("weather: %s\n", err[0] ? err : "no answer"); return 1; }
    rows = screen_rows();
    cls();
    textcolor(BLACK);
    textbackground(CYAN);
    printf(" %-*.*s", screen_cols() - 2, screen_cols() - 2, field[0]);
    textbackground(BLACK);
    gotoxy(1, 2);
    textcolor(BRIGHT_YELLOW);
    printf("%s", temp(field[2]));
    textcolor(WHITE);
    printf("  %s", field[1]);
    box(4, "Feels like", temp(field[3]), WHITE);
    box(5, "Wind", field[4], WHITE);
    box(6, "Humidity", field[5], WHITE);
    box(7, "Rain", field[6], BRIGHT_CYAN);
    box(8, "Pressure", field[7], WHITE);
    box(9, "UV index", field[8], atoi(field[8]) >= 6 ? BRIGHT_RED : WHITE);
    box(11, "Sunrise", field[9], BRIGHT_YELLOW);
    box(12, "Sunset", field[10], BRIGHT_MAGENTA);
    gotoxy(1, rows - 1);
    textcolor(GRAY);
    printf("wttr.in   R refresh   Esc quit");
    textcolor(WHITE);
    refresh();
    return 0;
}

int main(int argc, char **argv)
{
    int i, k, mode = 0, first = 1;
    char msg[200], title[80];
    load();
    if (argc >= 2 && !strcmp(argv[1], "line")) { mode = 1; first = 2; }
    else if (argc >= 2 && !strcmp(argv[1], "summary")) { mode = 2; first = 2; }
    if (argc > first) {
        place[0] = 0;
        for (i = first; i < argc; i++) {
            if (i > first) strcat(place, " ");
            strncat(place, argv[i], 60 - strlen(place));
        }
    }
    if (!wifi_up()) {
        net_error(err, sizeof(err));
        printf("No network: %s\n", err);
        return 1;
    }
    if (mode == 1) {
        if (fetch("%l:+%C+%t,+wind+%w,+humidity+%h") < 1) { printf("weather: %s\n", err); return 1; }
        printf("%s\n", body);
        return 0;
    }
    if (mode == 2) {
        if (fetch("%l|%C|%t|%f|%w|%p|%u|%S|%s") < 9) { printf("weather: %s\n", err[0] ? err : "no answer"); return 1; }
        snprintf(title, sizeof title, "Weather: %s", field[0]);
        snprintf(msg, sizeof msg, "%s, %s (feels %s). Wind %s, rain %s, UV %s. Sun %s-%s.",
                 field[1], temp(field[2]), temp(field[3]), field[4], field[5], field[6], field[7], field[8]);
        printf("%s\n%s\n", title, msg);
        if (notify_send(title, msg)) { printf("notify: %s\n", nt_err); return 1; }
        printf("sent\n");
        return 0;
    }
    if (dashboard()) return 1;
    for (;;) {
        k = getkey();
        if (k == KEY_ESC || k == 'q') break;
        if (k == 'r' || k == 'R') { gotoxy(1, screen_rows() - 1); printf("loading...                 "); refresh(); if (dashboard()) return 1; }
    }
    cls();
    return 0;
}

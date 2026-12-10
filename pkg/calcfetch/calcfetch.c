// calcfetch - your PicoCalc at a glance, the way neofetch shows a PC.
//
//   calcfetch          the picture and the facts
//   calcfetch -n       no picture
//   calcfetch -c       just the colour blocks
//
// Its settings (settings calcfetch): the picture on or off, the label
// colour, and whether to show the network and battery lines.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <picocalc.h>

char *cnames[] = {"black", "red", "green", "brown", "blue", "magenta", "cyan", "lightgray",
                  "darkgray", "lightred", "lightgreen", "yellow", "lightblue", "lightmagenta", "lightcyan", "white", 0};

int accent = 14;            // light cyan
int show_logo = 1, show_net = 1, show_batt = 1;

char *logo[] = {
    " _________ ",
    "| ------- |",
    "||CalcIDE||",
    "| ------- |",
    "| 7 8 9 / |",
    "| 4 5 6 * |",
    "| 1 2 3 - |",
    "| 0 . = + |",
    "|_________|",
    0
};
#define LOGO_W 12
#define LOGO_H 9

char lines[20][80];
int nlines;

int color_num(char *v)
{
    int i;
    for (i = 0; cnames[i]; i++) if (!strcmp(cnames[i], v)) return i;
    return atoi(v) & 15;
}

void read_settings(void)
{
    FILE *f = fopen("/bin/settings/calcfetch.cfg", "r");
    char ln[80];
    if (!f) return;
    while (fgets(ln, sizeof ln, f)) {
        char *v = strchr(ln, ' ');
        if (!v) continue;
        *v++ = 0;
        if (strchr(v, '\n')) *strchr(v, '\n') = 0;
        if (strchr(v, '\r')) *strchr(v, '\r') = 0;
        if (!strcmp(ln, "logo")) show_logo = atoi(v);
        if (!strcmp(ln, "color")) accent = color_num(v);
        if (!strcmp(ln, "network")) show_net = atoi(v);
        if (!strcmp(ln, "battery")) show_batt = atoi(v);
    }
    fclose(f);
}

void add(char *label, char *fmt, ...)
{
    va_list ap;
    if (nlines >= 20) return;
    strncpy(lines[nlines], label, 15);
    lines[nlines][15] = 0;
    va_start(ap, fmt);
    vsnprintf(lines[nlines] + 16, 63, fmt, ap);
    va_end(ap);
    nlines++;
}

int info(char *key)
{
    char b[24];
    if (sysinfo(key, b, sizeof b) < 0) return -1;
    return atoi(b);
}

char *chip_name(char *chip)
{
    if (!strncmp(chip, "rp2350w", 7)) return "RP2350 + Wi-Fi";
    if (!strncmp(chip, "rp2350", 6)) return "RP2350";
    if (!strncmp(chip, "rp2040w", 7)) return "RP2040 + Wi-Fi";
    if (!strncmp(chip, "rp2040", 6)) return "RP2040";
    return chip;
}

// the setting KEY from conf_key (or net settings from 1000)
int conf(char *key, char *out, int max, int base)
{
    char ln[200];
    int i;
    for (i = 0; conf_key(base + i, ln, sizeof ln); i++) {
        char *t = strchr(ln, '\t'), *e;
        if (!t) continue;
        *t = 0;
        if (strcmp(ln, key)) continue;
        e = strchr(t + 1, '\t');
        if (e) *e = 0;
        strncpy(out, t + 1, max - 1);
        out[max - 1] = 0;
        return 1;
    }
    out[0] = 0;
    return 0;
}

int count_packages(void)
{
    FILE *f = fopen("/bin/pkg/installed.txt", "r");
    char ln[80];
    int n = 0;
    if (!f) return 0;
    while (fgets(ln, sizeof ln, f)) if (ln[0] != '#' && ln[0] > ' ') n++;
    fclose(f);
    return n;
}

void gather(void)
{
    char host[40], chip[32], ver[16], a[40], b[40], ssid[40];
    int up, ramt, ramf, sdt, sdf, mhz, temp, radio, v[3], bat;
    if (!conf("hostname", host, sizeof host, 1000)) strcpy(host, "picocalc");
    sysinfo("version", ver, sizeof ver);
    sysinfo("chip", chip, sizeof chip);
    sprintf(lines[nlines++], "%s", "");               // the title, drawn specially
    add("OS", "CalcIDE %s", ver);
    add("Chip", "%s", chip_name(chip));
    mhz = info("cpu_khz") / 1000;
    temp = cpu_temp();
    radio = info("radio_khz");
    if (temp > -40 && temp < 150) add("CPU", "%d MHz, %d C", mhz, temp);
    else add("CPU", "%d MHz", mhz);
    ramt = info("ram_total");
    ramf = info("ram_free");
    add("Memory", "%d / %d KB", ramt - ramf, ramt);
    sdt = info("sd_total");
    sdf = info("sd_free");
    if (sdt > 0) {
        if (sdt >= 2048) add("SD", "%d.%d/%d.%d GB free", sdf / 1024, sdf % 1024 * 10 / 1024, sdt / 1024, sdt % 1024 * 10 / 1024);
        else add("SD", "%d/%d MB free", sdf, sdt);
    } else add("SD", "none");
    up = info("uptime");
    if (up >= 3600) add("Uptime", "%dh %dm", up / 3600, up / 60 % 60);
    else if (up >= 60) add("Uptime", "%dm %ds", up / 60, up % 60);
    else add("Uptime", "%ds", up);
    add("Packages", "%d (pkg)", count_packages());
    add("Shell", "CalcIDE sh, cc %s", ver);
    conf("width", a, sizeof a, 0);
    add("Screen", "320x320, %d col", screen_cols());
    conf("fg", a, sizeof a, 0);
    conf("bg", b, sizeof b, 0);
    add("Colour", "%s on %s", a, b);
    if (show_net && info("wifi") > 0) {
        if (wifi_info(ssid, v) > 0) {
            char ip[20];
            net_ip(ip);
            add("Wi-Fi", "%s", ssid);
            add("IP", "%s", ip);
        } else add("Wi-Fi", "not connected");
        if (radio > 0) add("Radio SPI", "%d.%d MHz", radio / 1000, radio % 1000 / 100);
    }
    if (show_batt) {
        bat = battery();
        if (bat >= 0 && bat <= 100) add("Battery", "%d%%%s", bat, battery_charging() ? ", charging" : "");
    }
    {
        char d[40];
        if (date_str(d) > 0 && d[0]) { d[16] = 0; add("Date", "%s", d); }
    }
    strcpy(lines[0] + 16, host);
}

void blocks(int x, int y)
{
    int i;
    for (i = 0; i < 16; i++) {
        gotoxy(x + (i % 8) * 3, y + i / 8);
        textbackground(i);
        printf("   ");
    }
    textbackground(BLACK);
}

void logo_line(int i)
{
    char *s = logo[i];
    int j;
    for (j = 0; s[j]; j++) {
        int c = s[j];
        if (i >= 1 && i <= 3 && j >= 1 && j <= 9) textcolor(i == 2 && c != '|' ? BRIGHT_GREEN : GREEN);
        else if (c >= '0' && c <= '9') textcolor(BRIGHT_WHITE);
        else if (c == '/' || c == '*' || c == '-' || c == '+' || c == '=' || c == '.') textcolor(BRIGHT_YELLOW);
        else textcolor(accent);
        printf("%c", c);
    }
}

int main(int argc, char **argv)
{
    int i, y0, x, rows, n;
    read_settings();
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-n")) show_logo = 0;
        else if (!strcmp(argv[i], "-c")) { blocks(wherex(), wherey()); printf("\n\n"); return 0; }
        else { printf("usage: calcfetch [-n] [-c]\n"); return 1; }
    }
    gather();
    x = show_logo ? LOGO_W + 1 : 0;
    printf("\n");
    y0 = wherey();
    rows = nlines + 3;      // the lines, the rule, two rows of colours
    if (show_logo && rows < LOGO_H + 1) rows = LOGO_H + 1;
    for (i = 0; i < rows; i++) printf("\n");      // make room (the screen may scroll)
    y0 = wherey() - rows;
    if (y0 < 0) y0 = 0;
    if (show_logo)
        for (i = 0; logo[i]; i++) { gotoxy(0, y0 + i); logo_line(i); }
    // the title: calc@host, then a rule
    gotoxy(x, y0);
    textcolor(accent);
    printf("calc");
    textcolor(WHITE);
    printf("@");
    textcolor(accent);
    printf("%s", lines[0] + 16);
    gotoxy(x, y0 + 1);
    textcolor(WHITE);
    n = 5 + strlen(lines[0] + 16);
    for (i = 0; i < n; i++) printf("-");
    for (i = 1; i < nlines; i++) {
        int w = screen_cols() - x - 1;
        gotoxy(x, y0 + 1 + i);
        textcolor(accent);
        printf("%s", lines[i]);
        textcolor(WHITE);
        printf(": %.*s", w - (int)strlen(lines[i]) - 2 > 0 ? w - (int)strlen(lines[i]) - 2 : 0, lines[i] + 16);
    }
    blocks(x, y0 + nlines + 1);
    textcolor(WHITE);
    gotoxy(0, y0 + rows);
    return 0;
}

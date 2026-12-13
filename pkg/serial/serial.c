// serial - a terminal for talking to another board over UART.
//
//   serial [BAUD] [-p 0|1] [-x] [-l FILE]
//
// Wiring: the other board's TX to the PicoCalc's RX, its RX to our TX,
// and GND to GND. Use 3.3 V boards (or a level shifter for 5 V ones).
//   pins 0: TX GP0, RX GP1        pins 1: TX GP4, RX GP5
//
// What you type is sent; what arrives is shown. Keys:
//   F1 help   F2 speed   F3 text/hex   F4 local echo   F5 Enter sends
//   F6 log to a file on/off   F7 clear   Esc quit
// The settings are kept in /bin/settings/serial.cfg (settings app too).
#include <picocalc.h>
#define CFG "/bin/settings/serial.cfg"

int bauds[9] = {300, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200};
char *eols[3] = {"cr", "lf", "crlf"};
int baud = 9600, port = 0, eol = 1, echo = 0, hex = 0;
int col;                    // hex mode: bytes on this line
FILE *logf;
char logname[64] = "/files/serial.log";
int rx, tx;

void load(void)
{
    char line[80], k[16], v[40];
    FILE *f = fopen(CFG, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        v[0] = 0;
        if (sscanf(line, "%15s %39s", k, v) < 1) continue;
        if (!strcmp(k, "baud")) baud = atoi(v);
        else if (!strcmp(k, "port")) port = atoi(v) ? 1 : 0;
        else if (!strcmp(k, "eol")) eol = !strcmp(v, "cr") ? 0 : !strcmp(v, "crlf") ? 2 : 1;
        else if (!strcmp(k, "echo")) echo = atoi(v) != 0;
        else if (!strcmp(k, "view")) hex = !strcmp(v, "hex");
    }
    fclose(f);
}

void save(void)
{
    FILE *f;
    mkdir("/bin");
    mkdir("/bin/settings");
    if (!(f = fopen(CFG, "w"))) return;
    fprintf(f, "baud %d\nport %d\neol %s\necho %d\nview %s\n", baud, port, eols[eol], echo, hex ? "hex" : "text");
    fclose(f);
}

void note(char *fmt, char *s)
{
    if (col) { printf("\n"); col = 0; }
    textcolor(BRIGHT_CYAN);
    printf("[");
    printf(fmt, s);
    printf("]\n");
    textcolor(WHITE);
}

void status(void)
{
    char s[100];
    sprintf(s, "%d baud, TX GP%d RX GP%d, Enter sends %s, echo %s, %s%s", baud, port ? 4 : 0, port ? 5 : 1,
            eols[eol], echo ? "on" : "off", hex ? "hex" : "text", logf ? ", logging" : "");
    note("%s", s);
}

void help(void)
{
    note("%s", "F1 help  F2 speed  F3 text/hex  F4 echo  F5 Enter sends  F6 log  F7 clear  Esc quit");
}

int open_port(void)
{
    uart_close(port);
    if (uart_open(port, baud) < 0) { printf("serial: can't open the UART at %d baud\n", baud); return 0; }
    return 1;
}

void shown(int c, int mine)
{
    if (mine) textcolor(BRIGHT_YELLOW);
    if (hex) {
        printf("%02X ", c & 255);
        if (++col == 16 || (c == 10 && !mine)) { printf("\n"); col = 0; }
    } else if (c == 13) {
        // a CR on its own: ignore (CRLF shows as one line break)
    } else if (c == 10 || c == 9 || (c >= 32 && c < 127)) putchar(c);
    else if (c == 8) printf("\b \b");
    else { textcolor(GRAY); printf("<%02X>", c & 255); textcolor(mine ? BRIGHT_YELLOW : WHITE); }
    if (mine) textcolor(WHITE);
}

void send(int c)
{
    uart_putc(port, c);
    tx++;
    if (echo) shown(c, 1);
}

int main(int argc, char **argv)
{
    int i, c, k, n, quiet = 0;
    char buf[64];
    load();
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-p") && i + 1 < argc) port = atoi(argv[++i]) ? 1 : 0;
        else if (!strcmp(argv[i], "-x")) hex = 1;
        else if (!strcmp(argv[i], "-l") && i + 1 < argc) { strncpy(logname, argv[++i], 63); logf = fopen(logname, "a"); }
        else if (!strcmp(argv[i], "-q")) quiet = 1;
        else if (atoi(argv[i]) >= 300) baud = atoi(argv[i]);
        else { printf("usage: serial [BAUD] [-p 0|1] [-x] [-l FILE]\n"); return 1; }
    }
    if (!open_port()) return 1;
    if (!quiet) { status(); help(); }
    while (1) {
        n = uart_read(port, buf, 64);
        for (i = 0; i < n; i++) {
            shown(buf[i], 0);
            if (logf) fputc(buf[i], logf);
        }
        rx += n > 0 ? n : 0;
        if (n > 0) refresh();
        if (!kbhit()) { if (n <= 0) delay(5); continue; }
        k = getkey();
        if (k == KEY_ESC || k < 0) break;
        if (k == KEY_F1) help();
        else if (k == KEY_F2) {
            for (i = 0; i < 9 && bauds[i] != baud; i++) ;
            baud = bauds[(i + 1) % 9];
            open_port();
            status();
        } else if (k == KEY_F3) { hex = !hex; status(); }
        else if (k == KEY_F4) { echo = !echo; status(); }
        else if (k == KEY_F5) { eol = (eol + 1) % 3; status(); }
        else if (k == KEY_F6) {
            if (logf) { fclose(logf); logf = 0; note("log saved in %s", logname); }
            else if ((logf = fopen(logname, "a"))) note("logging to %s", logname);
            else note("can't write %s", logname);
        } else if (k == KEY_F7) { cls(); col = 0; }
        else if (k == KEY_ENTER) {
            if (eol != 1) send(13);
            if (eol != 0) send(10);
        } else if (k == KEY_BACKSPACE) send(8);
        else if (k < 256 && k > 0 && k < 0x80) send(k);
    }
    if (logf) fclose(logf);
    uart_close(port);
    save();
    if (col) printf("\n");
    printf("[%d bytes in, %d out]\n", rx, tx);
    return 0;
}

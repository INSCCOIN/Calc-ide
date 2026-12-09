/* xfer - USB file transfer, the PicoCalc side of tools/calcxfer.py.
 * Protocol: one command per line - HELLO, LS dir, GET path, PUT path size,
 * MKDIR path, RM path, BYE. Data blocks are 1024 bytes, checked with CRC32. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define BLOCK 1024
char buf[BLOCK];
char lsbuf[4096];
char in[256];
int inpos, inhave;

unsigned crc32(unsigned crc, char *p, int n)
{
    int i, k;
    crc = ~crc;
    for (i = 0; i < n; i++) {
        crc ^= p[i] & 255;
        for (k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320 & (0 - (crc & 1)));
    }
    return ~crc;
}

/* a byte from the PC; -1 after ms milliseconds of silence */
int getb(int ms)
{
    if (inpos >= inhave) {
        inhave = usb_read(in, sizeof in, ms);
        inpos = 0;
        if (inhave <= 0) { inhave = 0; return -1; }
    }
    return in[inpos++] & 255;
}

void say(char *s) { usb_write(s, strlen(s)); }

/* a command line: 1, or 0 when a key was pressed here */
int read_line(char *b, int cap)
{
    int n = 0, c;
    for (;;) {
        c = getb(50);
        if (c < 0) { if (kbhit()) { getkey(); return 0; } continue; }
        if (c == 13) continue;
        if (c == 10) { b[n] = 0; return 1; }
        if (n < cap - 1) b[n++] = c;
    }
}

void do_ls(char *arg)
{
    char *p, *e;
    int n = listdir(arg && *arg ? arg : "/", lsbuf, sizeof lsbuf);
    if (n < 0) { say("ERR cannot open directory\n"); return; }
    /* listdir gives "D SIZE NAME" lines: the protocol uses the same form */
    say(lsbuf);
    say("END\n");
}

void do_get(char *arg)
{
    char line[64];
    FILE *f;
    int size, n;
    unsigned crc = 0;
    if (!arg || !(f = fopen(arg, "r"))) { say("ERR cannot open file\n"); return; }
    fseek(f, 0, 2); size = ftell(f); fseek(f, 0, 0);
    sprintf(line, "OK %d\n", size); say(line);
    while (size > 0 && (n = fread(buf, 1, size > BLOCK ? BLOCK : size, f)) > 0) {
        usb_write(buf, n);
        crc = crc32(crc, buf, n);
        size -= n;
    }
    fclose(f);
    if (size > 0) {             /* a short read: pad, the CRC will disagree */
        memset(buf, 0, BLOCK);
        while (size > 0) { n = size > BLOCK ? BLOCK : size; usb_write(buf, n); size -= n; }
    }
    sprintf(line, "CRC %08x\n", crc); say(line);
    printf("sent %s\n", arg);
}

void do_put(char *arg)
{
    char line[64], *sp = arg ? strrchr(arg, ' ') : 0;
    FILE *f;
    int size, ok = 1;
    unsigned crc = 0;
    if (!sp) { say("ERR usage: PUT path size\n"); return; }
    *sp = 0;
    size = atoi(sp + 1);
    if (size < 0) { say("ERR bad size\n"); return; }
    if (!(f = fopen(arg, "w"))) { say("ERR cannot create file\n"); return; }
    say("OK\n");
    while (size > 0) {
        int want = size > BLOCK ? BLOCK : size, got = 0, c;
        while (got < want) {
            if ((c = getb(3000)) < 0) break;
            buf[got++] = c;
        }
        if (got < want) { ok = 0; break; }
        if (ok && fwrite(buf, 1, got, f) != got) ok = -1;
        crc = crc32(crc, buf, got);
        size -= got;
        say("A\n");
    }
    fclose(f);
    if (ok == 0) { remove(arg); printf("xfer: %s timed out\n", arg); return; }
    if (ok < 0) { say("ERR write failed (disk full?)\n"); return; }
    sprintf(line, "OK %08x\n", crc); say(line);
    printf("received %s\n", arg);
}

int main(void)
{
    char line[300], *arg;
    printf("USB file transfer is on. On the PC run:\n  python3 calcxfer.py PORT ls /\nPress any key here to stop.\n");
    while (read_line(line, sizeof line)) {
        arg = strchr(line, ' ');
        if (arg) *arg++ = 0;
        if (!strcmp(line, "HELLO")) say("OK CalcIDE xfer 1.0\n");
        else if (!strcmp(line, "PIN")) say("OK\n");
        else if (!strcmp(line, "LS")) do_ls(arg);
        else if (!strcmp(line, "GET")) do_get(arg);
        else if (!strcmp(line, "PUT")) do_put(arg);
        else if (!strcmp(line, "MKDIR")) say(arg && !mkdir(arg) ? "OK\n" : "ERR cannot make directory\n");
        else if (!strcmp(line, "RM")) say(arg && !remove(arg) ? "OK\n" : "ERR cannot remove\n");
        else if (!strcmp(line, "BYE")) { say("OK\n"); break; }
        else if (line[0]) say("ERR unknown command\n");
    }
    printf("USB file transfer is off.\n");
    return 0;
}

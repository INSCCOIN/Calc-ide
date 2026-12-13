// ftp - an FTP server, to copy files between the SD card and a PC over Wi-Fi.
//
//   ftp            start it; the screen says the address and password
//
// On the PC use FileZilla, Windows Explorer (type ftp://ADDRESS in the
// address bar) or the ftp command. One PC at a time; passive mode (and
// active mode, for Windows' ftp command). Esc on the PicoCalc stops it.
// The user name, password and port are in settings (Package: ftp).
#include <picocalc.h>
#define CFG "/bin/settings/ftp.cfg"
#define BUFSZ 4096

char user[32] = "pico", pass[32];
int port = 21, ro;
char ip[16];
int ctl = -1, lst = -1;           // the PC's control connection; the listener
int pasv = -1;                    // a passive-mode listener waiting for the data connection
char act_host[20]; int act_port;  // active mode: where to connect
char cwd[200] = "/";
char rnfr[200];
int logged, rest, ascii;
char *buf;
int bytes_in, bytes_out, files_in, files_out;
int next_dport = 50000;

void load(void)
{
    char line[100], k[16], v[64];
    FILE *f = fopen(CFG, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        v[0] = 0;
        if (sscanf(line, "%15s %63s", k, v) < 1) continue;
        if (!strcmp(k, "user") && v[0]) strncpy(user, v, 31);
        else if (!strcmp(k, "pass")) strncpy(pass, v, 31);
        else if (!strcmp(k, "port") && atoi(v) > 0) port = atoi(v);
        else if (!strcmp(k, "ro")) ro = atoi(v) != 0;
    }
    fclose(f);
}

// ---- the screen: a few lines about the server, then a log ----

void say(char *fmt, char *a)
{
    char s[120];
    sprintf(s, fmt, a);
    printf("%.*s\n", screen_cols() - 1, s);
    refresh();
}

void banner(void)
{
    cls();
    textcolor(BRIGHT_CYAN);
    printf("FTP server   (Esc stops it)\n");
    textcolor(WHITE);
    printf("Address:   ");
    textcolor(BRIGHT_YELLOW);
    if (port == 21) printf("ftp://%s\n", ip); else printf("ftp://%s:%d\n", ip, port);
    textcolor(WHITE);
    printf("User:      %s\nPassword:  %s\n", user, pass);
    if (ro) printf("Read only: the PC can copy files off, not on\n");
    printf("\n");
}

// ---- replies ----

void reply(char *s)
{
    net_puts(ctl, s);
    net_puts(ctl, "\r\n");
}

void reply_n(int code, char *fmt, char *a)
{
    char s[300];
    sprintf(s, "%d ", code);
    sprintf(s + strlen(s), fmt, a);
    reply(s);
}

// ---- paths: everything the PC sends is relative to cwd ----

void join(char *out, char *name)
{
    char tmp[400], *parts[40], *p;
    int n = 0, i;
    if (name[0] == '/') strncpy(tmp, name, 399);
    else { strcpy(tmp, cwd); strcat(tmp, "/"); strncat(tmp, name, 399 - strlen(tmp)); }
    tmp[399] = 0;
    for (p = strtok(tmp, "/"); p; p = strtok(0, "/")) {
        if (!strcmp(p, ".")) continue;
        if (!strcmp(p, "..")) { if (n) n--; continue; }
        if (n < 40) parts[n++] = p;
    }
    out[0] = 0;
    for (i = 0; i < n; i++) { strcat(out, "/"); strncat(out, parts[i], 198 - strlen(out)); }
    if (!out[0]) strcpy(out, "/");
}

int is_dir(char *p)
{
    int info[2];
    if (!strcmp(p, "/")) return 1;
    return stat_path(p, info) && info[0];
}

// ---- the data connection ----

int open_data(void)
{
    int h;
    if (pasv >= 0) {
        h = net_accept(pasv, 10000);
        net_close(pasv);
        pasv = -1;
        return h;
    }
    if (act_port) {
        h = net_connect(act_host, act_port);
        act_port = 0;
        return h;
    }
    return -1;
}

int start_data(char *what)
{
    int h;
    reply_n(150, "Opening data connection for %s", what);
    h = open_data();
    if (h < 0) reply("425 Can't open the data connection");
    return h;
}

void send_list(char *arg, int names_only)
{
    char path[200], line[300], *p, *q;
    int h, n, isdir, size;
    char *dbuf;
    while (arg && arg[0] == '-') { arg = strchr(arg, ' '); if (arg) arg++; }    // ls options like -la
    join(path, arg && arg[0] ? arg : ".");
    dbuf = malloc(12000);
    if (!dbuf) { reply("451 Out of memory"); return; }
    n = listdir(path, dbuf, 12000);
    if (n < 0) { free(dbuf); reply_n(550, "%s: no such folder", path); return; }
    if ((h = start_data("the file list")) < 0) { free(dbuf); return; }
    for (p = dbuf; *p; p = q) {
        q = strchr(p, '\n');
        if (q) *q++ = 0; else q = p + strlen(p);
        isdir = p[0] == 'D';
        size = atoi(p + 2);
        p = strchr(p + 2, ' ');
        if (!p) continue;
        p++;
        if (names_only) sprintf(line, "%s\r\n", p);
        else sprintf(line, "%s 1 pico pico %10d Jan  1  2026 %s\r\n", isdir ? "drwxr-xr-x" : "-rw-r--r--", size, p);
        net_puts(h, line);
    }
    net_close(h);
    free(dbuf);
    reply("226 Done");
}

void send_file(char *arg)
{
    char path[200];
    FILE *f;
    int h, n, total = 0, t0 = millis();
    join(path, arg);
    if (is_dir(path) || !(f = fopen(path, "rb"))) { reply_n(550, "%s: no such file", path); rest = 0; return; }
    if (rest) { fseek(f, rest, 0); rest = 0; }
    if ((h = start_data(path)) < 0) { fclose(f); return; }
    while ((n = fread(buf, 1, BUFSZ, f)) > 0) {
        if (net_send(h, buf, n) != n) { net_close(h); fclose(f); reply("426 The transfer was cut off"); return; }
        total += n;
    }
    fclose(f);
    net_close(h);
    bytes_out += total;
    files_out++;
    sprintf(buf, "  sent %s (%d KB, %d KB/s)", path, total / 1024, total / (millis() - t0 + 1));
    say("%s", buf);
    reply("226 Done");
}

void recv_file(char *arg, int append)
{
    char path[200];
    FILE *f;
    int h, n, total = 0, t0 = millis(), bad = 0;
    if (ro) { reply("550 This server is read only"); return; }
    join(path, arg);
    if (is_dir(path) || !(f = fopen(path, append ? "ab" : "wb"))) { reply_n(550, "%s: can't write it", path); return; }
    if ((h = start_data(path)) < 0) { fclose(f); return; }
    while ((n = net_recv(h, buf, BUFSZ, 15000)) > 0) {
        if (fwrite(buf, 1, n, f) != n) { bad = 1; break; }
        total += n;
    }
    fclose(f);
    net_close(h);
    if (bad) { reply("552 The SD card is full"); return; }
    if (n == NET_TIMEOUT) { reply("426 The PC stopped sending"); return; }
    bytes_in += total;
    files_in++;
    sprintf(buf, "  got %s (%d KB, %d KB/s)", path, total / 1024, total / (millis() - t0 + 1));
    say("%s", buf);
    reply("226 Done");
}

void do_pasv(int extended)
{
    char s[80], dots[16];
    int i, tries;
    if (pasv >= 0) { net_close(pasv); pasv = -1; }
    for (tries = 0; tries < 20 && pasv < 0; tries++) {
        pasv = net_listen(next_dport);
        if (pasv < 0) next_dport = next_dport >= 50099 ? 50000 : next_dport + 1;
    }
    if (pasv < 0) { reply("425 Can't listen for the data connection"); return; }
    if (extended) sprintf(s, "229 Entering Extended Passive Mode (|||%d|)", next_dport);
    else {
        strcpy(dots, ip);
        for (i = 0; dots[i]; i++) if (dots[i] == '.') dots[i] = ',';
        sprintf(s, "227 Entering Passive Mode (%s,%d,%d)", dots, next_dport / 256, next_dport % 256);
    }
    next_dport = next_dport >= 50099 ? 50000 : next_dport + 1;
    reply(s);
}

void do_port(char *arg)
{
    int a, b, c, d, p1, p2;
    if (sscanf(arg, "%d,%d,%d,%d,%d,%d", &a, &b, &c, &d, &p1, &p2) != 6) { reply("501 Bad PORT"); return; }
    sprintf(act_host, "%d.%d.%d.%d", a, b, c, d);
    act_port = p1 * 256 + p2;
    if (pasv >= 0) { net_close(pasv); pasv = -1; }
    reply("200 PORT ok");
}

// one command from the PC; 0 when it said QUIT
int command(char *line)
{
    char cmd[8], *arg, path[200];
    int i, info[2];
    for (i = 0; i < 7 && line[i] && line[i] != ' '; i++) cmd[i] = toupper(line[i]);
    cmd[i] = 0;
    arg = line + i;
    while (*arg == ' ') arg++;
    if (!strcmp(cmd, "USER")) { logged = 0; reply("331 Password, please"); return 1; }
    if (!strcmp(cmd, "PASS")) {
        if (!strcmp(arg, pass)) { logged = 1; reply("230 Logged in"); say("%s", "  logged in"); }
        else { reply("530 Wrong password"); say("%s", "  wrong password"); delay(1000); }
        return 1;
    }
    if (!strcmp(cmd, "QUIT")) { reply("221 Bye"); return 0; }
    if (!strcmp(cmd, "NOOP")) { reply("200 OK"); return 1; }
    if (!strcmp(cmd, "SYST")) { reply("215 UNIX Type: L8"); return 1; }
    if (!strcmp(cmd, "FEAT")) { reply("211-Features:"); reply(" PASV"); reply(" EPSV"); reply(" SIZE"); reply(" REST STREAM"); reply(" UTF8"); reply("211 End"); return 1; }
    if (!strcmp(cmd, "OPTS")) { reply("200 OK"); return 1; }
    if (!logged) { reply("530 Log in first"); return 1; }
    if (!strcmp(cmd, "PWD") || !strcmp(cmd, "XPWD")) { reply_n(257, "\"%s\" is the current folder", cwd); return 1; }
    if (!strcmp(cmd, "CWD") || !strcmp(cmd, "XCWD") || !strcmp(cmd, "CDUP") || !strcmp(cmd, "XCUP")) {
        join(path, cmd[1] == 'D' || cmd[2] == 'U' ? ".." : arg);
        if (!is_dir(path)) { reply_n(550, "%s: no such folder", path); return 1; }
        strcpy(cwd, path);
        reply_n(250, "Now in %s", cwd);
        return 1;
    }
    if (!strcmp(cmd, "TYPE")) { ascii = toupper(arg[0]) == 'A'; reply("200 OK"); return 1; }
    if (!strcmp(cmd, "MODE") || !strcmp(cmd, "STRU")) { reply("200 OK"); return 1; }
    if (!strcmp(cmd, "PASV")) { do_pasv(0); return 1; }
    if (!strcmp(cmd, "EPSV")) { do_pasv(1); return 1; }
    if (!strcmp(cmd, "PORT")) { do_port(arg); return 1; }
    if (!strcmp(cmd, "LIST")) { send_list(arg, 0); return 1; }
    if (!strcmp(cmd, "NLST")) { send_list(arg, 1); return 1; }
    if (!strcmp(cmd, "REST")) { rest = atoi(arg); reply("350 OK"); return 1; }
    if (!strcmp(cmd, "RETR")) { send_file(arg); return 1; }
    if (!strcmp(cmd, "STOR")) { recv_file(arg, 0); return 1; }
    if (!strcmp(cmd, "APPE")) { recv_file(arg, 1); return 1; }
    if (!strcmp(cmd, "SIZE")) {
        join(path, arg);
        if (stat_path(path, info) && !info[0]) { sprintf(path, "213 %d", info[1]); reply(path); }
        else reply("550 No such file");
        return 1;
    }
    if (ro && (!strcmp(cmd, "DELE") || !strcmp(cmd, "MKD") || !strcmp(cmd, "XMKD") || !strcmp(cmd, "RMD")
               || !strcmp(cmd, "XRMD") || !strcmp(cmd, "RNFR") || !strcmp(cmd, "RNTO"))) {
        reply("550 This server is read only");
        return 1;
    }
    if (!strcmp(cmd, "DELE") || !strcmp(cmd, "RMD") || !strcmp(cmd, "XRMD")) {
        join(path, arg);
        if (remove(path) == 0) { reply("250 Deleted"); say("  deleted %s", path); }
        else reply_n(550, "%s: can't delete it (a folder must be empty)", path);
        return 1;
    }
    if (!strcmp(cmd, "MKD") || !strcmp(cmd, "XMKD")) {
        join(path, arg);
        if (mkdir(path) == 0 || is_dir(path)) reply_n(257, "\"%s\" made", path);
        else reply_n(550, "%s: can't make it", path);
        return 1;
    }
    if (!strcmp(cmd, "RNFR")) {
        join(rnfr, arg);
        if (stat_path(rnfr, info)) reply("350 And the new name?");
        else { rnfr[0] = 0; reply("550 No such file"); }
        return 1;
    }
    if (!strcmp(cmd, "RNTO")) {
        join(path, arg);
        if (rnfr[0] && rename(rnfr, path) == 0) { reply("250 Renamed"); say("  renamed to %s", path); }
        else reply("550 Can't rename it");
        rnfr[0] = 0;
        return 1;
    }
    reply_n(502, "%s is not supported", cmd);
    return 1;
}

void session(void)
{
    char line[300];
    int n, k;
    say("%s", "PC connected");
    reply("220 PicoCalc FTP server ready");
    strcpy(cwd, "/");
    logged = 0;
    while (1) {
        n = net_gets(ctl, line, sizeof line, 500);
        if (n == NET_TIMEOUT || n == 0) {
            if (kbhit()) { k = getkey(); if (k == KEY_ESC) { reply("421 The PicoCalc stopped the server"); break; } }
            continue;
        }
        if (n < 0) break;
        if (!command(line)) break;
    }
    net_close(ctl);
    ctl = -1;
    if (pasv >= 0) { net_close(pasv); pasv = -1; }
    say("%s", "PC disconnected");
}

int main(int argc, char **argv)
{
    int k;
    load();
    if (argc > 1 && atoi(argv[1]) > 0) port = atoi(argv[1]);
    srand(millis());
    if (!pass[0]) sprintf(pass, "%06d", (rand() % 1000) * 1000 + rand() % 1000);
    if (!wifi_up()) { printf("ftp: no Wi-Fi (wifi join NAME first)\n"); return 1; }
    net_ip(ip);
    if ((lst = net_listen(port)) < 0) { printf("ftp: can't listen on port %d\n", port); return 1; }
    buf = malloc(BUFSZ);
    if (!buf) { printf("ftp: out of memory\n"); return 1; }
    banner();
    say("%s", "Waiting for a PC...");
    while (1) {
        ctl = net_accept(lst, 500);
        if (ctl >= 0) { session(); continue; }
        if (ctl != NET_TIMEOUT) break;
        if (kbhit()) { k = getkey(); if (k == KEY_ESC) break; }
    }
    net_close(lst);
    printf("\n%d files in (%d KB), %d out (%d KB)\n", files_in, bytes_in / 1024, files_out, bytes_out / 1024);
    return 0;
}

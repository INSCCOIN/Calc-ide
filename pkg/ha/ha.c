// ha.c - Home Assistant over MQTT: switch lights and plugs from the PicoCalc.
//   ha                 the device list: Up/Down pick, Enter toggles, Esc quits
//   ha on|off|toggle NAME
//   ha list            devices and their state
//   ha devices         where the device list is
// Broker settings: settings -> ha.  Devices: /bin/settings/ha-devices.txt,
// one per line: name | command topic | state topic
// (works with zigbee2mqtt, Tasmota, ESPHome or an HA "mqtt switch").
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <picocalc.h>

#define CFG "/bin/settings/ha.cfg"
#define DEV "/bin/settings/ha-devices.txt"
#define MAXD 24

char host[64] = "homeassistant.local";
int port = 1883;
char user[32], pass[48], id[24], on_word[16] = "ON", off_word[16] = "OFF";
int h = -1;
unsigned char pkt[1100];

char dname[MAXD][24], dcmd[MAXD][64], dstate[MAXD][64];
int dval[MAXD];        // -1 unknown, 0 off, 1 on
int ndev;

int nocase(char *a, char *b, int n)     // nocase
{
    while (n-- > 0) {
        int x = tolower(*a++), y = tolower(*b++);
        if (x != y) return x - y;
        if (!x) return 0;
    }
    return 0;
}

void trim(char *s)
{
    int n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == '\t')) s[--n] = 0;
    while (*s == ' ' || *s == '\t') memmove(s, s + 1, strlen(s));
}

void load(void)
{
    char line[160], k[16], *v, *a, *b;
    FILE *f = fopen(CFG, "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            trim(line);
            if (sscanf(line, "%15s", k) != 1) continue;
            v = line + strlen(k);
            while (*v == ' ') v++;
            if (!strcmp(k, "host")) strncpy(host, v, 63);
            else if (!strcmp(k, "port")) port = atoi(v);
            else if (!strcmp(k, "user")) strncpy(user, v, 31);
            else if (!strcmp(k, "pass")) strncpy(pass, v, 47);
            else if (!strcmp(k, "on") && *v) strncpy(on_word, v, 15);
            else if (!strcmp(k, "off") && *v) strncpy(off_word, v, 15);
        }
        fclose(f);
    }
    ndev = 0;
    f = fopen(DEV, "r");
    if (!f) return;
    while (ndev < MAXD && fgets(line, sizeof line, f)) {
        trim(line);
        if (!line[0] || line[0] == '#' || !(a = strchr(line, '|'))) continue;
        *a++ = 0;
        b = strchr(a, '|');
        if (b) *b++ = 0;
        trim(line);
        trim(a);
        strncpy(dname[ndev], line, 23);
        strncpy(dcmd[ndev], a, 63);
        dstate[ndev][0] = 0;
        if (b) { trim(b); strncpy(dstate[ndev], b, 63); }
        dval[ndev] = -1;
        ndev++;
    }
    fclose(f);
}

// --- packets ------------------------------------------------------------

int put_len(unsigned char *p, int n)          // MQTT "remaining length"
{
    int i = 0, b;
    do {
        b = n % 128;
        n /= 128;
        if (n) b |= 128;
        p[i++] = b;
    } while (n);
    return i;
}

int put_str(unsigned char *p, char *s)
{
    int n = strlen(s);
    p[0] = n >> 8;
    p[1] = n & 255;
    memcpy(p + 2, s, n);
    return n + 2;
}

int send_packet(int type, unsigned char *body, int n)
{
    unsigned char head[5];
    int k;
    head[0] = type;
    k = 1 + put_len(head + 1, n);
    if (net_send(h, head, k) != k) return 0;
    if (n && net_send(h, body, n) != n) return 0;
    return 1;
}

// read exactly n bytes; 0 on timeout or close
int read_all(unsigned char *buf, int n, int timeout)
{
    int got = 0, r;
    while (got < n) {
        r = net_recv(h, buf + got, n - got, timeout);
        if (r <= 0) return 0;
        got += r;
    }
    return 1;
}

// one packet: returns its type byte, -1 if none came in time, -2 if closed
int read_packet(int *len, int timeout)
{
    unsigned char b;
    int r, n = 0, mul = 1, i;
    r = net_recv(h, &b, 1, timeout);
    if (r == -1) return -1;
    if (r <= 0) return -2;
    int type = b;
    for (i = 0; i < 4; i++) {
        if (!read_all(&b, 1, 5000)) return -2;
        n += (b & 127) * mul;
        mul *= 128;
        if (!(b & 128)) break;
    }
    if (n > (int)sizeof pkt) {                  // too big: read and drop it
        while (n > 0) { int k = n > (int)sizeof pkt ? (int)sizeof pkt : n; if (!read_all(pkt, k, 5000)) return -2; n -= k; }
        *len = 0;
        return 0;
    }
    if (n && !read_all(pkt, n, 5000)) return -2;
    *len = n;
    return type;
}

int connect_broker(void)
{
    unsigned char body[200];
    int n = 0, flags = 2, len, t;
    char cid[24], err[80];
    if (id[0]) strcpy(cid, id);
    else sprintf(cid, "picocalc-%d", millis() % 100000);
        h = net_connect(host, port);
    if (h < 0) { net_error(err, sizeof err); printf("mqtt: %s\n", err); return 0; }
    n += put_str(body + n, "MQTT");
    body[n++] = 4;                              // protocol level 3.1.1
    if (user[0]) flags |= 0x80;
    if (pass[0]) flags |= 0x40;
    body[n++] = flags;
    body[n++] = 0;
    body[n++] = 60;                             // keep alive: 60 s
    n += put_str(body + n, cid);
    if (user[0]) n += put_str(body + n, user);
    if (pass[0]) n += put_str(body + n, pass);
    if (!send_packet(0x10, body, n)) { printf("mqtt: send failed\n"); return 0; }
    t = read_packet(&len, 8000);
    if (t != 0x20 || len < 2) { printf("mqtt: no answer from the broker\n"); return 0; }
    if (pkt[1]) {
        char *why[6] = {"", "wrong protocol version", "client id refused", "broker unavailable",
                        "bad user name or password", "not allowed"};
        printf("mqtt: refused: %s\n", pkt[1] < 6 ? why[pkt[1]] : "unknown reason");
        return 0;
    }
    return 1;
}


int publish(char *topic, char *msg)
{
    unsigned char body[200];
    int n = put_str(body, topic), len = strlen(msg);
    memcpy(body + n, msg, len);
    return send_packet(0x30, body, n + len);
}

// is a state payload "on"? handles plain ON/OFF and JSON {"state":"ON"}
int parse_state(char *p)
{
    char *s = strstr(p, "\"state\"");
    if (s) { s = strchr(s + 7, '"'); if (!s) return -1; p = s + 1; }
    while (*p == ' ') p++;
    if (!nocase(p, on_word, strlen(on_word)) || !nocase(p, "on", 2) || !strncmp(p, "1", 1) || !nocase(p, "true", 4)) return 1;
    if (!nocase(p, off_word, strlen(off_word)) || !nocase(p, "off", 3) || !strncmp(p, "0", 1) || !nocase(p, "false", 5)) return 0;
    return -1;
}

// subscribe to every state topic; returns 1 if the broker accepted
int sub_states(void)
{
    unsigned char body[1200];
    int n = 2, i, any = 0, len;
    body[0] = 0;
    body[1] = 1;
    for (i = 0; i < ndev; i++) {
        if (!dstate[i][0] || n + strlen(dstate[i]) + 3 > sizeof body) continue;
        n += put_str(body + n, dstate[i]);
        body[n++] = 0;
        any = 1;
    }
    if (!any) return 1;
    if (!send_packet(0x82, body, n)) return 0;
    return read_packet(&len, 8000) == 0x90;
}

// read incoming PUBLISH packets for up to ms; updates dval; returns 1 if one changed
int poll_states(int ms)
{
    int t, len, i, k, tl, changed = 0, start = millis();
    char topic[80], val[64];
    do {
        t = read_packet(&len, ms > 50 ? 50 : ms);
        if (t == -2) return changed;
        if (t < 0 || (t & 0xF0) != 0x30) continue;
        tl = pkt[0] * 256 + pkt[1];
        if (tl > 79) continue;
        memcpy(topic, pkt + 2, tl);
        topic[tl] = 0;
        k = 2 + tl;
        if ((t >> 1) & 3) k += 2;
        tl = len - k;
        if (tl > 63) tl = 63;
        if (tl < 0) tl = 0;
        memcpy(val, pkt + k, tl);
        val[tl] = 0;
        for (i = 0; i < ndev; i++)
            if (!strcmp(dstate[i], topic)) { int v = parse_state(val); if (v != dval[i]) { dval[i] = v; changed = 1; } }
    } while (millis() - start < ms);
    return changed;
}

int find(char *name)
{
    int i;
    for (i = 0; i < ndev; i++) if (!strcasecmp(dname[i], name)) return i;
    for (i = 0; i < ndev; i++) if (!nocase(dname[i], name, strlen(name))) return i;
    return -1;
}

void set_dev(int i, int v)
{
    publish(dcmd[i], v ? on_word : off_word);
    dval[i] = v;
}

void draw(int sel, char *msg)
{
    int i;
    cls();
    textcolor(BLACK);
    textbackground(CYAN);
    printf(" Home Assistant  %-22.22s ", host);
    textbackground(BLACK);
    printf("\n\n");
    for (i = 0; i < ndev; i++) {
        textcolor(i == sel ? BLACK : WHITE);
        textbackground(i == sel ? WHITE : BLACK);
        printf(" %-24.24s ", dname[i]);
        textbackground(BLACK);
        if (dval[i] == 1) { textcolor(BRIGHT_YELLOW); printf("[ ON  ]"); }
        else if (dval[i] == 0) { textcolor(GRAY); printf("[ off ]"); }
        else { textcolor(GRAY); printf("[  ?  ]"); }
        printf("\n");
    }
    if (!ndev) { textcolor(GRAY); printf(" no devices: see ha devices\n"); }
    textcolor(GRAY);
    printf("\n Enter toggle  1/0 on/off  A all off\n Esc quit   devices: ha devices\n");
    if (msg && msg[0]) { textcolor(BRIGHT_GREEN); printf("\n %s\n", msg); }
    textcolor(WHITE);
    refresh();
}

int ui(void)
{
    int sel = 0, k, i;
    char msg[60] = "";
    sub_states();
    poll_states(400);
    draw(sel, msg);
    for (;;) {
        k = inkey();
        if (!k) {
            if (poll_states(100)) draw(sel, msg);
            continue;
        }
        if (k == KEY_ESC || k == 'q') break;
        msg[0] = 0;
        if (k == KEY_UP && sel > 0) sel--;
        else if (k == KEY_DOWN && sel < ndev - 1) sel++;
        else if (ndev && (k == KEY_ENTER || k == '\r' || k == '\n' || k == ' ')) {
            set_dev(sel, dval[sel] != 1);
            sprintf(msg, "%.24s %s", dname[sel], dval[sel] ? "on" : "off");
        } else if (ndev && (k == '1' || k == '0')) {
            set_dev(sel, k == '1');
            sprintf(msg, "%.24s %s", dname[sel], dval[sel] ? "on" : "off");
        } else if (k == 'a' || k == 'A') {
            for (i = 0; i < ndev; i++) set_dev(i, 0);
            strcpy(msg, "all off");
        }
        poll_states(150);
        draw(sel, msg);
    }
    send_packet(0xE0, 0, 0);
    cls();
    return 0;
}

void make_devices(void)
{
    FILE *f = fopen(DEV, "r");
    if (f) { fclose(f); return; }
    mkdir("/bin");
    mkdir("/bin/settings");
    f = fopen(DEV, "w");
    if (!f) return;
    fprintf(f, "# ha devices: name | command topic | state topic (optional)\n");
    fprintf(f, "Desk lamp | home/desk_lamp/set | home/desk_lamp/state\n");
    fclose(f);
}

int main(int argc, char **argv)
{
    int i, rc = 0;
    make_devices();
    load();
    if (argc >= 2 && !strcmp(argv[1], "devices")) {
        printf("devices are listed in %s\nedit it with: edit %s\n", DEV, DEV);
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "list") && !(argc >= 3 && (!strcmp(argv[1], "on") || !strcmp(argv[1], "off") || !strcmp(argv[1], "toggle")))) {
        printf("usage: ha                 the device list\n       ha on|off|toggle NAME\n       ha list\n       ha devices\n");
        return 1;
    }
    if (argc >= 3) {
        char name[64] = "";
        for (i = 2; i < argc; i++) { if (i > 2) strcat(name, " "); strncat(name, argv[i], 60 - strlen(name)); }
        i = find(name);
        if (i < 0) { printf("ha: no device called %s (ha list)\n", name); return 1; }
        if (!connect_broker()) return 1;
        if (!strcmp(argv[1], "toggle")) {
            sub_states();
            poll_states(700);
            set_dev(i, dval[i] != 1);
        } else set_dev(i, !strcmp(argv[1], "on"));
        printf("%s %s\n", dname[i], dval[i] ? "on" : "off");
        send_packet(0xE0, 0, 0);
        net_close(h);
        return 0;
    }
    if (!connect_broker()) return 1;
    if (argc >= 2) {
        sub_states();
        poll_states(800);
        for (i = 0; i < ndev; i++)
            printf("%-24s %s\n", dname[i], dval[i] == 1 ? "on" : dval[i] == 0 ? "off" : "?");
        send_packet(0xE0, 0, 0);
    } else rc = ui();
    net_close(h);
    return rc;
}

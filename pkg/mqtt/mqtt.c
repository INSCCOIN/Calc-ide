// mqtt.c - an MQTT client: send and receive messages through a broker
// (Mosquitto, Home Assistant, ...). Needs Wi-Fi.
//   mqtt pub TOPIC MESSAGE [-r]     publish (-r: the broker keeps it)
//   mqtt sub TOPIC [TOPIC...]       print messages until Esc (+ and # work)
//   mqtt set host test.mosquitto.org   also: port, user, pass, id
//   mqtt                            show the settings
// Settings are kept in /bin/settings/mqtt.cfg.
#include <stdio.h>
#include <stdlib.h>
#include <picocalc.h>

#define CFG "/bin/settings/mqtt.cfg"

char host[64] = "test.mosquitto.org";
int port = 1883;
char user[32], pass[32], id[24];
int h = -1;
unsigned char pkt[1100];

void load(void)
{
    char line[100], k[16], v[80];
    FILE *f = fopen(CFG, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        v[0] = 0;
        if (sscanf(line, "%15s %79s", k, v) < 1) continue;
        if (!strcmp(k, "host")) strncpy(host, v, 63);
        else if (!strcmp(k, "port")) port = atoi(v);
        else if (!strcmp(k, "user")) strncpy(user, v, 31);
        else if (!strcmp(k, "pass")) strncpy(pass, v, 31);
        else if (!strcmp(k, "id")) strncpy(id, v, 23);
    }
    fclose(f);
}

int save(void)
{
    FILE *f;
    mkdir("/bin");
    mkdir("/bin/settings");
    if (!(f = fopen(CFG, "w"))) { printf("mqtt: cannot write %s\n", CFG); return 1; }
    fprintf(f, "host %s\nport %d\n", host, port);
    if (user[0]) fprintf(f, "user %s\n", user);
    if (pass[0]) fprintf(f, "pass %s\n", pass);
    if (id[0]) fprintf(f, "id %s\n", id);
    fclose(f);
    return 0;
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
    printf("connecting to %s:%d...\n", host, port);
    refresh();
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

int publish(char *topic, char *msg, int retain)
{
    int n = 0, len = strlen(msg);
    unsigned char *body = malloc(strlen(topic) + len + 4);
    if (!body) { printf("mqtt: message too long\n"); return 1; }
    n += put_str(body, topic);
    memcpy(body + n, msg, len);
    n += len;
    if (!send_packet(0x30 | (retain ? 1 : 0), body, n)) { free(body); printf("mqtt: send failed\n"); return 1; }
    free(body);
    send_packet(0xE0, 0, 0);                    // DISCONNECT
    printf("published to %s (%d bytes)%s\n", topic, len, retain ? ", retained" : "");
    return 0;
}

int subscribe(char **topics, int count)
{
    unsigned char body[300];
    int n = 0, i, len, t, k, tl, last = millis(), got = 0;
    char topic[128];
    body[n++] = 0;
    body[n++] = 1;                              // packet id 1
    for (i = 0; i < count; i++) {
        if (n + strlen(topics[i]) + 3 > sizeof body) break;
        n += put_str(body + n, topics[i]);
        body[n++] = 0;                          // QoS 0
    }
    if (!send_packet(0x82, body, n)) { printf("mqtt: send failed\n"); return 1; }
    t = read_packet(&len, 8000);
    if (t != 0x90) { printf("mqtt: the broker did not accept the subscription\n"); return 1; }
    if (len >= 3 && pkt[2] == 0x80) { printf("mqtt: subscription refused\n"); return 1; }
    textcolor(GRAY);
    printf("listening (Esc stops)\n");
    textcolor(WHITE);
    for (;;) {
        k = inkey();
        if (k == KEY_ESC || k == 'q') break;
        t = read_packet(&len, 100);
        if (t == -2) { printf("mqtt: the broker closed the connection\n"); return 1; }
        if (millis() - last > 30000) { send_packet(0xC0, 0, 0); last = millis(); }  // PINGREQ
        if (t < 0 || (t & 0xF0) != 0x30) continue;
        tl = pkt[0] * 256 + pkt[1];
        if (tl > 127) tl = 127;
        memcpy(topic, pkt + 2, tl);
        topic[tl] = 0;
        k = 2 + pkt[0] * 256 + pkt[1];
        if ((t >> 1) & 3) k += 2;               // QoS 1/2: a packet id
        textcolor(BRIGHT_CYAN);
        printf("%s", topic);
        textcolor(WHITE);
        printf(" %.*s\n", len - k, pkt + k);
        got++;
        refresh();
    }
    send_packet(0xE0, 0, 0);
    printf("%d message%s\n", got, got == 1 ? "" : "s");
    return 0;
}

void usage(void)
{
    printf("usage: mqtt pub TOPIC MESSAGE [-r]\n");
    printf("       mqtt sub TOPIC [TOPIC...]\n");
    printf("       mqtt set host|port|user|pass|id VALUE\n");
    printf("broker: %s:%d%s%s\n", host, port, user[0] ? " as " : "", user);
}

int main(int argc, char **argv)
{
    int rc, retain = 0, i;
    char msg[512];
    load();
    if (argc < 2) { usage(); return 0; }
    if (!strcmp(argv[1], "set") && argc == 4) {
        if (!strcmp(argv[2], "host")) strncpy(host, argv[3], 63);
        else if (!strcmp(argv[2], "port")) port = atoi(argv[3]);
        else if (!strcmp(argv[2], "user")) strncpy(user, argv[3], 31);
        else if (!strcmp(argv[2], "pass")) strncpy(pass, argv[3], 31);
        else if (!strcmp(argv[2], "id")) strncpy(id, argv[3], 23);
        else { usage(); return 1; }
        rc = save();
        if (!rc) printf("saved: %s %s\n", argv[2], strcmp(argv[2], "pass") ? argv[3] : "****");
        return rc;
    }
    if (!strcmp(argv[1], "pub") && argc >= 4) {
        msg[0] = 0;
        for (i = 3; i < argc; i++) {
            if (!strcmp(argv[i], "-r")) { retain = 1; continue; }
            if (strlen(msg) + strlen(argv[i]) + 2 >= sizeof msg) break;
            if (msg[0]) strcat(msg, " ");
            strcat(msg, argv[i]);
        }
        if (!connect_broker()) return 1;
        rc = publish(argv[2], msg, retain);
        net_close(h);
        return rc;
    }
    if (!strcmp(argv[1], "sub") && argc >= 3) {
        if (!connect_broker()) return 1;
        rc = subscribe(argv + 2, argc - 2);
        net_close(h);
        return rc;
    }
    usage();
    return 1;
}

// wifitool - Wi-Fi debugging tools for the Pico 2 W.
//
//   wifitool                 the same as wifitool doctor
//   wifitool status          network, signal, address, gateway
//   wifitool scan            networks by signal, and how crowded each channel is
//   wifitool signal [SECS]   a live signal meter (any key stops; 0 = until a key)
//   wifitool log FILE [SECS] [EVERY]   signal readings into a file, to walk around with
//   wifitool ping [HOST] [N] times to a host (the gateway if none), loss, jitter
//   wifitool dns NAME...     look names up and time it
//   wifitool port HOST PORT  can a TCP connection be made, and how fast
//   wifitool speed [URL]     download speed
//   wifitool doctor          check each step from the radio to HTTPS, with hints
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <picocalc.h>

char ssid[40];
int info[3];

void ipstr(int ip, char *out)
{
    sprintf(out, "%d.%d.%d.%d", (ip >> 24) & 255, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
}

// signal: a word and a bar
char *quality(int dbm)
{
    if (dbm >= -55) return "excellent";
    if (dbm >= -65) return "good";
    if (dbm >= -72) return "fair";
    if (dbm >= -80) return "weak";
    return "very weak";
}

void bar(int dbm, int width)
{
    int n = (dbm + 95) * width / 55, i;   // -95 dBm empty, -40 full
    if (n < 0) n = 0;
    if (n > width) n = width;
    textcolor(dbm >= -65 ? BRIGHT_GREEN : dbm >= -75 ? BRIGHT_YELLOW : BRIGHT_RED);
    printf("[");
    for (i = 0; i < width; i++) printf(i < n ? "#" : ".");
    printf("]");
    textcolor(WHITE);
}

void show_error(char *what)
{
    char e[120];
    net_error(e, sizeof e);
    textcolor(BRIGHT_RED);
    printf("%s: %s\n", what, e);
    textcolor(WHITE);
}

int joined(void) { return wifi_info(ssid, info); }

int status(void)
{
    char a[20], g[20];
    if (!joined()) {
        printf("Wi-Fi: not joined\n");
        printf("  wifi join NAME [PASS], or wifitool scan\n");
        return 1;
    }
    ipstr(info[1], a);
    ipstr(info[2], g);
    printf("network   %s\n", ssid);
    printf("signal    %d dBm, %s\n          ", info[0], quality(info[0]));
    bar(info[0], 20);
    printf("\naddress   %s\n", a);
    printf("gateway   %s\n", g);
    return 0;
}

typedef struct { int rssi, ch, secure; char name[34]; } Ap;
Ap aps[24];

int scan(void)
{
    static char buf[2048];
    int n, i, j, used[15];
    char *p = buf;
    printf("scanning...\n");
    n = wifi_scan(buf, sizeof buf);
    if (n < 0) { show_error("scan"); return 1; }
    for (i = 0; i < n && i < 24; i++) {
        char *e = strchr(p, '\n');
        if (e) *e = 0;
        aps[i].name[0] = 0;
        sscanf(p, "%d %d %d %33[^\n]", &aps[i].rssi, &aps[i].ch, &aps[i].secure, aps[i].name);
        p = e ? e + 1 : p + strlen(p);
    }
    n = i;
    for (i = 0; i < n; i++)                  // strongest first
        for (j = i + 1; j < n; j++)
            if (aps[j].rssi > aps[i].rssi) { Ap t = aps[i]; aps[i] = aps[j]; aps[j] = t; }
    joined();
    printf("%d network%s\n", n, n == 1 ? "" : "s");
    printf(" dBm  ch     name\n");
    for (i = 0; i < 15; i++) used[i] = 0;
    for (i = 0; i < n; i++) {
        textcolor(aps[i].rssi >= -65 ? BRIGHT_GREEN : aps[i].rssi >= -75 ? BRIGHT_YELLOW : BRIGHT_RED);
        printf("%4d", aps[i].rssi);
        textcolor(WHITE);
        printf("  %2d %s %s%s\n", aps[i].ch, aps[i].secure ? "lock" : "open", aps[i].name[0] ? aps[i].name : "(hidden)",
               ssid[0] && !strcmp(ssid, aps[i].name) ? "  <- joined" : "");
        if (aps[i].ch >= 1 && aps[i].ch <= 14) used[aps[i].ch]++;
    }
    printf("channels:");
    for (i = 1; i <= 13; i++) if (used[i]) printf(" %d:%d", i, used[i]);
    {
        int best = 1;
        if (used[6] < used[best]) best = 6;
        if (used[11] < used[best]) best = 11;
        printf("\nleast crowded of 1/6/11: %d\n", best);
    }
    return 0;
}

int signal_meter(int secs, char *logfile, int every)
{
    int t0 = millis(), n = 0, lo = 0, hi = -200, sum = 0, last = -1;
    FILE *f = 0;
    if (logfile) {
        f = fopen(logfile, "a");
        if (!f) { printf("cannot write %s\n", logfile); return 1; }
        printf("logging to %s every %d s (any key stops)\n", logfile, every);
    }
    if (!joined()) { printf("Wi-Fi: not joined\n"); if (f) fclose(f); return 1; }
    printf("%s - any key stops\n", ssid);
    for (;;) {
        int now = millis(), d;
        if (n && kbhit()) { getkey(); break; }
        if (n && secs > 0 && now - t0 >= secs * 1000) break;
        if (last >= 0 && now - last < (logfile ? every * 1000 : 500)) { delay(20); continue; }
        last = now;
        if (!wifi_info(ssid, info)) { printf("\nlost the network\n"); break; }
        d = info[0];
        n++;
        sum += d;
        if (n == 1 || d < lo) lo = d;
        if (d > hi) hi = d;
        if (f) {
            char ds[32];
            date_str(ds);
            fprintf(f, "%s %d dBm\n", ds, d);
        }
        printf("\r%4d dBm ", d);
        bar(d, 16);
        printf(" %-9s", quality(d));
    }
    if (f) fclose(f);
    if (n) printf("\n%d readings: min %d, avg %d, max %d dBm\n", n, lo, sum / n, hi);
    else printf("\n");
    return 0;
}

int pinger(char *host, int count)
{
    char g[20];
    int i, ok = 0, lo = 0, hi = 0, sum = 0, prev = -1, jit = 0;
    if (!wifi_up()) { show_error("Wi-Fi"); return 1; }
    if (!host) {
        joined();
        ipstr(info[2], g);
        host = g;
        printf("(the gateway)\n");
    }
    for (i = 0; i < count; i++) {
        int ms = ping(host);
        if (ms >= 0) {
            printf("%s: %d ms\n", host, ms);
            if (!ok || ms < lo) lo = ms;
            if (ms > hi) hi = ms;
            sum += ms;
            if (prev >= 0) jit += abs(ms - prev);
            prev = ms;
            ok++;
        } else show_error(host);
        if (kbhit()) { getkey(); count = i + 1; break; }
        if (i + 1 < count) delay(500);
    }
    printf("%d sent, %d answered, %d%% lost", count, ok, (count - ok) * 100 / count);
    if (ok) printf(", min %d avg %d max %d ms", lo, sum / ok, hi);
    if (ok > 1) printf(", jitter %d ms", jit / (ok - 1));
    printf("\n");
    return ok ? 0 : 1;
}

int dns(int argc, char **argv)
{
    int i, bad = 0;
    char ip[20];
    if (!wifi_up()) { show_error("Wi-Fi"); return 1; }
    for (i = 2; i < argc; i++) {
        int ms = dns_lookup(argv[i], ip);
        if (ms >= 0) printf("%s = %s (%d ms)\n", argv[i], ip, ms);
        else { show_error(argv[i]); bad = 1; }
    }
    return bad;
}

int port(char *host, int p)
{
    int t0, h;
    if (!wifi_up()) { show_error("Wi-Fi"); return 1; }
    t0 = millis();
    h = net_connect(host, p);
    if (h < 0) { show_error("connect"); return 1; }
    printf("%s port %d: open, connected in %d ms\n", host, p, millis() - t0);
    net_close(h);
    return 0;
}

int speed(char *url)
{
    char *tmp = "/bin/wifitool.tmp";
    int t0, n, ms;
    FILE *f;
    if (!wifi_up()) { show_error("Wi-Fi"); return 1; }
    printf("downloading %s\n", url);
    t0 = millis();
    n = http_get(url, tmp);
    ms = millis() - t0;
    if (n < 0) { show_error("download"); remove(tmp); return 1; }
    f = fopen(tmp, "r");
    n = f ? fsize(f) : 0;
    if (f) fclose(f);
    remove(tmp);
    if (ms < 1) ms = 1;
    printf("%d bytes in %d ms: %d KB/s\n", n, ms, n / ms * 1000 / 1024 + (n % ms) * 1000 / ms / 1024);
    return 0;
}

int step(int n, char *what, int ok, char *hint)
{
    printf("%d. %-22s ", n, what);
    if (ok) { textcolor(BRIGHT_GREEN); printf("ok\n"); }
    else { textcolor(BRIGHT_RED); printf("FAILED\n"); textcolor(BRIGHT_YELLOW); printf("   %s\n", hint); }
    textcolor(WHITE);
    return ok;
}

int doctor(void)
{
    static char buf[1024];
    char ip[20], g[20];
    int n, ms, h;
    printf("Wi-Fi doctor\n");
    n = wifi_scan(buf, sizeof buf);
    if (!step(1, "radio sees networks", n > 0, n < 0 ? "the radio did not start (is this a Pico 2 W?)" : "no networks in range")) return 1;
    if (!step(2, "joined a network", wifi_up(), "wifi join NAME [PASS] (or wifi auto with saved ones)")) return 1;
    joined();
    printf("   %s, %d dBm (%s)\n", ssid, info[0], quality(info[0]));
    if (info[0] < -78) printf("   the signal is weak: move closer to the router\n");
    ipstr(info[2], g);
    ms = ping(g);
    step(3, "gateway answers ping", ms >= 0, "the router does not answer; some routers block ping");
    if (ms >= 0) printf("   %s: %d ms\n", g, ms);
    ms = dns_lookup("example.com", ip);
    if (!step(4, "names resolve (DNS)", ms >= 0, "no DNS answer: the router has no internet, or blocks DNS")) return 1;
    printf("   example.com = %s (%d ms)\n", ip, ms);
    h = net_connect("example.com", 80);
    if (h >= 0) net_close(h);
    if (!step(5, "internet (TCP 80)", h >= 0, "connected locally but no internet")) return 1;
    h = tls_connect("example.com", 443);
    if (h >= 0) net_close(h);
    step(6, "HTTPS (TLS 443)", h >= 0, "check the clock (date sync) and certificates");
    if (h < 0) show_error("   tls");
    printf("done\n");
    return 0;
}

int main(int argc, char **argv)
{
    char *c = argc > 1 ? argv[1] : "doctor";
    if (!strcmp(c, "status")) return status();
    if (!strcmp(c, "scan")) return scan();
    if (!strcmp(c, "signal")) return signal_meter(argc > 2 ? atoi(argv[2]) : 0, 0, 0);
    if (!strcmp(c, "log") && argc > 2) return signal_meter(argc > 3 ? atoi(argv[3]) : 0, argv[2], argc > 4 && atoi(argv[4]) > 0 ? atoi(argv[4]) : 5);
    if (!strcmp(c, "ping")) return pinger(argc > 2 ? argv[2] : 0, argc > 3 && atoi(argv[3]) > 0 ? atoi(argv[3]) : 4);
    if (!strcmp(c, "dns") && argc > 2) return dns(argc, argv);
    if (!strcmp(c, "port") && argc > 3) return port(argv[2], atoi(argv[3]));
    if (!strcmp(c, "speed")) return speed(argc > 2 ? argv[2] : "http://example.com/");
    if (!strcmp(c, "doctor")) return doctor();
    printf("usage: wifitool [status|scan|signal [SECS]|log FILE [SECS] [EVERY]|\n"
           "        ping [HOST] [N]|dns NAME...|port HOST PORT|speed [URL]|doctor]\n");
    return 1;
}

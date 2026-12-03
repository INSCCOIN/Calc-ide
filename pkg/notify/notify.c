// notify.c - send yourself a phone notification, from the shell, scripts or cron.
//   notify MESSAGE            e.g. notify backup done
//   notify -t TITLE MESSAGE
//   notify test               send a test message
// Uses ntfy (https://ntfy.sh, free app for Android and iOS) or a webhook
// (Slack, Discord, Home Assistant, ...). Set it up in settings -> notify.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <picocalc.h>

#define CFG "/bin/settings/notify.cfg"

char service[16] = "ntfy", server[100] = "https://ntfy.sh", topic[64], webhook[200], token[100];
char body[700], req[1200], resp[256], err[120];

void load(void)
{
    char line[260], k[16], *v;
    FILE *f = fopen(CFG, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        int n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        if (sscanf(line, "%15s", k) != 1) continue;
        v = line + strlen(k);
        while (*v == ' ') v++;
        if (!strcmp(k, "service")) strncpy(service, v, 15);
        else if (!strcmp(k, "server")) strncpy(server, v, 99);
        else if (!strcmp(k, "topic")) strncpy(topic, v, 63);
        else if (!strcmp(k, "webhook")) strncpy(webhook, v, 199);
        else if (!strcmp(k, "token")) strncpy(token, v, 99);
    }
    fclose(f);
}

// JSON string escape
void json_str(char *dst, char *s, int cap)
{
    int n = strlen(dst);
    dst[n++] = '"';
    while (*s && n < cap - 8) {
        if (*s == '"' || *s == '\\') { dst[n++] = '\\'; dst[n++] = *s; }
        else if (*s == '\n') { dst[n++] = '\\'; dst[n++] = 'n'; }
        else if ((unsigned char)*s >= 32) dst[n++] = *s;
        s++;
    }
    dst[n++] = '"';
    dst[n] = 0;
}

// POST data to url; returns the HTTP status or -1
int post(char *url, char *type, char *title, char *data)
{
    char host[100], *p, *path;
    int port, tls, h, n, status = -1, got = 0, r;
    if (!strncmp(url, "https://", 8)) { tls = 1; port = 443; p = url + 8; }
    else if (!strncmp(url, "http://", 7)) { tls = 0; port = 80; p = url + 7; }
    else { printf("notify: bad URL %s\n", url); return -1; }
    n = 0;
    while (*p && *p != '/' && *p != ':' && n < 99) host[n++] = *p++;
    host[n] = 0;
    if (*p == ':') { port = atoi(p + 1); while (*p && *p != '/') p++; }
    path = *p ? p : "/";
    h = tls ? tls_connect(host, port) : net_connect(host, port);
    if (h < 0) { net_error(err, sizeof err); printf("notify: %s\n", err); return -1; }
    sprintf(req, "POST %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: CalcIDE-notify\r\nConnection: close\r\n"
                 "Content-Type: %s\r\nContent-Length: %d\r\n", path, host, type, (int)strlen(data));
    if (title && title[0]) sprintf(req + strlen(req), "Title: %s\r\n", title);
    if (token[0]) sprintf(req + strlen(req), "Authorization: Bearer %s\r\n", token);
    strcat(req, "\r\n");
    net_send(h, req, strlen(req));
    net_send(h, data, strlen(data));
    while (got < (int)sizeof resp - 1) {
        r = net_recv(h, resp + got, sizeof resp - 1 - got, 8000);
        if (r <= 0) break;
        got += r;
        resp[got] = 0;
        if (strstr(resp, "\r\n")) break;
    }
    resp[got] = 0;
    if (got > 9 && !strncmp(resp, "HTTP/", 5)) status = atoi(strchr(resp, ' ') + 1);
    net_close(h);
    return status;
}

int main(int argc, char **argv)
{
    char msg[400] = "", title[80] = "", url[200];
    int i, st;
    load();
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-t") && i + 1 < argc) { strncpy(title, argv[++i], 79); continue; }
        if (strlen(msg) + strlen(argv[i]) + 2 >= sizeof msg) break;
        if (msg[0]) strcat(msg, " ");
        strcat(msg, argv[i]);
    }
    if (!msg[0]) {
        printf("usage: notify [-t TITLE] MESSAGE\n       notify test\n");
        if (!strcmp(service, "webhook")) printf("sends to: %s\n", webhook[0] ? webhook : "(no webhook URL set)");
        else printf("sends to: %s/%s\n", server, topic[0] ? topic : "(no topic set)");
        printf("change it in: settings -> notify\n");
        return 1;
    }
    if (!strcmp(msg, "test")) { strcpy(msg, "Test message from the PicoCalc"); if (!title[0]) strcpy(title, "CalcIDE"); }
    if (!strcmp(service, "webhook")) {
        if (!webhook[0]) { printf("notify: no webhook URL; set it in settings -> notify\n"); return 1; }
        strcpy(body, "{\"text\":");
        json_str(body, msg, 300);
        strcat(body, ",\"content\":");
        json_str(body, msg, 620);
        if (title[0]) { strcat(body, ",\"title\":"); json_str(body, title, 690); }
        strcat(body, "}");
        st = post(webhook, "application/json", 0, body);
    } else {
        if (!topic[0]) { printf("notify: no ntfy topic; set it in settings -> notify\n"); return 1; }
        snprintf(url, sizeof url, "%s/%s", server, topic);
        strcpy(body, msg);
        st = post(url, "text/plain", title, body);
    }
    if (st < 0) return 1;
    if (st >= 200 && st < 300) { printf("sent\n"); return 0; }
    printf("notify: the server answered %d\n", st);
    return 1;
}

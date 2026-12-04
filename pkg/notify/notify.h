// notify.h - send a phone notification from any program:
//     #include <notify.h>
//     notify_send("Backup", "backup done");    // 0 if it was sent
// Installed to /include by the notify package; uses its settings
// (settings -> notify: ntfy topic or webhook URL). Every message is also
// added to /bin/settings/notify.log (shown on the httpd status page).
#ifndef NOTIFY_H
#define NOTIFY_H
#include <stdio.h>
#include <string.h>
#include <picocalc.h>

#define NT_CFG "/bin/settings/notify.cfg"
#define NT_LOG "/bin/settings/notify.log"

char nt_service[16] = "ntfy", nt_server[100] = "https://ntfy.sh", nt_topic[64], nt_webhook[200], nt_token[100];
char nt_err[120];
int nt_loaded;

void nt_load(void)
{
    char line[260], k[16], *v;
    FILE *f;
    if (nt_loaded) return;
    nt_loaded = 1;
    f = fopen(NT_CFG, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        int n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        if (sscanf(line, "%15s", k) != 1) continue;
        v = line + strlen(k);
        while (*v == ' ') v++;
        if (!strcmp(k, "service")) strncpy(nt_service, v, 15);
        else if (!strcmp(k, "server")) strncpy(nt_server, v, 99);
        else if (!strcmp(k, "topic")) strncpy(nt_topic, v, 63);
        else if (!strcmp(k, "webhook")) strncpy(nt_webhook, v, 199);
        else if (!strcmp(k, "token")) strncpy(nt_token, v, 99);
    }
    fclose(f);
}

// JSON string escape, appended to dst
void nt_json(char *dst, char *s, int cap)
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

// POST data to url; the HTTP status, or -1 (nt_err says why)
int nt_post(char *url, char *type, char *title, char *data)
{
    char host[100], *p, *path, req[1200], resp[256];
    int port, tls, h, n, status = -1, got = 0, r;
    if (!strncmp(url, "https://", 8)) { tls = 1; port = 443; p = url + 8; }
    else if (!strncmp(url, "http://", 7)) { tls = 0; port = 80; p = url + 7; }
    else { sprintf(nt_err, "bad URL %.80s", url); return -1; }
    n = 0;
    while (*p && *p != '/' && *p != ':' && n < 99) host[n++] = *p++;
    host[n] = 0;
    if (*p == ':') { port = atoi(p + 1); while (*p && *p != '/') p++; }
    path = *p ? p : "/";
    h = tls ? tls_connect(host, port) : net_connect(host, port);
    if (h < 0) { net_error(nt_err, sizeof nt_err); return -1; }
    sprintf(req, "POST %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: CalcIDE-notify\r\nConnection: close\r\n"
                 "Content-Type: %s\r\nContent-Length: %d\r\n", path, host, type, (int)strlen(data));
    if (title && title[0]) sprintf(req + strlen(req), "Title: %s\r\n", title);
    if (nt_token[0]) sprintf(req + strlen(req), "Authorization: Bearer %s\r\n", nt_token);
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
    else strcpy(nt_err, "no answer from the server");
    net_close(h);
    if (status >= 300) sprintf(nt_err, "the server answered %d", status);
    return status;
}

// adds a line to the log (kept under 8 KB)
void nt_log(char *title, char *msg, int ok)
{
    FILE *f = fopen(NT_LOG, "r");
    char when[32];
    int size = 0;
    if (f) { size = fsize(f); fclose(f); }
    if (size > 8192) {                          // keep the newer half
        char *all = malloc(size + 1), *cut;
        f = fopen(NT_LOG, "r");
        if (all && f) {
            size = fread(all, 1, size, f);
            all[size] = 0;
            fclose(f);
            f = 0;
            cut = strchr(all + size / 2, '\n');
            if (cut && (f = fopen(NT_LOG, "w"))) { fputs(cut + 1, f); fclose(f); }
            f = 0;
        }
        if (f) fclose(f);
        free(all);
    }
    mkdir("/bin");
    mkdir("/bin/settings");
    if (!date_str(when)) strcpy(when, "(no clock)      ");
    when[16] = 0;                               // YYYY-MM-DD HH:MM
    f = fopen(NT_LOG, "a");
    if (!f) return;
    fprintf(f, "%s %s%s%s%s\n", when, ok ? "" : "[not sent] ", title && title[0] ? title : "", title && title[0] ? ": " : "", msg);
    fclose(f);
}

// sends one message; 0 if it went, else nt_err says why
int notify_send(char *title, char *msg)
{
    char url[200], body[700];
    int st;
    nt_load();
    nt_err[0] = 0;
    if (!strcmp(nt_service, "webhook")) {
        if (!nt_webhook[0]) { strcpy(nt_err, "no webhook URL; set it in settings -> notify"); nt_log(title, msg, 0); return 1; }
        strcpy(body, "{\"text\":");
        nt_json(body, msg, 300);
        strcat(body, ",\"content\":");
        nt_json(body, msg, 620);
        if (title && title[0]) { strcat(body, ",\"title\":"); nt_json(body, title, 690); }
        strcat(body, "}");
        st = nt_post(nt_webhook, "application/json", 0, body);
    } else {
        if (!nt_topic[0]) { strcpy(nt_err, "no ntfy topic; set it in settings -> notify"); nt_log(title, msg, 0); return 1; }
        snprintf(url, sizeof url, "%s/%s", nt_server, nt_topic);
        strncpy(body, msg, 699);
        body[699] = 0;
        st = nt_post(url, "text/plain", title, body);
    }
    nt_log(title, msg, st >= 200 && st < 300);
    return st >= 200 && st < 300 ? 0 : 1;
}

#endif

// mail.c - send an email (send only), e.g. a log or a file to yourself.
//   mail MESSAGE...                  to the address in settings
//   mail -s SUBJECT -f FILE [MESSAGE]  FILE goes along as an attachment
//   mail -t someone@example.com ...  to someone else
//   mail test                        a test message
// Settings (settings -> mail): the SMTP server, port 465 with TLS (Gmail:
// smtp.gmail.com and an app password; most providers work the same way),
// user, password, From and To. Port 587 (STARTTLS) is not supported: use 465.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <picocalc.h>

#define CFG "/bin/settings/mail.cfg"

char server[80], user[80], pass[80], from[80], to[80], security[8] = "tls";
int port = 465, h = -1;
char line[512], err[120];

void load(void)
{
    char l[200], k[16], *v;
    FILE *f = fopen(CFG, "r");
    if (!f) return;
    while (fgets(l, sizeof l, f)) {
        int n = strlen(l);
        while (n && (l[n - 1] == '\n' || l[n - 1] == '\r')) l[--n] = 0;
        if (sscanf(l, "%15s", k) != 1) continue;
        v = l + strlen(k);
        while (*v == ' ') v++;
        if (!strcmp(k, "server")) strncpy(server, v, 79);
        else if (!strcmp(k, "port")) port = atoi(v);
        else if (!strcmp(k, "user")) strncpy(user, v, 79);
        else if (!strcmp(k, "pass")) strncpy(pass, v, 79);
        else if (!strcmp(k, "from")) strncpy(from, v, 79);
        else if (!strcmp(k, "to")) strncpy(to, v, 79);
        else if (!strcmp(k, "security")) strncpy(security, v, 7);
    }
    fclose(f);
}

char *B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

// base64 of n bytes into out (NUL terminated); returns its length
int b64(unsigned char *in, int n, char *out)
{
    int i, o = 0, v;
    for (i = 0; i < n; i += 3) {
        v = in[i] << 16;
        if (i + 1 < n) v |= in[i + 1] << 8;
        if (i + 2 < n) v |= in[i + 2];
        out[o++] = B64[(v >> 18) & 63];
        out[o++] = B64[(v >> 12) & 63];
        out[o++] = i + 1 < n ? B64[(v >> 6) & 63] : '=';
        out[o++] = i + 2 < n ? B64[v & 63] : '=';
    }
    out[o] = 0;
    return o;
}

int sendstr(char *s)
{
    int n = strlen(s);
    return net_send(h, s, n) == n;
}

// the server's reply code (the last line of a multi-line reply)
int reply(void)
{
    int n;
    for (;;) {
        n = net_gets(h, line, sizeof line, 15000);
        if (n < 0) { strcpy(err, "no answer from the server"); return -1; }
        if (strlen(line) < 4 || line[3] != '-') break;
    }
    return atoi(line);
}

// sends a command; 1 if the reply code is `want`
int cmd(char *c, int want)
{
    int r;
    if (c && (!sendstr(c) || !sendstr("\r\n"))) { strcpy(err, "the connection closed"); return 0; }
    r = reply();
    if (r != want) {
        if (r > 0) snprintf(err, sizeof err, "%.100s", line);
        return 0;
    }
    return 1;
}

char *base(char *p)
{
    char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

int send_mail(char *rcpt, char *subject, char *msg, char *file)
{
    char buf[300], enc[420], date[24];
    unsigned char raw[228];
    FILE *f = 0;
    int n, i;
    if (!server[0] || !from[0]) { strcpy(err, "set the server and From address in settings -> mail"); return 0; }
    if (file && !(f = fopen(file, "rb"))) { snprintf(err, sizeof err, "cannot read %s", file); return 0; }
    printf("connecting to %s:%d...\n", server, port);
    refresh();
    h = strcmp(security, "none") ? tls_connect(server, port) : net_connect(server, port);
    if (h < 0) { net_error(err, sizeof err); if (f) fclose(f); return 0; }
    if (!cmd(0, 220) || !cmd("EHLO picocalc", 250)) goto fail;
    if (user[0]) {
        if (!cmd("AUTH LOGIN", 334)) goto fail;
        b64(user, strlen(user), enc);
        if (!cmd(enc, 334)) goto fail;
        b64(pass, strlen(pass), enc);
        if (!cmd(enc, 235)) { strcpy(err, "the server did not accept the user name or password"); goto fail; }
    }
    sprintf(buf, "MAIL FROM:<%s>", from);
    if (!cmd(buf, 250)) goto fail;
    sprintf(buf, "RCPT TO:<%s>", rcpt);
    if (!cmd(buf, 250) && atoi(line) != 251) goto fail;
    if (!cmd("DATA", 354)) goto fail;
    sprintf(buf, "From: PicoCalc <%s>\r\nTo: <%s>\r\nSubject: %s\r\nMIME-Version: 1.0\r\nX-Mailer: CalcIDE mail\r\n", from, rcpt, subject);
    sendstr(buf);
    if (date_str(date)) { sprintf(buf, "X-PicoCalc-Time: %s\r\n", date); sendstr(buf); }
    if (f) sendstr("Content-Type: multipart/mixed; boundary=\"calcide-part\"\r\n\r\n--calcide-part\r\n");
    sendstr("Content-Type: text/plain; charset=utf-8\r\n\r\n");
    {   // the message, with lines starting with . doubled
        char *p = msg;
        while (*p) {
            char *nl = strchr(p, '\n');
            int len = nl ? nl - p : strlen(p);
            if (*p == '.') sendstr(".");
            net_send(h, p, len);
            sendstr("\r\n");
            p += len;
            if (*p == '\n') p++;
        }
    }
    if (f) {
        sprintf(buf, "\r\n--calcide-part\r\nContent-Type: application/octet-stream; name=\"%s\"\r\n"
                     "Content-Transfer-Encoding: base64\r\nContent-Disposition: attachment; filename=\"%s\"\r\n\r\n",
                base(file), base(file));
        sendstr(buf);
        while ((n = fread(raw, 1, 57, f)) > 0) {    // 57 bytes = one 76-character line
            b64(raw, n, enc);
            sendstr(enc);
            sendstr("\r\n");
        }
        fclose(f);
        f = 0;
        sendstr("--calcide-part--\r\n");
    }
    if (!cmd(".", 250)) goto fail;
    cmd("QUIT", 221);
    net_close(h);
    return 1;
  fail:
    if (f) fclose(f);
    if (h >= 0) net_close(h);
    if (!err[0]) snprintf(err, sizeof err, "%.100s", line);
    return 0;
}

int main(int argc, char **argv)
{
    char subject[100] = "From the PicoCalc", msg[600] = "", *file = 0, *rcpt;
    int i;
    load();
    rcpt = to;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc) strncpy(subject, argv[++i], 99);
        else if (!strcmp(argv[i], "-f") && i + 1 < argc) file = argv[++i];
        else if (!strcmp(argv[i], "-t") && i + 1 < argc) rcpt = argv[++i];
        else {
            if (strlen(msg) + strlen(argv[i]) + 2 >= sizeof msg) break;
            if (msg[0]) strcat(msg, " ");
            strcat(msg, argv[i]);
        }
    }
    if (!msg[0] && !file) {
        printf("usage: mail [-s SUBJECT] [-f FILE] [-t TO] MESSAGE\n       mail test\n");
        printf("server: %s:%d %s, to: %s\n", server[0] ? server : "(not set)", port, security, to[0] ? to : "(not set)");
        printf("settings -> mail\n");
        return 1;
    }
    if (!strcmp(msg, "test")) { strcpy(msg, "A test message from the PicoCalc."); strcpy(subject, "CalcIDE test"); }
    if (!msg[0]) sprintf(msg, "%s is attached.", base(file));
    if (!rcpt[0]) { printf("mail: who to? set To in settings -> mail, or -t ADDRESS\n"); return 1; }
    if (!send_mail(rcpt, subject, msg, file)) { printf("mail: %s\n", err); return 1; }
    printf("sent to %s\n", rcpt);
    return 0;
}

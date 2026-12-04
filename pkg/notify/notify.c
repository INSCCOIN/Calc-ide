// notify.c - send yourself a phone notification, from the shell, scripts or cron.
//   notify MESSAGE            e.g. notify backup done
//   notify -t TITLE MESSAGE
//   notify test               send a test message
//   notify log                the messages sent lately
// Uses ntfy (https://ntfy.sh, free app for Android and iOS) or a webhook
// (Slack, Discord, Home Assistant, ...). Set it up in settings -> notify.
// Programs can send too: #include <notify.h>, then notify_send(title, msg).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <picocalc.h>
#include "notify.h"

int main(int argc, char **argv)
{
    char msg[400] = "", title[80] = "", line[200];
    int i;
    FILE *f;
    nt_load();
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-t") && i + 1 < argc) { strncpy(title, argv[++i], 79); continue; }
        if (strlen(msg) + strlen(argv[i]) + 2 >= sizeof msg) break;
        if (msg[0]) strcat(msg, " ");
        strcat(msg, argv[i]);
    }
    if (!msg[0]) {
        printf("usage: notify [-t TITLE] MESSAGE\n       notify test | notify log\n");
        if (!strcmp(nt_service, "webhook")) printf("sends to: %s\n", nt_webhook[0] ? nt_webhook : "(no webhook URL set)");
        else printf("sends to: %s/%s\n", nt_server, nt_topic[0] ? nt_topic : "(no topic set)");
        printf("change it in: settings -> notify\n");
        return 1;
    }
    if (!strcmp(msg, "log")) {
        if (!(f = fopen(NT_LOG, "r"))) { printf("nothing sent yet\n"); return 0; }
        while (fgets(line, sizeof line, f)) printf("%s", line);
        fclose(f);
        return 0;
    }
    if (!strcmp(msg, "test")) { strcpy(msg, "Test message from the PicoCalc"); if (!title[0]) strcpy(title, "CalcIDE"); }
    if (notify_send(title, msg)) { printf("notify: %s\n", nt_err); return 1; }
    printf("sent\n");
    return 0;
}

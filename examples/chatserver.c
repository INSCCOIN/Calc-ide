// chatserver.c - a tiny chat server: from a PC on the same Wi-Fi run
//   telnet ADDRESS 2323      (or: nc ADDRESS 2323)
// and type; lines show up on the PicoCalc, and what you type on the
// PicoCalc goes back. Esc on the PicoCalc quits.
#include <stdio.h>
#include <string.h>
#include <picocalc.h>

#define PORT 2323

char ip[16];
char in[200];
char out[200];

int main() {
    int lh, h, n, k, len = 0;

    if (!wifi_up()) { printf("No Wi-Fi. Try: wifi join NAME\n"); return 1; }
    net_ip(ip);
    lh = net_listen(PORT);
    if (lh < 0) { printf("Cannot listen on port %d\n", PORT); return 1; }
    printf("Chat server on %s port %d\n", ip, PORT);
    printf("On a PC: telnet %s %d\n", ip, PORT);
    printf("Waiting... (Esc quits)\n");

    h = -1;
    while (h < 0) {
        h = net_accept(lh, 200);
        if (kbhit() && getkey() == KEY_ESC) return 0;
    }
    net_puts(h, "Hello from the PicoCalc! Type a line and press Enter.\r\n");
    printf("Connected. Type and press Enter to reply.\n> ");

    while (1) {
        // from the PC: whole lines (a short wait, so the keyboard stays quick)
        n = net_gets(h, in, sizeof(in), 20);
        if (n == NET_CLOSED) { printf("\nThe other side left.\n"); break; }
        if (n > 0) printf("\rPC: %s\n> %s", in, out);

        // from the keyboard
        if (kbhit()) {
            k = getkey();
            if (k == KEY_ESC) break;
            if (k == KEY_ENTER) {
                out[len] = 0;
                net_puts(h, "PicoCalc: ");
                net_puts(h, out);
                net_puts(h, "\r\n");
                printf("\n> ");
                len = 0;
                out[0] = 0;
            } else if (k == KEY_BACKSPACE && len > 0) {
                len--;
                out[len] = 0;
                printf("\b \b");
            } else if (k >= 32 && k < 127 && len < sizeof(out) - 1) {
                out[len++] = k;
                out[len] = 0;
                putchar(k);
            }
        }
    }
    net_close(h);
    net_close(lh);
    return 0;
}

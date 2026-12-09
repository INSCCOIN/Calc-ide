// netfetch.c - networking from C: fetch a web page, talk HTTP by hand,
// and ping. Needs a Pico 2 W (rp2350w firmware) or the PC build.
//   1. http_get_str: a whole page into a string
//   2. tls_connect + net_puts/net_gets: the same request, line by line
//   3. ping
#include <stdio.h>
#include <string.h>

char page[2048];
char line[256];
char err[120];

int main() {
    int n, h, ms;
    char ip[16];

    if (!wifi_up()) {
        net_error(err, sizeof(err));
        printf("No network: %s\n", err);
        printf("Try: wifi join NAME\n");
        return 1;
    }
    net_ip(ip);
    printf("My address: %s\n\n", ip);

    // 1. one call: the body of a page (cut to fit the buffer)
    n = http_get_str("gh:INSCCOIN/Calc-ide/README.md", page, sizeof(page));
    if (n < 0) {
        net_error(err, sizeof(err));
        printf("http_get_str failed (%d): %s\n", n, err);
    } else {
        page[300] = 0;               // just the start
        printf("--- README.md (%d bytes shown) ---\n%s\n...\n\n", n, page);
    }

    // 2. the same thing by hand: HTTPS on port 443, headers line by line
    h = tls_connect("raw.githubusercontent.com", 443);
    if (h < 0) {
        net_error(err, sizeof(err));
        printf("tls_connect failed: %s\n", err);
    } else {
        net_puts(h, "HEAD /INSCCOIN/Calc-ide/HEAD/README.md HTTP/1.1\r\n");
        net_puts(h, "Host: raw.githubusercontent.com\r\nConnection: close\r\n\r\n");
        printf("--- response headers ---\n");
        while (net_gets(h, line, sizeof(line), 5000) > 0)
            printf("%s\n", line);
        net_close(h);
    }

    // 3. ping
    ms = ping("1.1.1.1");
    if (ms >= 0) printf("\nping 1.1.1.1: %d ms\n", ms);
    else printf("\nping 1.1.1.1: no reply\n");
    return 0;
}

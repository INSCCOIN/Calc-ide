/* netvm.h - networking builtins for C programs (see netvm.c, prelude.h) */
#ifndef NETVM_H
#define NETVM_H

int  netvm_wifi_up(void);
int  netvm_connect(const char *host, int port, int tls);
int  netvm_listen(int port);
int  netvm_accept(int h, int timeout_ms);
int  netvm_send(int h, const void *buf, int n);
int  netvm_recv(int h, void *buf, int n, int timeout_ms);
int  netvm_gets(int h, char *buf, int max, int timeout_ms);
void netvm_close(int h);
void netvm_close_all(void);
int  netvm_udp_open(int port);
int  netvm_udp_send(int h, const char *host, int port, const void *buf, int n);
int  netvm_udp_recv(int h, void *buf, int n, int timeout_ms, char *from);
int  netvm_ping(const char *host);
int  netvm_wifi_scan(char *buf, int max);
int  netvm_wifi_info(char *ssid, int32_t *v);
int  netvm_dns(const char *host, char *out);
int  netvm_ip(char *out);
int  netvm_http_get(const char *url, const char *path);
int  netvm_http_get_str(const char *url, char *buf, int max);
const char *netvm_error(void);

#endif

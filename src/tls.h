/* tls.h - HTTPS connections over net.h (mbedTLS).
 * Builds without mbedTLS get stubs that fail with "no TLS in this build". */
#ifndef TLS_H
#define TLS_H

typedef struct tls_conn tls_conn;

/* handshake over an open TCP handle; on failure the handle is closed,
 * NULL is returned and err says why */
tls_conn *tls_open(int sock, const char *host, int verify, char *err, int errlen);
int  tls_send(tls_conn *c, const void *buf, int n);             /* n or <0 */
int  tls_recv(tls_conn *c, void *buf, int n, int timeout_ms);   /* as net_recv */
void tls_close(tls_conn *c);                                    /* and the socket */
void tls_forget_certs(void);    /* reload certs.pem next time */

#endif

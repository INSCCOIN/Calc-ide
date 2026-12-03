/* tls.c - HTTPS over net.h with mbedTLS 2.28 (see tls.h). */
#include <stdint.h>
#include "tls.h"
#include "wallclock.h"
#include "net.h"
#include "netcfg.h"
#include "vfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef CALCIDE_NO_TLS

tls_conn *tls_open(int sock, const char *host, int verify, char *err, int errlen)
{
    (void)host; (void)verify;
    net_close(sock);
    snprintf(err, (size_t)errlen, "HTTPS is not in this build");
    return 0;
}
int tls_send(tls_conn *c, const void *buf, int n) { (void)c; (void)buf; (void)n; return NET_EERR; }
int tls_recv(tls_conn *c, void *buf, int n, int t) { (void)c; (void)buf; (void)n; (void)t; return NET_EERR; }
void tls_close(tls_conn *c) { (void)c; }
void tls_forget_certs(void) {}

#else

#include "mbedtls/ssl.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/x509_crt.h"
#include "mbedtls/error.h"

#ifndef MBEDTLS_ERR_NET_SEND_FAILED
#define MBEDTLS_ERR_NET_SEND_FAILED -0x004E
#define MBEDTLS_ERR_NET_RECV_FAILED -0x004C
#endif

struct tls_conn {
    int sock;
    int timeout;
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
};

/* shared by every connection, set up once */
static mbedtls_entropy_context entropy;
static mbedtls_ctr_drbg_context drbg;
static mbedtls_x509_crt cas;
static int rng_ready, cas_loaded, cas_count;

void tls_forget_certs(void)
{
    if (cas_loaded) mbedtls_x509_crt_free(&cas);
    cas_loaded = 0;
}

static int load_cas(char *err, int errlen)
{
    char *pem;
    int len;
    mbedtls_x509_crt *c;
    if (cas_loaded) return cas_count;
    netcfg_install_certs();
    mbedtls_x509_crt_init(&cas);
    if (!(pem = vfs_load(NET_CERTS, &len, 0))) {
        snprintf(err, (size_t)errlen, "no certificates: %s is missing", NET_CERTS);
        return 0;
    }
    mbedtls_x509_crt_parse(&cas, (const unsigned char *)pem, (size_t)len + 1);   /* skips bad blocks */
    free(pem);
    cas_count = 0;
    for (c = &cas; c && c->raw.p; c = c->next) cas_count++;
    if (!cas_count) { snprintf(err, (size_t)errlen, "no usable certificates in %s", NET_CERTS); return 0; }
    cas_loaded = 1;
    return cas_count;
}

static int bio_send(void *ctx, const unsigned char *buf, size_t len)
{
    tls_conn *c = ctx;
    int r = net_send(c->sock, buf, (int)len);
    if (r == NET_EBREAK) return MBEDTLS_ERR_SSL_TIMEOUT;
    return r < 0 ? MBEDTLS_ERR_NET_SEND_FAILED : r;
}

static int bio_recv(void *ctx, unsigned char *buf, size_t len, uint32_t timeout)
{
    tls_conn *c = ctx;
    int r = net_recv(c->sock, buf, (int)len, timeout ? (int)timeout : c->timeout);
    if (r > 0) return r;
    if (r == NET_ECLOSED) return 0;
    if (r == NET_ETIMEOUT || r == NET_EBREAK) return MBEDTLS_ERR_SSL_TIMEOUT;
    return MBEDTLS_ERR_NET_RECV_FAILED;
}

static void why(int r, char *err, int errlen, const char *what)
{
    char t[100];
    mbedtls_strerror(r, t, sizeof t);
    snprintf(err, (size_t)errlen, "%s: %s", what, t);
}

/* the dates on a certificate mean nothing until the clock is set */
static int check_dates(void *ctx, mbedtls_x509_crt *crt, int depth, uint32_t *flags)
{
    (void)ctx; (void)crt; (void)depth;
    if (!wc_valid()) *flags &= ~(uint32_t)(MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE);
    return 0;
}

tls_conn *tls_open(int sock, const char *host, int verify, char *err, int errlen)
{
    tls_conn *c;
    int r;
    if (!rng_ready) {
        uint32_t seed = net_random();
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&drbg);
        if ((r = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy, (const unsigned char *)&seed, sizeof seed))) {
            why(r, err, errlen, "random");
            net_close(sock);
            return 0;
        }
        rng_ready = 1;
    }
    if (verify && !load_cas(err, errlen)) { net_close(sock); return 0; }
    if (!(c = calloc(1, sizeof *c))) { snprintf(err, (size_t)errlen, "out of memory"); net_close(sock); return 0; }
    c->sock = sock;
    c->timeout = g_net.timeout * 1000;
    mbedtls_ssl_init(&c->ssl);
    mbedtls_ssl_config_init(&c->conf);
    mbedtls_ssl_config_defaults(&c->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    mbedtls_ssl_conf_rng(&c->conf, mbedtls_ctr_drbg_random, &drbg);
    mbedtls_ssl_conf_authmode(&c->conf, verify ? MBEDTLS_SSL_VERIFY_REQUIRED : MBEDTLS_SSL_VERIFY_NONE);
    if (verify) { mbedtls_ssl_conf_ca_chain(&c->conf, &cas, 0); mbedtls_ssl_conf_verify(&c->conf, check_dates, 0); }
    mbedtls_ssl_conf_read_timeout(&c->conf, (uint32_t)c->timeout);
    if ((r = mbedtls_ssl_setup(&c->ssl, &c->conf)) || (r = mbedtls_ssl_set_hostname(&c->ssl, host))) {
        why(r, err, errlen, "TLS setup (out of memory?)");
        tls_close(c);
        return 0;
    }
    mbedtls_ssl_set_bio(&c->ssl, c, bio_send, 0, bio_recv);
    while ((r = mbedtls_ssl_handshake(&c->ssl))) {
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (r == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) {
            uint32_t f = mbedtls_ssl_get_verify_result(&c->ssl);
            if (f & MBEDTLS_X509_BADCERT_CN_MISMATCH)
                snprintf(err, (size_t)errlen, "certificate is for a different host name than %s", host);
            else if (f & (MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE))
                snprintf(err, (size_t)errlen, "certificate %s (is the clock right? see: date)",
                         f & MBEDTLS_X509_BADCERT_EXPIRED ? "has expired" : "is not valid yet");
            else
                snprintf(err, (size_t)errlen, "certificate not trusted: unknown issuer (add its root to %s, or net set tls_verify 0)", NET_CERTS);
        } else if (r == MBEDTLS_ERR_SSL_TIMEOUT) snprintf(err, (size_t)errlen, "TLS handshake timed out");
        else why(r, err, errlen, "TLS handshake");
        tls_close(c);
        return 0;
    }
    return c;
}

int tls_send(tls_conn *c, const void *buf, int n)
{
    int done = 0, r;
    while (done < n) {
        r = mbedtls_ssl_write(&c->ssl, (const unsigned char *)buf + done, (size_t)(n - done));
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        if (r <= 0) return NET_EERR;
        done += r;
    }
    return n;
}

int tls_recv(tls_conn *c, void *buf, int n, int timeout_ms)
{
    int r;
    mbedtls_ssl_conf_read_timeout(&c->conf, (uint32_t)(timeout_ms > 0 ? timeout_ms : 1));
    for (;;) {
        r = mbedtls_ssl_read(&c->ssl, buf, (size_t)n);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) continue;
        break;
    }
    if (r > 0) return r;
    if (r == 0 || r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) return NET_ECLOSED;
    if (r == MBEDTLS_ERR_SSL_TIMEOUT) return net_break_check && net_break_check() ? NET_EBREAK : NET_ETIMEOUT;
    return NET_EERR;
}

void tls_close(tls_conn *c)
{
    if (!c) return;
    mbedtls_ssl_close_notify(&c->ssl);
    mbedtls_ssl_free(&c->ssl);
    mbedtls_ssl_config_free(&c->conf);
    net_close(c->sock);
    free(c);
}

#endif

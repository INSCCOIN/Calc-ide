/* crypt.c - `encrypt` and `decrypt`: files locked with a password.
 *
 *   encrypt FILE [-b 128|256|512]   writes FILE.enc (asks for the password twice)
 *   decrypt FILE.enc [-o OUT] [-c]  writes FILE (or OUT); -c shows it instead
 *
 * The key comes from the password with PBKDF2-HMAC-SHA256 (20000 rounds,
 * a random 16-byte salt). The cipher is ChaCha20: -b 128 uses its 128-bit
 * key, -b 256 (the default) its 256-bit key, and -b 512 runs two ChaCha20
 * layers with two independent 256-bit keys. An HMAC-SHA256 over the whole
 * file shows a wrong password or a damaged file before anything is written.
 *
 * File: "CIDENC1\0", bits (2 bytes), rounds (4), salt (16), nonce (12),
 * the encrypted bytes, then the 32-byte HMAC. Numbers are little-endian.
 * Everything here is self-contained so it works on every board. */
#include <stdint.h>
#include "crypt.h"
#include "console.h"
#include "vfs.h"
#include "hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define ROUNDS  20000
#define MAGIC   "CIDENC1"
#define HDR     (8 + 2 + 4 + 16 + 12)
#define CHUNK   512

/* ---- SHA-256 --------------------------------------------------------- */

typedef struct { uint32_t h[8]; uint8_t buf[64]; uint32_t n; uint64_t len; } sha256;

static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha_block(sha256 *s, const uint8_t *p)
{
    uint32_t w[64], a, b, c, d, e, f, g, h, t1, t2;
    int i;
    for (i = 0; i < 16; i++) w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (i = 0; i < 64; i++) {
        t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}

static void sha_init(sha256 *s)
{
    static const uint32_t iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(s->h, iv, sizeof iv);
    s->n = 0;
    s->len = 0;
}

static void sha_update(sha256 *s, const void *data, size_t n)
{
    const uint8_t *p = (const uint8_t *)data;
    s->len += n;
    while (n) {
        size_t k = 64 - s->n < n ? 64 - s->n : n;
        memcpy(s->buf + s->n, p, k);
        s->n += (uint32_t)k; p += k; n -= k;
        if (s->n == 64) { sha_block(s, s->buf); s->n = 0; }
    }
}

static void sha_final(sha256 *s, uint8_t out[32])
{
    uint64_t bits = s->len * 8;
    uint8_t pad = 0x80, z = 0, l[8];
    int i;
    sha_update(s, &pad, 1);
    while (s->n != 56) sha_update(s, &z, 1);
    for (i = 0; i < 8; i++) l[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha_update(s, l, 8);
    for (i = 0; i < 8; i++) { out[i * 4] = (uint8_t)(s->h[i] >> 24); out[i * 4 + 1] = (uint8_t)(s->h[i] >> 16);
                              out[i * 4 + 2] = (uint8_t)(s->h[i] >> 8); out[i * 4 + 3] = (uint8_t)s->h[i]; }
}

/* ---- HMAC-SHA256 and PBKDF2 ----------------------------------------- */

typedef struct { sha256 in, out; } hmac;

static void hmac_init(hmac *m, const uint8_t *key, size_t kl)
{
    uint8_t k[64], pad[64];
    int i;
    memset(k, 0, sizeof k);
    if (kl > 64) { sha256 s; sha_init(&s); sha_update(&s, key, kl); sha_final(&s, k); }
    else memcpy(k, key, kl);
    for (i = 0; i < 64; i++) pad[i] = k[i] ^ 0x36;
    sha_init(&m->in); sha_update(&m->in, pad, 64);
    for (i = 0; i < 64; i++) pad[i] = k[i] ^ 0x5c;
    sha_init(&m->out); sha_update(&m->out, pad, 64);
    memset(k, 0, sizeof k);
}

static void hmac_final(hmac *m, uint8_t out[32])
{
    uint8_t ih[32];
    sha_final(&m->in, ih);
    sha_update(&m->out, ih, 32);
    sha_final(&m->out, out);
}

static void hmac_once(const uint8_t *key, size_t kl, const void *msg, size_t ml, uint8_t out[32])
{
    hmac m;
    hmac_init(&m, key, kl);
    sha_update(&m.in, msg, ml);
    hmac_final(&m, out);
}

/* one 32-byte PBKDF2 block: the master key */
static void pbkdf2(const char *pass, const uint8_t *salt, int saltlen, uint32_t rounds, uint8_t out[32])
{
    hmac base, m;
    uint8_t u[32], one[4] = {0, 0, 0, 1};
    uint32_t r;
    int i;
    hmac_init(&base, (const uint8_t *)pass, strlen(pass));
    m = base;
    sha_update(&m.in, salt, (size_t)saltlen);
    sha_update(&m.in, one, 4);
    hmac_final(&m, u);
    memcpy(out, u, 32);
    for (r = 1; r < rounds; r++) {
        m = base;
        sha_update(&m.in, u, 32);
        hmac_final(&m, u);
        for (i = 0; i < 32; i++) out[i] ^= u[i];
    }
}

/* ---- ChaCha20 -------------------------------------------------------- */

typedef struct { uint32_t s[16]; uint8_t ks[64]; int used; } chacha;

#define QR(a, b, c, d) a += b; d ^= a; d = (d << 16) | (d >> 16); c += d; b ^= c; b = (b << 12) | (b >> 20); \
                       a += b; d ^= a; d = (d << 8) | (d >> 24); c += d; b ^= c; b = (b << 7) | (b >> 25)

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void chacha_init(chacha *c, const uint8_t *key, int keybits, const uint8_t nonce[12])
{
    static const char sigma[] = "expand 32-byte k", tau[] = "expand 16-byte k";
    const char *k = keybits == 128 ? tau : sigma;
    int i;
    for (i = 0; i < 4; i++) c->s[i] = le32((const uint8_t *)k + i * 4);
    for (i = 0; i < 8; i++) c->s[4 + i] = le32(key + (keybits == 128 ? (i % 4) * 4 : i * 4));
    c->s[12] = 1;
    for (i = 0; i < 3; i++) c->s[13 + i] = le32(nonce + i * 4);
    c->used = 64;
}

static void chacha_xor(chacha *c, uint8_t *p, int n)
{
    while (n--) {
        if (c->used == 64) {
            uint32_t x[16];
            int i;
            memcpy(x, c->s, sizeof x);
            for (i = 0; i < 10; i++) {
                QR(x[0], x[4], x[8], x[12]); QR(x[1], x[5], x[9], x[13]); QR(x[2], x[6], x[10], x[14]); QR(x[3], x[7], x[11], x[15]);
                QR(x[0], x[5], x[10], x[15]); QR(x[1], x[6], x[11], x[12]); QR(x[2], x[7], x[8], x[13]); QR(x[3], x[4], x[9], x[14]);
            }
            for (i = 0; i < 16; i++) {
                uint32_t v = x[i] + c->s[i];
                c->ks[i * 4] = (uint8_t)v; c->ks[i * 4 + 1] = (uint8_t)(v >> 8);
                c->ks[i * 4 + 2] = (uint8_t)(v >> 16); c->ks[i * 4 + 3] = (uint8_t)(v >> 24);
            }
            c->s[12]++;
            c->used = 0;
        }
        *p++ ^= c->ks[c->used++];
    }
}

/* ---- the file format ------------------------------------------------- */

typedef struct { chacha a, b; int layers; hmac mac; } Keys;

static void derive(Keys *k, const char *pass, int bits, const uint8_t *salt, const uint8_t *nonce, uint32_t rounds)
{
    uint8_t master[32], k1[32], k2[32], km[32], n2[12];
    pbkdf2(pass, salt, 16, rounds, master);
    hmac_once(master, 32, "calcide enc 1", 13, k1);
    hmac_once(master, 32, "calcide enc 2", 13, k2);
    hmac_once(master, 32, "calcide mac", 11, km);
    chacha_init(&k->a, k1, bits == 128 ? 128 : 256, nonce);
    memcpy(n2, nonce, 12);
    n2[0] ^= 0x80;
    chacha_init(&k->b, k2, 256, n2);
    k->layers = bits == 512 ? 2 : 1;
    hmac_init(&k->mac, km, 32);
    memset(master, 0, 32); memset(k1, 0, 32); memset(k2, 0, 32); memset(km, 0, 32);
}

static void crypt_buf(Keys *k, uint8_t *p, int n)
{
    chacha_xor(&k->a, p, n);
    if (k->layers == 2) chacha_xor(&k->b, p, n);
}

static int read_secret(const char *prompt, char *out, int cap)
{
    int n = 0, k;
    con_puts(prompt);
    for (;;) {
        con_flush();
        k = con_getkey();
        if (k == '\r' || k == '\n') break;
        if (k == KEY_ESC || k == KEY_CTRL('c') || k < 0) { con_puts("\n"); return -1; }
        if ((k == 8 || k == 127) && n > 0) { n--; con_puts("\b \b"); continue; }
        if (k >= 32 && k < 127 && n < cap - 1) { out[n++] = (char)k; con_putc('*'); }
    }
    out[n] = 0;
    con_puts("\n");
    return n;
}

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

static int do_encrypt(const char *in, const char *out, int bits)
{
    char pass[80], again[80];
    uint8_t hdr[HDR], tag[32], *buf;
    vfile *fi, *fo;
    Keys k;
    int n, i, ok = 1;
    if (vfs_stat(out, 0, 0)) { con_printf("encrypt: %s is there already\n", out); return 1; }
    if (read_secret("Password: ", pass, sizeof pass) < 0) return 1;
    if (strlen(pass) < 4) { con_puts("encrypt: use at least 4 characters (longer is much safer)\n"); return 1; }
    if (read_secret("Again:    ", again, sizeof again) < 0 || strcmp(pass, again)) {
        memset(pass, 0, sizeof pass);
        con_puts("encrypt: the passwords are not the same\n");
        return 1;
    }
    memset(again, 0, sizeof again);
    memcpy(hdr, MAGIC, 8);
    put16(hdr + 8, (unsigned)bits);
    put32(hdr + 10, ROUNDS);
    {   /* the salt and nonce: hardware noise, hashed */
        sha256 s;
        uint8_t r[32];
        uint32_t v;
        sha_init(&s);
        for (i = 0; i < 16; i++) { v = hal_random32(); sha_update(&s, &v, 4); }
        v = hal_millis(); sha_update(&s, &v, 4);
        sha_update(&s, in, strlen(in));
        sha_final(&s, r);
        memcpy(hdr + 14, r, 16);
        memcpy(hdr + 30, r + 16, 12);
    }
    con_printf("making the %d-bit key...\n", bits);
    con_flush();
    derive(&k, pass, bits, hdr + 14, hdr + 30, ROUNDS);
    memset(pass, 0, sizeof pass);
    if (!(fi = vfs_open(in, "r"))) { con_printf("encrypt: cannot read %s\n", in); return 1; }
    if (!(fo = vfs_open(out, "w"))) { vfs_close(fi); con_printf("encrypt: cannot write %s\n", out); return 1; }
    if (!(buf = (uint8_t *)malloc(CHUNK))) { vfs_close(fi); vfs_close(fo); vfs_remove(out); return 1; }
    sha_update(&k.mac.in, hdr, HDR);
    ok = vfs_write(fo, hdr, HDR) == HDR;
    while (ok && (n = vfs_read(fi, buf, CHUNK)) > 0) {
        crypt_buf(&k, buf, n);
        sha_update(&k.mac.in, buf, (size_t)n);
        ok = vfs_write(fo, buf, n) == n;
    }
    hmac_final(&k.mac, tag);
    if (ok) ok = vfs_write(fo, tag, 32) == 32;
    free(buf);
    vfs_close(fi);
    vfs_close(fo);
    memset(&k, 0, sizeof k);
    if (!ok) { vfs_remove(out); con_printf("encrypt: cannot write %s\n", out); return 1; }
    con_printf("encrypted to %s (%d-bit). The original %s is still there.\n", out, bits, vfs_basename(in));
    return 0;
}

static int do_decrypt(const char *in, const char *out, int show)
{
    char pass[80];
    uint8_t hdr[HDR], tag[32], want[32], *buf;
    vfile *fi, *fo = 0;
    Keys k;
    uint32_t size = 0, body, left, rounds;
    int n, bits, ok = 1, diff = 0, i;
    if (!vfs_stat(in, 0, &size) || size < HDR + 32) { con_printf("decrypt: %s is not an encrypted file\n", in); return 1; }
    if (!(fi = vfs_open(in, "r"))) { con_printf("decrypt: cannot read %s\n", in); return 1; }
    if (vfs_read(fi, hdr, HDR) != HDR || memcmp(hdr, MAGIC, 8)) {
        vfs_close(fi);
        con_printf("decrypt: %s was not made by encrypt\n", in);
        return 1;
    }
    bits = hdr[8] | hdr[9] << 8;
    rounds = le32(hdr + 10);
    if ((bits != 128 && bits != 256 && bits != 512) || rounds < 1000 || rounds > 10000000) {
        vfs_close(fi);
        con_puts("decrypt: the file is damaged\n");
        return 1;
    }
    if (!show && vfs_stat(out, 0, 0)) { vfs_close(fi); con_printf("decrypt: %s is there already (-o NAME)\n", out); return 1; }
    if (read_secret("Password: ", pass, sizeof pass) < 0) { vfs_close(fi); return 1; }
    con_printf("checking (%d-bit)...\n", bits);
    con_flush();
    derive(&k, pass, bits, hdr + 14, hdr + 30, rounds);
    memset(pass, 0, sizeof pass);
    if (!(buf = (uint8_t *)malloc(CHUNK))) { vfs_close(fi); return 1; }
    /* first the HMAC over everything: nothing is written for a wrong password */
    sha_update(&k.mac.in, hdr, HDR);
    body = size - HDR - 32;
    for (left = body; left; left -= (uint32_t)n) {
        n = vfs_read(fi, buf, left > CHUNK ? CHUNK : (int)left);
        if (n <= 0) break;
        sha_update(&k.mac.in, buf, (size_t)n);
    }
    hmac_final(&k.mac, want);
    if (vfs_read(fi, tag, 32) != 32) diff = 1;
    for (i = 0; i < 32; i++) diff |= tag[i] ^ want[i];
    if (diff) {
        free(buf);
        vfs_close(fi);
        memset(&k, 0, sizeof k);
        con_puts("decrypt: wrong password, or the file was changed\n");
        return 1;
    }
    vfs_seek(fi, HDR, 0);
    if (!show && !(fo = vfs_open(out, "w"))) { free(buf); vfs_close(fi); con_printf("decrypt: cannot write %s\n", out); return 1; }
    for (left = body; ok && left; left -= (uint32_t)n) {
        n = vfs_read(fi, buf, left > CHUNK ? CHUNK : (int)left);
        if (n <= 0) { ok = 0; break; }
        crypt_buf(&k, buf, n);
        if (show) con_write((const char *)buf, n);
        else ok = vfs_write(fo, buf, n) == n;
    }
    free(buf);
    vfs_close(fi);
    if (fo) vfs_close(fo);
    memset(&k, 0, sizeof k);
    if (!ok) { if (!show) vfs_remove(out); con_puts("decrypt: failed part way\n"); return 1; }
    if (show) { if (con_x()) con_putc('\n'); }
    else con_printf("decrypted to %s\n", out);
    return 0;
}

static void fresh_salt(uint8_t hdr[HDR], const void *extra, int n)
{
    sha256 s;
    uint8_t r[32];
    uint32_t v;
    int i;
    sha_init(&s);
    for (i = 0; i < 16; i++) { v = hal_random32(); sha_update(&s, &v, 4); }
    v = hal_millis(); sha_update(&s, &v, 4);
    if (n > 0) sha_update(&s, extra, (size_t)(n > 64 ? 64 : n));
    sha_final(&s, r);
    memcpy(hdr + 14, r, 16);
    memcpy(hdr + 30, r + 16, 12);
}

int crypt_seal(const char *pass, int bits, const void *in, int n, void *out, int cap)
{
    uint8_t *o = (uint8_t *)out;
    Keys k;
    if (bits != 128 && bits != 256 && bits != 512) bits = 256;
    if (n < 0 || cap < HDR + n + 32 || !pass) return -1;
    memcpy(o, MAGIC, 8);
    put16(o + 8, (unsigned)bits);
    put32(o + 10, ROUNDS);
    fresh_salt(o, in, n);
    derive(&k, pass, bits, o + 14, o + 30, ROUNDS);
    memmove(o + HDR, in, (size_t)n);
    crypt_buf(&k, o + HDR, n);
    sha_update(&k.mac.in, o, (size_t)(HDR + n));
    hmac_final(&k.mac, o + HDR + n);
    memset(&k, 0, sizeof k);
    return HDR + n + 32;
}

int crypt_open(const char *pass, const void *in, int n, void *out, int cap)
{
    const uint8_t *p = (const uint8_t *)in;
    uint8_t want[32];
    Keys k;
    int bits, body = n - HDR - 32, i, diff = 0;
    uint32_t rounds;
    if (n < HDR + 32 || memcmp(p, MAGIC, 8) || !pass) return -1;
    bits = p[8] | p[9] << 8;
    rounds = le32(p + 10);
    if ((bits != 128 && bits != 256 && bits != 512) || rounds < 1000 || rounds > 10000000) return -1;
    if (cap < body) return -1;
    derive(&k, pass, bits, p + 14, p + 30, rounds);
    sha_update(&k.mac.in, p, (size_t)(HDR + body));
    hmac_final(&k.mac, want);
    for (i = 0; i < 32; i++) diff |= want[i] ^ p[HDR + body + i];
    if (diff) { memset(&k, 0, sizeof k); return -2; }
    memmove(out, p + HDR, (size_t)body);
    crypt_buf(&k, (uint8_t *)out, body);
    memset(&k, 0, sizeof k);
    return body;
}

int crypt_getpass(const char *prompt, char *out, int cap) { return read_secret(prompt, out, cap); }

void crypt_sha256(const void *data, int n, unsigned char out[32])
{
    sha256 s;
    sha_init(&s);
    sha_update(&s, data, (size_t)n);
    sha_final(&s, out);
}

static char secret[96];
static uint32_t secret_until;

void crypt_secret_put(const char *s, int minutes)
{
    memset(secret, 0, sizeof secret);
    secret_until = 0;
    if (!s || !*s || minutes <= 0) return;
    snprintf(secret, sizeof secret, "%s", s);
    secret_until = hal_millis() + (uint32_t)minutes * 60000u;
    if (!secret_until) secret_until = 1;
}

int crypt_secret_get(char *out, int cap)
{
    if (!secret[0] || (int32_t)(hal_millis() - secret_until) >= 0) {
        memset(secret, 0, sizeof secret);
        if (cap > 0) out[0] = 0;
        return 0;
    }
    snprintf(out, (size_t)cap, "%s", secret);
    return 1;
}

int c_encrypt(int argc, char **argv)
{
    char in[VFS_PATH], out[VFS_PATH];
    int bits = 256, i, dec = !strcmp(argv[0], "decrypt"), show = 0;
    const char *file = 0, *o = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-b") && i + 1 < argc) bits = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-o") && i + 1 < argc) o = argv[++i];
        else if (!strcmp(argv[i], "-c")) show = 1;
        else if (!file) file = argv[i];
        else file = 0, i = argc;
    }
    if (!file || (bits != 128 && bits != 256 && bits != 512)) {
        con_puts(dec ? "usage: decrypt FILE.enc [-o OUT] [-c]\n  -c shows it on the screen without writing a file\n"
                     : "usage: encrypt FILE [-b 128|256|512] [-o OUT]\n  ChaCha20 with a password; 512 = two layers, two 256-bit keys\n");
        return 1;
    }
    if (!vfs_resolve(file, in) || !vfs_stat(in, 0, 0)) { con_printf("%s: no such file: %s\n", argv[0], file); return 1; }
    if (o) { if (!vfs_resolve(o, out)) return 1; }
    else if (dec) {
        size_t l = strlen(in);
        snprintf(out, sizeof out, "%s", in);
        if (l > 4 && !strcasecmp(in + l - 4, ".enc")) out[l - 4] = 0;
        else snprintf(out, sizeof out, "%.150s.dec", in);
    } else snprintf(out, sizeof out, "%.150s.enc", in);
    return dec ? do_decrypt(in, out, show) : do_encrypt(in, out, bits);
}

/* for selftest: FIPS 180 / RFC 8439 / RFC 4231 vectors */
int crypt_selftest(void)
{
    static const uint8_t abc[32] = {0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
                                    0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad};
    static const uint8_t hm[32] = {0xb0, 0x34, 0x4c, 0x61, 0xd8, 0xdb, 0x38, 0x53, 0x5c, 0xa8, 0xaf, 0xce, 0xaf, 0x0b, 0xf1, 0x2b,
                                   0x88, 0x1d, 0xc2, 0x00, 0xc9, 0x83, 0x3d, 0xa7, 0x26, 0xe9, 0x37, 0x6c, 0x2e, 0x32, 0xcf, 0xf7};
    static const uint8_t ks0[4] = {0x22, 0x4f, 0x51, 0xf3};   /* RFC 8439 2.4.2, first keystream bytes */
    uint8_t out[32], key[32], nonce[12] = {0, 0, 0, 0, 0, 0, 0, 0x4a, 0, 0, 0, 0}, k20[20], z[4] = {0};
    sha256 s;
    chacha c;
    int i;
    sha_init(&s); sha_update(&s, "abc", 3); sha_final(&s, out);
    if (memcmp(out, abc, 32)) return 0;
    memset(k20, 0x0b, 20);
    hmac_once(k20, 20, "Hi There", 8, out);
    if (memcmp(out, hm, 32)) return 0;
    for (i = 0; i < 32; i++) key[i] = (uint8_t)i;
    chacha_init(&c, key, 256, nonce);
    chacha_xor(&c, z, 4);
    return !memcmp(z, ks0, 4);
}

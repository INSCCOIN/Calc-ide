/* crypt.h - encrypt and decrypt files with a password */
#ifndef CRYPT_H
#define CRYPT_H
int c_encrypt(int argc, char **argv);   /* encrypt and decrypt */
int crypt_selftest(void);               /* 1 if SHA-256, HMAC and ChaCha20 match their test vectors */

/* the same format in memory (for programs: encrypt_buf/decrypt_buf).
 * seal: out gets HDR + n + 32 bytes; returns that length or -1.
 * open: returns the plain length, -2 for a wrong password or changed data, -1 otherwise */
#define CRYPT_OVERHEAD (8 + 2 + 4 + 16 + 12 + 32)
int  crypt_seal(const char *pass, int bits, const void *in, int n, void *out, int cap);
int  crypt_open(const char *pass, const void *in, int n, void *out, int cap);
int  crypt_getpass(const char *prompt, char *out, int cap);   /* masked input; -1 on Esc */
void crypt_sha256(const void *data, int n, unsigned char out[32]);
/* a secret kept in RAM for some minutes (the vault's unlocked key) */
void crypt_secret_put(const char *s, int minutes);
int  crypt_secret_get(char *out, int cap);                    /* 1 while it is still valid */
#endif

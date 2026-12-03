/* crypt.h - encrypt and decrypt files with a password */
#ifndef CRYPT_H
#define CRYPT_H
int c_encrypt(int argc, char **argv);   /* encrypt and decrypt */
int crypt_selftest(void);               /* 1 if SHA-256, HMAC and ChaCha20 match their test vectors */
#endif

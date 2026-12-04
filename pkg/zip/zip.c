// zip.c - make a .zip archive (deflate), readable on any computer.
//   zip ARCHIVE.zip FILE...    add files (a folder: its files, see below)
//   zip -0 ARCHIVE.zip FILE... store without compressing (faster)
//   zip -l ARCHIVE.zip         list the contents
// Extract with the unzip package. Files keep the paths you give them,
// without a leading / (zip a.zip /files/x.txt stores files/x.txt).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zip.h>

#define W 8192                  // the match window
#define HB 2048                 // hash buckets

// ---- deflate with the fixed Huffman codes ----
FILE *bo;
unsigned obits;
int ocnt, outbytes;

void putbits(unsigned v, int n)
{
    obits |= v << ocnt;
    ocnt += n;
    while (ocnt >= 8) { fputc(obits & 255, bo); obits >>= 8; ocnt -= 8; outbytes++; }
}

// a Huffman code is sent most significant bit first
void puthuff(unsigned code, int n)
{
    unsigned r = 0;
    int i;
    for (i = 0; i < n; i++) { r = r << 1 | (code & 1); code >>= 1; }
    putbits(r, n);
}

void lit(int c)
{
    if (c < 144) puthuff(0x30 + c, 8);
    else if (c < 256) puthuff(0x190 + c - 144, 9);
    else if (c < 280) puthuff(c - 256, 7);
    else puthuff(0xC0 + c - 280, 8);
}

void match(int len, int dist)
{
    int i;
    for (i = 28; zlbase[i] > len; i--) ;
    lit(257 + i);
    putbits(len - zlbase[i], zlext[i]);
    for (i = 29; zdbase[i] > dist; i--) ;
    puthuff(i, 5);
    putbits(dist - zdbase[i], zdext[i]);
}

unsigned char *buf;             // 2*W bytes; buf[0] is position base
int *head;

int hash(unsigned char *p) { return ((p[0] << 6) ^ (p[1] << 3) ^ p[2]) & (HB - 1); }

// compresses in to out; returns the compressed size, the CRC and size in *crc, *size
int deflate_file(FILE *in, FILE *out, unsigned *crc, int *size)
{
    int base = 0, avail = 0, pos = 0, eof = 0, n, i, h, cand, best, l, lim;
    bo = out; obits = 0; ocnt = 0; outbytes = 0;
    *crc = 0; *size = 0;
    for (i = 0; i < HB; i++) head[i] = -1;
    putbits(1, 1);              // the last (and only) block
    putbits(1, 2);              // fixed codes
    for (;;) {
        if (!eof && avail - pos < 258) {
            if (pos >= W) {     // slide the window
                memmove(buf, buf + W, avail - W);
                avail -= W; pos -= W; base += W;
            }
            n = fread(buf + avail, 1, 2 * W - avail, in);
            if (n <= 0) eof = 1;
            else { *crc = zip_crc(*crc, buf + avail, n); *size += n; avail += n; }
        }
        if (pos >= avail) break;
        best = 0;
        lim = avail - pos;
        if (lim > 258) lim = 258;
        if (lim >= 3) {
            h = hash(buf + pos);
            cand = head[h] - base;
            if (cand >= 0 && cand < pos && pos - cand <= W) {
                for (l = 0; l < lim && buf[cand + l] == buf[pos + l]; l++) ;
                if (l >= 3) best = l;
            }
            head[h] = pos + base;
        }
        if (best) {
            match(best, pos - cand);
            for (i = 1; i < best; i++)
                if (pos + i + 2 < avail) head[hash(buf + pos + i)] = pos + i + base;
            pos += best;
        } else lit(buf[pos++]);
    }
    lit(256);
    if (ocnt) putbits(0, 8 - ocnt);
    return outbytes;
}

// ---- the archive ----
#define MAXF 100
char names[MAXF][80];
unsigned crcs[MAXF];
int csz[MAXF], usz[MAXF], offs[MAXF], meth[MAXF], nf;
unsigned dtime, ddate;

void w16(FILE *f, unsigned v) { fputc(v & 255, f); fputc(v >> 8 & 255, f); }
void w32(FILE *f, unsigned v) { w16(f, v & 65535); w16(f, v >> 16); }

void header(FILE *f, int i, int central)
{
    w32(f, central ? 0x02014b50 : 0x04034b50);
    if (central) w16(f, 20);
    w16(f, 20); w16(f, 0); w16(f, meth[i]); w16(f, dtime); w16(f, ddate);
    w32(f, crcs[i]); w32(f, csz[i]); w32(f, usz[i]);
    w16(f, strlen(names[i])); w16(f, 0);
    if (central) { w16(f, 0); w16(f, 0); w16(f, 0); w32(f, 0); w32(f, offs[i]); }
    fputs(names[i], f);
}

int copy(FILE *from, FILE *to, int n)
{
    unsigned char b[512];
    int k;
    while (n > 0) {
        k = fread(b, 1, n < 512 ? n : 512, from);
        if (k <= 0) return 0;
        fwrite(b, 1, k, to);
        n -= k;
    }
    return 1;
}

#define TMP "/files/.zip.tmp"

int add(FILE *z, char *path, int store)
{
    FILE *in = fopen(path, "rb"), *t;
    char *name = path;
    int i = nf, c;
    if (!in) { printf("zip: cannot read %s\n", path); return 0; }
    if (nf >= MAXF) { printf("zip: at most %d files\n", MAXF); fclose(in); return 0; }
    while (*name == '/') name++;
    for (c = 0; c < nf; c++) if (!strcmp(names[c], name)) { fclose(in); return 1; }
    strncpy(names[i], name, 79);
    mkdir("/files");
    t = fopen(TMP, "wb");
    if (!t) { printf("zip: cannot write %s\n", TMP); fclose(in); return 0; }
    if (store) {
        unsigned char b[512];
        int k;
        crcs[i] = 0; usz[i] = 0;
        while ((k = fread(b, 1, 512, in)) > 0) { fwrite(b, 1, k, t); crcs[i] = zip_crc(crcs[i], b, k); usz[i] += k; }
        csz[i] = usz[i];
    } else csz[i] = deflate_file(in, t, &crcs[i], &usz[i]);
    fclose(t);
    meth[i] = 8;
    if (store || csz[i] >= usz[i]) {    // no gain: store it
        meth[i] = 0;
        csz[i] = usz[i];
        t = in;
        fseek(in, 0, SEEK_SET);
    } else {
        fclose(in);
        in = 0;
        t = fopen(TMP, "rb");
    }
    offs[i] = ftell(z);
    header(z, i, 0);
    c = copy(t, z, csz[i]);
    fclose(t);
    if (in && in != t) fclose(in);
    remove(TMP);
    if (!c) { printf("zip: read error in %s\n", path); return 0; }
    printf("  %s (%d%%)\n", names[i], usz[i] ? 100 - (int)(csz[i] * 100.0 / usz[i]) : 0);
    nf++;
    return 1;
}

int main(int argc, char **argv)
{
    int i = 1, store = 0, cdstart, cdlen, bad = 0, total = 0;
    char d[24];
    FILE *z;
    if (argc > 2 && !strcmp(argv[1], "-l")) {
        if (!zip_list(argv[2])) { printf("zip: %s\n", zip_err); return 1; }
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "-0")) { store = 1; i++; }
    if (argc - i < 2) {
        printf("usage: zip ARCHIVE.zip FILE...   (-0: no compression)\n       zip -l ARCHIVE.zip\nunzip extracts (pkg install unzip)\n");
        return 1;
    }
    dtime = 0; ddate = (2026 - 1980) << 9 | 1 << 5 | 1;
    if (date_str(d)) {      // "YYYY-MM-DD HH:MM:SS"
        ddate = (atoi(d) - 1980) << 9 | atoi(d + 5) << 5 | atoi(d + 8);
        dtime = atoi(d + 11) << 11 | atoi(d + 14) << 5 | atoi(d + 17) / 2;
    }
    buf = malloc(2 * W);
    head = malloc(HB * sizeof(int));
    if (!buf || !head) { printf("zip: out of memory\n"); return 1; }
    z = fopen(argv[i], "wb");
    if (!z) { printf("zip: cannot write %s\n", argv[i]); return 1; }
    printf("%s:\n", argv[i]);
    for (i++; i < argc; i++) if (!add(z, argv[i], store)) bad++;
    cdstart = ftell(z);
    for (i = 0; i < nf; i++) { header(z, i, 1); total += csz[i]; }
    cdlen = ftell(z) - cdstart;
    w32(z, 0x06054b50); w16(z, 0); w16(z, 0); w16(z, nf); w16(z, nf);
    w32(z, cdlen); w32(z, cdstart); w16(z, 0);
    i = ftell(z);
    fclose(z);
    printf("%d file%s, %d bytes\n", nf, nf == 1 ? "" : "s", i);
    return bad != 0;
}

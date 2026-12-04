// zip.h - reading .zip files: CRC-32, inflate, list and extract.
// Installed to /include by the zip package (used by unzip; programs can use
// it too):
//   zip_list("a.zip");            prints the contents
//   zip_extract("a.zip", "/dest", 0);   0: all files, or one name
#ifndef ZIP_H
#define ZIP_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

unsigned zcrc_tab[256];
int zcrc_ready;
char zip_err[100];

unsigned zip_crc(unsigned crc, unsigned char *p, int n)
{
    int i, k;
    unsigned c;
    if (!zcrc_ready) {
        for (i = 0; i < 256; i++) {
            c = i;
            for (k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >> 1) : c >> 1;
            zcrc_tab[i] = c;
        }
        zcrc_ready = 1;
    }
    crc = ~crc;
    for (i = 0; i < n; i++) crc = zcrc_tab[(crc ^ p[i]) & 255] ^ (crc >> 8);
    return ~crc;
}

unsigned zrd16(unsigned char *p) { return p[0] | p[1] << 8; }
unsigned zrd32(unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (unsigned)p[3] << 24; }

// ---- inflate (RFC 1951), streaming from a file to a file ----
FILE *zin, *zout;
int zleft, zbits, zcnt, zbad;
unsigned char *zwin;             // the last 32 KB written
int zwpos;
unsigned zcrc;
int zoutn;

int zbyte(void)
{
    int c;
    if (zleft <= 0) { zbad = 1; return 0; }
    zleft--;
    c = fgetc(zin);
    if (c < 0) { zbad = 1; return 0; }
    return c;
}

int zgetbits(int n)
{
    int v;
    while (zcnt < n) { zbits |= zbyte() << zcnt; zcnt += 8; }
    v = zbits & ((1 << n) - 1);
    zbits >>= n;
    zcnt -= n;
    return v;
}

void zflush(void)
{
    int start = (zwpos - zoutn) & 32767, n = zoutn, a;
    // the bytes not yet written are the last zoutn of the window
    while (n > 0) {
        a = 32768 - start;
        if (a > n) a = n;
        if (zout) fwrite(zwin + start, 1, a, zout);
        zcrc = zip_crc(zcrc, zwin + start, a);
        start = (start + a) & 32767;
        n -= a;
    }
    zoutn = 0;
}

void zput(int c)
{
    zwin[zwpos] = c;
    zwpos = (zwpos + 1) & 32767;
    if (++zoutn >= 16384) zflush();
}

// a Huffman table: count of codes per length, symbols in code order
short zlcount[16], zlsym[288], zdcount[16], zdsym[32];

int zbuild(short *count, short *sym, unsigned char *len, int n)
{
    short offs[16];
    int i;
    for (i = 0; i < 16; i++) count[i] = 0;
    for (i = 0; i < n; i++) count[len[i]]++;
    count[0] = 0;
    offs[1] = 0;
    for (i = 1; i < 15; i++) offs[i + 1] = offs[i] + count[i];
    for (i = 0; i < n; i++) if (len[i]) sym[offs[len[i]]++] = i;
    return 1;
}

int zdecode(short *count, short *sym)
{
    int code = 0, first = 0, index = 0, len, c;
    for (len = 1; len < 16; len++) {
        code |= zgetbits(1);
        c = count[len];
        if (code - c < first) return sym[index + (code - first)];
        index += c;
        first += c;
        first <<= 1;
        code <<= 1;
        if (zbad) return -1;
    }
    zbad = 1;
    return -1;
}

short zlbase[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
short zlext[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
short zdbase[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
short zdext[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};

int zcodes(void)
{
    int s, len, d, dist, i;
    for (;;) {
        s = zdecode(zlcount, zlsym);
        if (zbad || s < 0) return 0;
        if (s < 256) zput(s);
        else if (s == 256) return 1;
        else {
            s -= 257;
            if (s >= 29) return 0;
            len = zlbase[s] + zgetbits(zlext[s]);
            d = zdecode(zdcount, zdsym);
            if (d < 0 || d >= 30) return 0;
            dist = zdbase[d] + zgetbits(zdext[d]);
            for (i = 0; i < len; i++) zput(zwin[(zwpos - dist) & 32767]);
        }
    }
}

unsigned char zlens[320];
unsigned char zord[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};

int zdynamic(void)
{
    int nlen = zgetbits(5) + 257, ndist = zgetbits(5) + 1, ncode = zgetbits(4) + 4, i, s, rep, v;
    for (i = 0; i < 19; i++) zlens[i] = 0;
    for (i = 0; i < ncode; i++) zlens[zord[i]] = zgetbits(3);
    zbuild(zlcount, zlsym, zlens, 19);
    i = 0;
    while (i < nlen + ndist) {
        s = zdecode(zlcount, zlsym);
        if (s < 0) return 0;
        if (s < 16) { zlens[i++] = s; continue; }
        v = 0;
        if (s == 16) { if (!i) return 0; v = zlens[i - 1]; rep = 3 + zgetbits(2); }
        else if (s == 17) rep = 3 + zgetbits(3);
        else rep = 11 + zgetbits(7);
        if (i + rep > nlen + ndist) return 0;
        while (rep--) zlens[i++] = v;
    }
    zbuild(zlcount, zlsym, zlens, nlen);
    zbuild(zdcount, zdsym, zlens + nlen, ndist);
    return zcodes();
}

int zfixed(void)
{
    int i;
    for (i = 0; i < 144; i++) zlens[i] = 8;
    for (; i < 256; i++) zlens[i] = 9;
    for (; i < 280; i++) zlens[i] = 7;
    for (; i < 288; i++) zlens[i] = 8;
    zbuild(zlcount, zlsym, zlens, 288);
    for (i = 0; i < 30; i++) zlens[i] = 5;
    zbuild(zdcount, zdsym, zlens, 30);
    return zcodes();
}

// inflates csize bytes of in to out (out 0: only checks); the CRC of the output in *crc
int zip_inflate(FILE *in, int csize, FILE *out, unsigned *crc)
{
    int last, type, n, ok = 1;
    if (!zwin && !(zwin = malloc(32768))) { strcpy(zip_err, "out of memory"); return 0; }
    zin = in; zout = out; zleft = csize; zbits = zcnt = zbad = 0; zwpos = 0; zoutn = 0; zcrc = 0;
    do {
        last = zgetbits(1);
        type = zgetbits(2);
        if (type == 0) {
            zbits = zcnt = 0;               // to a byte boundary
            n = zbyte() | zbyte() << 8;
            zbyte(); zbyte();
            while (n-- > 0 && !zbad) zput(zbyte());
        } else if (type == 1) ok = zfixed();
        else if (type == 2) ok = zdynamic();
        else ok = 0;
        if (zbad) ok = 0;
    } while (ok && !last);
    zflush();
    *crc = zcrc;
    if (!ok) strcpy(zip_err, "damaged data");
    return ok;
}

// ---- the archive ----
// lists or extracts (zip_mode) each entry: name, method, crc, compressed size, size, offset
// of its local header. 0 if this is not a zip file.
int zip_list_one(FILE *f, char *name, int method, unsigned crc, int cs, int us, int off);
int zip_get_one(FILE *f, char *name, int method, unsigned crc, int cs, int us, int off);
int zip_mode;     // 0 list, 1 extract

int zip_each(FILE *f)
{
    unsigned char b[1024], *e = 0;
    int size, n, i, cd, count, nl, xl, cl;
    char name[200];
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    n = size < 1024 ? size : 1024;
    fseek(f, size - n, SEEK_SET);
    if (fread(b, 1, n, f) != n) return 0;
    for (i = n - 22; i >= 0; i--)
        if (b[i] == 'P' && b[i + 1] == 'K' && b[i + 2] == 5 && b[i + 3] == 6) { e = b + i; break; }
    if (!e) { strcpy(zip_err, "not a zip file"); return 0; }
    count = zrd16(e + 10);
    cd = zrd32(e + 16);
    for (i = 0; i < count; i++) {
        fseek(f, cd, SEEK_SET);
        if (fread(b, 1, 46, f) != 46 || zrd32(b) != 0x02014b50) { strcpy(zip_err, "damaged directory"); return 0; }
        nl = zrd16(b + 28); xl = zrd16(b + 30); cl = zrd16(b + 32);
        n = nl < 199 ? nl : 199;
        fread(name, 1, n, f);
        name[n] = 0;
        cd += 46 + nl + xl + cl;
        if (zip_mode) zip_get_one(f, name, zrd16(b + 10), zrd32(b + 16), zrd32(b + 20), zrd32(b + 24), zrd32(b + 42));
        else zip_list_one(f, name, zrd16(b + 10), zrd32(b + 16), zrd32(b + 20), zrd32(b + 24), zrd32(b + 42));
    }
    return 1;
}

int zip_tot, zip_files;

int zip_list_one(FILE *f, char *name, int method, unsigned crc, int cs, int us, int off)
{
    printf("%8d %3d%% %s\n", us, us ? 100 - (int)((cs * 100.0) / us) : 0, name);
    zip_tot += us;
    zip_files++;
    return 1;
}

int zip_list(char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) { sprintf(zip_err, "cannot read %s", path); return 0; }
    zip_tot = zip_files = 0;
    printf("    size save name\n");
    zip_mode = 0;
    if (!zip_each(f)) { fclose(f); return 0; }
    printf("%8d      %d file%s\n", zip_tot, zip_files, zip_files == 1 ? "" : "s");
    fclose(f);
    return 1;
}

char *zip_dest, *zip_only;
int zip_fails, zip_test;

// makes the folders of a path
void zip_dirs(char *p)
{
    char t[200];
    int i;
    for (i = 1; p[i] && i < 199; i++)
        if (p[i] == '/') { strncpy(t, p, i); t[i] = 0; mkdir(t); }
}

int zip_get_one(FILE *f, char *name, int method, unsigned crc, int cs, int us, int off)
{
    char out[200];
    unsigned char h[30];
    unsigned got = 0;
    FILE *o = 0;
    int ok = 1, n, l = strlen(name);
    if (zip_only && strcmp(zip_only, name)) return 1;
    if (strstr(name, "..") || name[0] == '/') { printf("skipped %s (unsafe name)\n", name); return 1; }
    if (!zip_dest[0]) snprintf(out, sizeof out, "%s", name);
    else snprintf(out, sizeof out, "%s%s%s", zip_dest, zip_dest[strlen(zip_dest) - 1] == '/' ? "" : "/", name);
    if (l && name[l - 1] == '/') { if (!zip_test) { zip_dirs(out); mkdir(out); } return 1; }
    fseek(f, off, SEEK_SET);
    if (fread(h, 1, 30, f) != 30 || zrd32(h) != 0x04034b50) { printf("%s: damaged\n", name); zip_fails++; return 1; }
    fseek(f, off + 30 + zrd16(h + 26) + zrd16(h + 28), SEEK_SET);
    if (!zip_test) {
        zip_dirs(out);
        if (!(o = fopen(out, "wb"))) { printf("cannot write %s\n", out); zip_fails++; return 1; }
    }
    if (method == 0) {
        unsigned char b[512];
        while (cs > 0) {
            n = fread(b, 1, cs < 512 ? cs : 512, f);
            if (n <= 0) { ok = 0; break; }
            if (o) fwrite(b, 1, n, o);
            got = zip_crc(got, b, n);
            cs -= n;
        }
    } else if (method == 8) ok = zip_inflate(f, cs, o, &got);
    else { printf("%s: compression method %d is not supported\n", name, method); ok = 0; got = crc; }
    if (o) fclose(o);
    if (ok && got != crc) { ok = 0; strcpy(zip_err, "CRC error"); }
    if (ok) printf("%s %s\n", zip_test ? "ok" : " ", zip_test ? name : out);
    else { printf("%s: %s\n", name, zip_err); zip_fails++; if (o) remove(out); }
    zip_files++;
    return 1;
}

// extracts everything (or only `only`) under dest; returns the number of failures, -1 if unreadable
int zip_extract(char *path, char *dest, char *only)
{
    FILE *f = fopen(path, "rb");
    if (!f) { sprintf(zip_err, "cannot read %s", path); return -1; }
    zip_dest = dest; zip_only = only; zip_fails = zip_files = 0;
    if (dest[0] && strcmp(dest, "/") && !zip_test) { zip_dirs(dest); mkdir(dest); }
    zip_mode = 1;
    if (!zip_each(f)) { fclose(f); return -1; }
    fclose(f);
    return zip_fails;
}
#endif

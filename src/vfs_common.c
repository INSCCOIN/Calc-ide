/* vfs_common.c - current directory, path resolution and whole-file I/O. */
#include "vfs.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>

char vfs_cwd[VFS_PATH] = "/";

/* Join with the current directory and fold "." and ".." components.
 * "/x", "C:/x" and "sd:/x" are on the SD card; "D:/x" ... "Z:/x" are image
 * drives, resolved to "D:/x". A relative path follows the current
 * directory, whichever drive it is on. */
int vfs_resolve(const char *in, char *out)
{
    char tmp[VFS_PATH * 2];
    char *parts[48];
    int np = 0, i;
    char drive = 0, *p, *s;
    if (!in) return 0;
    if (strncmp(in, "sd:", 3) == 0 || strncmp(in, "SD:", 3) == 0) {
        in += 3;
        if (in[0] != '/') { if (strlen(in) + 2 >= sizeof tmp) return 0; snprintf(tmp, sizeof tmp, "/%s", in); goto fold; }
    }
    else if (isalpha((unsigned char)in[0]) && in[1] == ':') {
        drive = (char)toupper((unsigned char)in[0]);
        if (drive == 'C') drive = 0;
        in += 2;
        if (in[0] != '/' && in[0] != '\\') {
            /* "D:name": relative to the current directory if it is on D:,
             * otherwise to D:'s root */
            char cd = (vfs_cwd[1] == ':') ? vfs_cwd[0] : 0;
            const char *base = cd == drive ? (cd ? vfs_cwd + 2 : vfs_cwd) : "/";
            if (strlen(base) + strlen(in) + 2 >= sizeof tmp) return 0;
            snprintf(tmp, sizeof tmp, "%s/%s", base, in);
            goto fold;
        }
    }
    if (in[0] == '/' || in[0] == '\\') {
        if (strlen(in) >= sizeof tmp) return 0;
        strcpy(tmp, in);
    } else {
        const char *base = vfs_cwd;
        if (vfs_cwd[1] == ':') { drive = vfs_cwd[0]; base = vfs_cwd + 2; }
        if (strlen(base) + strlen(in) + 2 >= sizeof tmp) return 0;
        strcpy(tmp, base);
        strcat(tmp, "/");
        strcat(tmp, in);
    }
fold:
    for (p = tmp; *p; p++) if (*p == '\\') *p = '/';
    s = tmp;
    while (*s) {
        while (*s == '/') s++;
        if (!*s) break;
        p = s;
        while (*s && *s != '/') s++;
        if (*s) *s++ = 0;
        if (strcmp(p, ".") == 0) continue;
        if (strcmp(p, "..") == 0) { if (np > 0) np--; continue; }
        if (np >= 48) return 0;
        parts[np++] = p;
    }
    {
        size_t len = 0;
        if (drive) { out[len++] = drive; out[len++] = ':'; }
        if (np == 0) { out[len++] = '/'; out[len] = 0; return 1; }
        for (i = 0; i < np; i++) {
            size_t l = strlen(parts[i]);
            if (len + l + 2 > VFS_PATH) return 0;
            out[len++] = '/';
            memcpy(out + len, parts[i], l);
            len += l;
        }
        out[len] = 0;
    }
    return 1;
}

const char *vfs_basename(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

char *vfs_load(const char *path, int *len, int extra)
{
    char full[VFS_PATH];
    vfile *f;
    int32_t sz;
    char *buf;
    int got;
    if (!vfs_resolve(path, full)) return 0;
    f = vfs_open(full, "r");
    if (!f) return 0;
    sz = vfs_size(f);
    if (sz < 0) { vfs_close(f); return 0; }
    buf = (char *)malloc((size_t)sz + 1 + (extra > 0 ? extra : 0));
    if (!buf) { vfs_close(f); return 0; }
    got = sz ? vfs_read(f, buf, (int)sz) : 0;
    vfs_close(f);
    if (got != sz) { free(buf); return 0; }
    buf[sz] = 0;
    if (len) *len = (int)sz;
    return buf;
}

int vfs_save(const char *path, const void *data, int len)
{
    char full[VFS_PATH];
    vfile *f;
    int put;
    if (!vfs_resolve(path, full)) return 0;
    f = vfs_open(full, "w");
    if (!f) return 0;
    put = len ? vfs_write(f, data, len) : 0;
    if (vfs_close(f) != 0) return 0;
    return put == len;
}

int vfs_copy(const char *from, const char *to)
{
    vfile *a, *b;
    char *buf;
    int n, ok = 1;
    if (!(buf = malloc(4096))) return 0;
    if (!(a = vfs_open(from, "r"))) { free(buf); return 0; }
    if (!(b = vfs_open(to, "w"))) { vfs_close(a); free(buf); return 0; }
    while ((n = vfs_read(a, buf, 4096)) > 0)
        if (vfs_write(b, buf, n) != n) { ok = 0; break; }
    if (n < 0) ok = 0;
    vfs_close(a);
    if (vfs_close(b) != 0) ok = 0;
    free(buf);
    if (!ok) vfs_remove(to);
    return ok;
}

int vfs_mkdirs(const char *dir)
{
    char p[VFS_PATH], *s;
    int isdir = 0;
    if (!vfs_resolve(dir, p)) return 0;
    for (s = p + 1; *s; s++)
        if (*s == '/') {
            *s = 0;
            if (!(p[1] == ':' && !p[2]) && !vfs_stat(p, 0, 0)) vfs_mkdir(p);
            *s = '/';
        }
    if (vfs_stat(p, &isdir, 0)) return isdir;
    return vfs_mkdir(p);
}

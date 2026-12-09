/* pkg.c - the package manager: `pkg`.
 *
 * Layout (Linux-style):
 *   /bin/pkg/NAME/            an installed package: its files, its program
 *                             (NAME.cbc), its scripts and data
 *   /bin/pkg/installed.txt    NAME VERSION lines
 *   /bin/pkg/commands.txt     NAME PATH lines: the shell finds commands here
 *   /home/downloads/pkg/NAME/ download staging, emptied after every install
 *   /packages/NAME/           packages on the SD card (the release zip has
 *                             them all): installs without Wi-Fi
 *
 * A repository (net.cfg pkg_repo, by default the pkg/ folder of the CalcIDE
 * GitHub repository) holds index.txt (tools/make_pkg_index.py) and one
 * folder per package. Each package has a pkg.txt:
 *
 *   version: 1.0
 *   desc: one line
 *   run: main.c         compiled to /bin/pkg/NAME/NAME.cbc: the command NAME
 *   needs: other        installed first
 *   data: notes.txt     the user's files: kept on update
 *
 * Its NAME.sh scripts become commands too, its .h headers are copied to
 * /include, its .theme files to /bin/themes.
 *
 * install: download (or copy) into staging, check, then move into
 * /bin/pkg/NAME (an older version is removed first, keeping data files),
 * compile, register commands, empty staging. Nothing changes in /bin/pkg
 * until every file is there.
 */
#include <stdint.h>
#include "netcmds.h"
#include "net.h"
#include "netcfg.h"
#include "console.h"
#include "config.h"
#include "vfs.h"
#include "hal.h"
#include "shell.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

/* paths are checked to fit VFS_PATH; a cut one simply fails to open */
#pragma GCC diagnostic ignored "-Wformat-truncation"

#define PKG_INDEX   PKG_DIR "/index.txt"
#define PKG_DB      PKG_DIR "/installed.txt"
#define PKG_LOCAL   "/packages"
#define MAX_PKGS    128
#define MAX_FILES   24

int version_newer(const char *a, const char *b);     /* update.c */

typedef struct {
    char name[32], version[16], desc[80], run[48];
    char files[384];           /* lists: words one after another, each ending in a 0 */
    int nfiles;
    char needs[192];
    int nneeds;
    char data[96];             /* files the user changes: kept on update */
    int ndata;
    char local[VFS_PATH];      /* a folder to copy from instead of downloading */
} Pkg;

typedef struct { char name[32], ver[16]; } Inst;

/* the i-th word of a list */
static const char *nth(const char *l, int i)
{
    while (i-- > 0) l += strlen(l) + 1;
    return l;
}

/* add a word to a list of cap bytes holding n words */
static void add(char *l, int cap, int *n, const char *w)
{
    char *e = (char *)nth(l, *n);
    int len = (int)strlen(w) + 1;
    if (e + len > l + cap - 1) return;
    memcpy(e, w, (size_t)len);
    (*n)++;
}

static Pkg *pk;         /* the index: grows as it is read */
static int npk, pkcap;

/* room for one more package */
static int grow(void)
{
    if (npk < pkcap) return 1;
    if (npk >= MAX_PKGS) return 0;
    {
        int cap = pkcap ? pkcap * 2 : 16;
        Pkg *n = (Pkg *)realloc(pk, sizeof(Pkg) * (size_t)cap);
        if (!n) return 0;
        pk = n;
        pkcap = cap;
    }
    return 1;
}
static Inst *inst;      /* what is installed */
static int ninst;

static int valid_name(const char *s)
{
    if (!*s || strlen(s) > 31) return 0;
    for (; *s; s++) if (!isalnum((unsigned char)*s) && *s != '-' && *s != '_') return 0;
    return 1;
}

/* a relative file name with no way out of the package folder */
static int valid_file(const char *s)
{
    if (!*s || *s == '/' || strstr(s, "..") || strchr(s, ':') || strchr(s, '\\')) return 0;
    return 1;
}

static char *trim(char *s)
{
    char *e;
    while (*s == ' ' || *s == '\t') s++;
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
    return s;
}

static int ends(const char *s, const char *suf)
{
    size_t a = strlen(s), b = strlen(suf);
    return a > b && !strcasecmp(s + a - b, suf);
}

/* one key: value line into a package */
static void meta(Pkg *cur, const char *k, char *v)
{
    char *w;
    if (!strcmp(k, "version")) snprintf(cur->version, sizeof cur->version, "%s", v);
    else if (!strcmp(k, "desc")) snprintf(cur->desc, sizeof cur->desc, "%s", v);
    else if (!strcmp(k, "run")) { if (valid_file(v)) snprintf(cur->run, sizeof cur->run, "%s", v); }
    else if (!strcmp(k, "data")) {
        for (w = strtok(v, " ,"); w; w = strtok(0, " ,"))
            if (valid_file(w) && strlen(w) < 48) add(cur->data, sizeof cur->data, &cur->ndata, w);
    } else if (!strcmp(k, "files")) {
        for (w = strtok(v, " ,"); w; w = strtok(0, " ,"))
            if (cur->nfiles < MAX_FILES && valid_file(w) && strlen(w) < 48) add(cur->files, sizeof cur->files, &cur->nfiles, w);
    } else if (!strcmp(k, "needs")) {
        for (w = strtok(v, " ,"); w; w = strtok(0, " ,"))
            if (valid_name(w)) add(cur->needs, sizeof cur->needs, &cur->nneeds, w);
    }
}

static void parse_index(char *txt)
{
    char *line, *next;
    Pkg *cur = 0;
    npk = 0;
    for (line = txt; line && *line; line = next) {
        char *colon, *k, *v;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        line = trim(line);
        if (!*line || *line == '#' || !(colon = strchr(line, ':'))) continue;
        *colon = 0;
        k = trim(line);
        v = trim(colon + 1);
        if (!strcmp(k, "name")) {
            cur = 0;
            if (!valid_name(v) || !grow()) continue;
            cur = &pk[npk++];
            memset(cur, 0, sizeof *cur);
            snprintf(cur->name, sizeof cur->name, "%s", v);
            strcpy(cur->version, "0");
        } else if (cur) meta(cur, k, v);
    }
}

/* a package folder on the SD card (pkg.txt and its files) */
static int read_local(const char *dir, Pkg *p)
{
    char path[VFS_PATH], *txt, *line, *next;
    const char *base;
    void *d;
    vdirent e;
    memset(p, 0, sizeof *p);
    snprintf(path, sizeof path, "%.200s/pkg.txt", dir);
    if (!(txt = vfs_load(path, 0, 0))) return 0;
    base = vfs_basename(dir);
    snprintf(p->name, sizeof p->name, "%.31s", base);
    strcpy(p->version, "0");
    for (line = txt; line && *line; line = next) {
        char *colon;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        line = trim(line);
        if (*line == '#' || !(colon = strchr(line, ':'))) continue;
        *colon = 0;
        meta(p, trim(line), trim(colon + 1));
    }
    free(txt);
    p->nfiles = 0;                      /* every file in the folder */
    if ((d = vfs_opendir(dir))) {
        while (vfs_readdir(d, &e) == 1)
            if (!e.isdir && strcmp(e.name, "pkg.txt") && p->nfiles < MAX_FILES && strlen(e.name) < 48)
                add(p->files, sizeof p->files, &p->nfiles, e.name);
        vfs_closedir(d);
    }
    snprintf(p->local, sizeof p->local, "%s", dir);
    return valid_name(p->name);
}

static void load_db(void)
{
    char *txt, *line, *next;
    if (!inst && !(inst = (Inst *)malloc(sizeof(Inst) * MAX_PKGS))) return;
    ninst = 0;
    if (!(txt = vfs_load(PKG_DB, 0, 0))) return;
    for (line = txt; line && *line && ninst < MAX_PKGS; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (*line == '#') continue;
        if (sscanf(line, "%31s %15s", inst[ninst].name, inst[ninst].ver) == 2) ninst++;
    }
    free(txt);
}

static int save_db(void)
{
    char *buf = (char *)malloc(64 + (size_t)ninst * 52);
    int i, n, ok;
    if (!buf) return 0;
    n = sprintf(buf, "# installed packages: NAME VERSION (pkg keeps this up to date)\n");
    for (i = 0; i < ninst; i++) n += sprintf(buf + n, "%s %s\n", inst[i].name, inst[i].ver);
    vfs_mkdirs(PKG_DIR);
    ok = vfs_save(PKG_DB, buf, n);
    free(buf);
    return ok;
}

static int db_find(const char *name)
{
    int i;
    for (i = 0; i < ninst; i++) if (!strcmp(inst[i].name, name)) return i;
    return -1;
}

static Pkg *find(const char *name)
{
    int i;
    for (i = 0; i < npk; i++) if (!strcmp(pk[i].name, name)) return &pk[i];
    return 0;
}

static int rm_tree(const char *path)
{
    int isdir = 0;
    if (!vfs_stat(path, &isdir, 0)) return 1;
    if (isdir) {
        void *d;
        vdirent e;
        char c[VFS_PATH];
        int again = 1;
        while (again && (d = vfs_opendir(path))) {
            again = 0;
            while (vfs_readdir(d, &e) == 1) {
                if (!strcmp(e.name, ".") || !strcmp(e.name, "..")) continue;
                snprintf(c, sizeof c, "%.150s/%.100s", path, e.name);
                vfs_closedir(d);
                if (!rm_tree(c)) return 0;
                again = 1;
                break;
            }
            if (!again) vfs_closedir(d);
        }
    }
    return vfs_remove(path);
}

static uint32_t du(const char *path, int *files)
{
    void *d;
    vdirent e;
    uint32_t n = 0;
    char c[VFS_PATH];
    if (!(d = vfs_opendir(path))) return 0;
    while (vfs_readdir(d, &e) == 1) {
        if (!strcmp(e.name, ".") || !strcmp(e.name, "..")) continue;
        if (e.isdir) {
            snprintf(c, sizeof c, "%.150s/%.100s", path, e.name);
            n += du(c, files);
        } else { n += e.size; (*files)++; }
    }
    vfs_closedir(d);
    return n;
}

static void show_size(uint32_t n)
{
    if (n < 10240) con_printf("%5u B ", (unsigned)n);
    else con_printf("%5u KB", (unsigned)((n + 1023) / 1024));
}

/* commands.txt from what is in /bin/pkg: NAME.cbc and *.sh of each package */
static void write_commands(void)
{
    char *buf;
    int i, n = 0, cap = 64 + ninst * 400;
    if (!(buf = (char *)malloc((size_t)cap))) return;
    n += snprintf(buf, (size_t)cap, "# commands of installed packages (made by pkg)\n");
    for (i = 0; i < ninst; i++) {
        char dir[VFS_PATH], p[VFS_PATH];
        void *d;
        vdirent e;
        snprintf(dir, sizeof dir, PKG_DIR "/%s", inst[i].name);
        snprintf(p, sizeof p, "%s/%s.cbc", dir, inst[i].name);
        if (vfs_stat(p, 0, 0) && n < cap - 200) n += snprintf(buf + n, (size_t)(cap - n), "%s %s\n", inst[i].name, p);
        if (!(d = vfs_opendir(dir))) continue;
        while (vfs_readdir(d, &e) == 1)
            if (!e.isdir && ends(e.name, ".sh") && n < cap - 200)
                n += snprintf(buf + n, (size_t)(cap - n), "%.*s %s/%s\n", (int)strlen(e.name) - 3, e.name, dir, e.name);
        vfs_closedir(d);
    }
    vfs_save(PKG_CMDS, buf, n);
    free(buf);
    shell_pkg_commands_changed();
}

static int fetch_index(int verbose)
{
    char url[220], err[160];
    snprintf(url, sizeof url, "%s/index.txt", g_net.pkg_repo);
    if (verbose) { con_printf("reading %s\n", url); con_flush(); }
    vfs_mkdirs(PKG_DIR);
    if (net_fetch(url, PKG_INDEX, 1, err, sizeof err)) { con_printf("pkg: %s\n", err); return 0; }
    return 1;
}

/* the index: the repository's (fetched once), or else the SD card's
 * /packages folder; either way the installed list too */
static int open_index(int refresh)
{
    char *txt;
    npk = 0;
    load_db();
    /* fetched when asked (refresh), or when there is no list at all: neither a
     * saved index nor a /packages folder. -1: never */
    if (net_supported() && refresh >= 0 && (refresh || (!vfs_stat(PKG_INDEX, 0, 0) && !vfs_stat(PKG_LOCAL, 0, 0)))) fetch_index(1);
    if ((txt = vfs_load(PKG_INDEX, 0, 0))) { parse_index(txt); free(txt); }
    {   /* /packages on the SD card: added (and preferred when there is no network) */
        void *d = vfs_opendir(PKG_LOCAL);
        vdirent e;
        if (d) {
            while (vfs_readdir(d, &e) == 1) {
                char dir[VFS_PATH];
                Pkg tmp, *have;
                if (!e.isdir || !valid_name(e.name)) continue;
                snprintf(dir, sizeof dir, PKG_LOCAL "/%s", e.name);
                if (!read_local(dir, &tmp)) continue;
                have = find(tmp.name);
                if (!have) { if (grow()) pk[npk++] = tmp; }
                else if (!net_supported() || !version_newer(have->version, tmp.version)) *have = tmp;
            }
            vfs_closedir(d);
        }
    }
    if (!npk && !ninst) { con_puts("pkg: no package list (no Wi-Fi and no " PKG_LOCAL " folder)\n"); return 0; }
    return 1;
}

static void close_index(void) { free(pk); pk = 0; npk = pkcap = 0; free(inst); inst = 0; ninst = 0; }

static int install_one(Pkg *p, int depth);

static int install_named(const char *name, int depth)
{
    Pkg *p = find(name);
    if (!p) { con_printf("pkg: no package called %s (pkg list shows them)\n", name); return 1; }
    return install_one(p, depth);
}

/* copy or download every file into staging */
static int stage(const Pkg *p, const char *st)
{
    char path[VFS_PATH], url[300], err[160];
    int i;
    rm_tree(st);
    if (!vfs_mkdirs(st)) { con_printf("pkg: cannot make %s: %s\n", st, vfs_error()); return 0; }
    for (i = 0; i < p->nfiles; i++) {
        char *slash;
        snprintf(path, sizeof path, "%.150s/%.47s", st, nth(p->files, i));
        if ((slash = strrchr(path, '/')) && slash > path + strlen(st)) { *slash = 0; vfs_mkdirs(path); *slash = '/'; }
        con_printf("  %s\n", nth(p->files, i));
        con_flush();
        if (p->local[0]) {
            char from[VFS_PATH];
            snprintf(from, sizeof from, "%.150s/%.47s", p->local, nth(p->files, i));
            if (!vfs_copy(from, path)) { con_printf("pkg: cannot copy %s: %s\n", from, vfs_error()); return 0; }
        } else {
            snprintf(url, sizeof url, "%s/%s/%s", g_net.pkg_repo, p->name, nth(p->files, i));
            if (net_fetch(url, path, 1, err, sizeof err)) { con_printf("pkg: %s: %s\n", nth(p->files, i), err); return 0; }
        }
    }
    {   /* pkg.txt goes with it, so the installed folder describes itself */
        char m[400];
        int n = snprintf(m, sizeof m, "version: %s\ndesc: %s\n", p->version, p->desc);
        if (p->run[0]) n += snprintf(m + n, sizeof m - (size_t)n, "run: %s\n", p->run);
        snprintf(path, sizeof path, "%.150s/pkg.txt", st);
        vfs_save(path, m, n);
    }
    return 1;
}

static void unlink_extras(const char *name)
{
    char dir[VFS_PATH], to[VFS_PATH];
    void *d;
    vdirent e;
    snprintf(dir, sizeof dir, PKG_DIR "/%s", name);
    if (!(d = vfs_opendir(dir))) return;
    while (vfs_readdir(d, &e) == 1) {
        if (ends(e.name, ".theme")) snprintf(to, sizeof to, "/bin/themes/%s", e.name);
        else if (ends(e.name, ".h")) snprintf(to, sizeof to, "/include/%s", e.name);
        else continue;
        vfs_remove(to);
    }
    vfs_closedir(d);
}

static int install_one(Pkg *p, int depth)
{
    char st[VFS_PATH], dir[VFS_PATH], path[VFS_PATH];
    int i, k;
    if (depth > 4) { con_puts("pkg: packages need each other in a loop\n"); return 1; }
    for (i = 0; i < p->nneeds; i++) {
        if (db_find(nth(p->needs, i)) >= 0) continue;
        con_printf("%s needs %s\n", p->name, nth(p->needs, i));
        if (install_named(nth(p->needs, i), depth + 1)) return 1;
    }
    con_printf("installing %s %s%s\n", p->name, p->version, p->local[0] ? " from the SD card" : "");
    snprintf(st, sizeof st, PKG_STAGE "/%s", p->name);
    snprintf(dir, sizeof dir, PKG_DIR "/%s", p->name);
    if (!stage(p, st)) { rm_tree(st); return 1; }
    /* the old version goes; the user's data files move to the new one */
    if (vfs_stat(dir, 0, 0)) {
        for (i = 0; i < p->ndata; i++) {
            char from[VFS_PATH];
            snprintf(from, sizeof from, "%.150s/%.47s", dir, nth(p->data, i));
            snprintf(path, sizeof path, "%.150s/%.47s", st, nth(p->data, i));
            if (vfs_stat(from, 0, 0) && vfs_copy(from, path)) con_printf("  %s (yours, kept)\n", nth(p->data, i));
        }
        unlink_extras(p->name);
        if (!rm_tree(dir)) { con_printf("pkg: cannot remove the old %s: %s\n", dir, vfs_error()); return 1; }
    }
    vfs_mkdirs(PKG_DIR);
    if (!vfs_rename(st, dir)) {
        con_printf("pkg: cannot move %s to %s: %s\n", st, dir, vfs_error());
        return 1;
    }
    rm_tree(PKG_STAGE);                 /* staging is emptied after every install */
    for (i = 0; i < p->nfiles; i++) {   /* headers and themes */
        const char *f = nth(p->files, i), *base = strrchr(f, '/') ? strrchr(f, '/') + 1 : f;
        char to[VFS_PATH];
        if (ends(base, ".theme")) { vfs_mkdirs("/bin/themes"); snprintf(to, sizeof to, "/bin/themes/%s", base); }
        else if (ends(base, ".h")) { vfs_mkdirs("/include"); snprintf(to, sizeof to, "/include/%s", base); }
        else continue;
        snprintf(path, sizeof path, "%.150s/%.47s", dir, f);
        vfs_copy(path, to);
    }
    if (p->run[0]) {
        char out[VFS_PATH], bin[VFS_PATH];
        int line;
        snprintf(path, sizeof path, "%s/%s", dir, p->run);
        snprintf(bin, sizeof bin, "%s/%s.cbc", dir, p->name);
        con_printf("  compiling %s: ", p->run);
        con_flush();
        if (shell_compile(path, out, &line) == 0) {
            if (strcmp(out, bin)) { vfs_copy(out, bin); vfs_remove(out); }
            con_printf("  type '%s' to run it\n", p->name);
        } else con_printf("  could not compile it; the source is in %s\n", dir);
    }
    k = db_find(p->name);
    if (k < 0 && ninst < MAX_PKGS) k = ninst++;
    if (k >= 0) {
        snprintf(inst[k].name, sizeof inst[k].name, "%s", p->name);
        snprintf(inst[k].ver, sizeof inst[k].ver, "%s", p->version);
        if (!save_db()) con_printf("pkg: cannot save %s\n", PKG_DB);
    }
    write_commands();
    return 0;
}

static int remove_one(const char *name, int ask, int purge)
{
    char path[VFS_PATH];
    int k = db_find(name), files = 0, key, i;
    uint32_t n;
    if (k < 0) { con_printf("pkg: %s is not installed\n", name); return 1; }
    for (i = 0; i < ninst; i++)                  /* something else needs it? */
        if (strcmp(inst[i].name, name)) {
            Pkg *p = find(inst[i].name);
            int j;
            for (j = 0; p && j < p->nneeds; j++)
                if (!strcmp(nth(p->needs, j), name)) con_printf("note: %s needs %s\n", p->name, name);
        }
    snprintf(path, sizeof path, PKG_DIR "/%s", name);
    if (ask) {
        n = du(path, &files);
        con_printf("Remove %s %s (%d file%s, ", name, inst[k].ver, files, files == 1 ? "" : "s");
        show_size(n);
        con_puts(")? [y/N] ");
        con_flush();
        key = con_getkey();
        con_printf("%c\n", key >= 32 && key < 127 ? key : ' ');
        if (key != 'y' && key != 'Y') { con_printf("kept %s\n", name); return 0; }
    }
    unlink_extras(name);
    if (!rm_tree(path)) { con_printf("pkg: cannot remove %s: %s\n", path, vfs_error()); return 1; }
    if (purge) {                                 /* its settings too */
        snprintf(path, sizeof path, CONF_DIR "/%s.cfg", name);
        vfs_remove(path);
    }
    memmove(&inst[k], &inst[k + 1], (size_t)(ninst - k - 1) * sizeof inst[0]);
    ninst--;
    save_db();
    write_commands();
    con_printf("removed %s\n", name);
    return 0;
}

static int contains(const char *hay, const char *w)
{
    size_t n = strlen(w);
    for (; *hay; hay++) if (!strncasecmp(hay, w, n)) return 1;
    return 0;
}

static void list(const char *word, int installed_only)
{
    int i, shown = 0, w = con_cols();
    uint32_t total = 0;
    for (i = 0; i < npk; i++) {
        Pkg *p = &pk[i];
        int k = db_find(p->name);
        char mark = k < 0 ? ' ' : version_newer(p->version, inst[k].ver) ? '^' : '*';
        if (installed_only && k < 0) continue;
        if (word && !contains(p->name, word) && !contains(p->desc, word)) continue;
        con_printf("%c %-12s %-6s %.*s\n", mark, p->name, p->version, w - 23 > 0 ? w - 23 : 0, p->desc);
        shown++;
    }
    if (installed_only)
        for (i = 0; i < ninst; i++) {
            char d[VFS_PATH];
            int files = 0;
            snprintf(d, sizeof d, PKG_DIR "/%s", inst[i].name);
            total += du(d, &files);
            if (!find(inst[i].name)) { con_printf("* %-12s %-6s\n", inst[i].name, inst[i].ver); shown++; }
        }
    if (!shown) con_puts(word ? "nothing matches\n" : installed_only ? "no packages installed\n" : "no packages\n");
    else {
        if (installed_only) { con_printf("%d installed, ", ninst); show_size(total); con_puts(" in " PKG_DIR "\n"); }
        con_puts("(* installed, ^ newer version: pkg update)\n");
    }
}

static void info(const char *name)
{
    Pkg *p = find(name);
    int i, k = db_find(name);
    if (!p) { con_printf("pkg: no package called %s\n", name); return; }
    con_printf("%s %s\n  %s\n", p->name, p->version, p->desc);
    con_puts("  files:");
    for (i = 0; i < p->nfiles; i++) con_printf(" %s", nth(p->files, i));
    con_puts("\n");
    if (p->nneeds) { con_puts("  needs:"); for (i = 0; i < p->nneeds; i++) con_printf(" %s", nth(p->needs, i)); con_puts("\n"); }
    if (p->run[0]) con_printf("  command: %s\n", p->name);
    if (p->local[0]) con_printf("  from: %s\n", p->local);
    if (k >= 0) con_printf("  installed: %s in " PKG_DIR "/%s\n", inst[k].ver, p->name);
    else con_puts("  not installed\n");
}

int c_pkg(int argc, char **argv)
{
    const char *cmd = argc > 1 ? argv[1] : "help";
    int i, rc = 0;
    if (!vfs_mounted()) { con_puts("pkg: no SD card\n"); return 1; }
    if (!strcmp(cmd, "refresh")) {
        if (!open_index(1)) return 1;
        con_printf("%d packages\n", npk);
    } else if (!strcmp(cmd, "installed") || ((!strcmp(cmd, "list") || !strcmp(cmd, "ls")) && argc > 2 && !strcmp(argv[2], "-i"))) {
        if (!open_index(-1)) { load_db(); if (!inst) return 1; }
        list(0, 1);
    } else if (!strcmp(cmd, "list") || !strcmp(cmd, "ls") || !strcmp(cmd, "search")) {
        if (!open_index(0)) return 1;
        list(!strcmp(cmd, "search") && argc > 2 ? argv[2] : 0, 0);
    } else if (!strcmp(cmd, "info") && argc > 2) {
        if (!open_index(0)) return 1;
        info(argv[2]);
    } else if (!strcmp(cmd, "install") && argc > 2) {
        if (!open_index(0)) return 1;
        for (i = 2; i < argc && !rc; i++) {
            int isdir = 0;
            char dir[VFS_PATH];
            if (strchr(argv[i], '/') && vfs_resolve(argv[i], dir) && vfs_stat(dir, &isdir, 0) && isdir) {
                Pkg lp;                             /* a folder: pkg install /sd/mypkg */
                if (!read_local(dir, &lp)) { con_printf("pkg: %s has no pkg.txt\n", dir); rc = 1; break; }
                rc = install_one(&lp, 0);
                continue;
            }
            if (!find(argv[i]) && net_supported() && fetch_index(0)) {   /* maybe it is new */
                close_index();
                if (!open_index(0)) return 1;
            }
            rc = install_named(argv[i], 0);
        }
    } else if ((!strcmp(cmd, "remove") || !strcmp(cmd, "rm") || !strcmp(cmd, "purge")) && argc > 2) {
        int ask = 1;
        open_index(-1);
        if (!inst) return 1;
        for (i = 2; i < argc; i++) if (!strcmp(argv[i], "-y")) ask = 0;
        for (i = 2; i < argc; i++) if (strcmp(argv[i], "-y")) rc |= remove_one(argv[i], ask, cmd[0] == 'p');
    } else if (!strcmp(cmd, "update") || !strcmp(cmd, "upgrade")) {
        int n = 0;
        if (!open_index(1)) return 1;
        for (i = 0; i < ninst && !rc; i++) {
            Pkg *p = find(inst[i].name);
            if (!p || (argc > 2 && strcmp(argv[2], p->name))) continue;
            if (!version_newer(p->version, inst[i].ver)) continue;
            con_printf("%s %s -> %s\n", p->name, inst[i].ver, p->version);
            rc = install_one(p, 0);
            n++;
        }
        if (!n && !rc) con_puts("everything is up to date\n");
    } else {
        con_puts("usage: pkg list | search WORD | info NAME | installed\n"
                 "       pkg install NAME... | install /path/to/folder\n"
                 "       pkg update [NAME] | refresh\n"
                 "       pkg remove [-y] NAME... | purge NAME (and its settings)\n");
        con_printf("installed in " PKG_DIR "; from %s or " PKG_LOCAL " on the SD card\n", g_net.pkg_repo);
        rc = argc > 1 && strcmp(cmd, "help");
    }
    close_index();
    return rc;
}

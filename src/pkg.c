/* pkg.c - the package manager: `pkg`.
 *
 * A repository (net.cfg pkg_repo, by default the pkg/ folder of the
 * CalcIDE GitHub repository) holds index.txt and one folder per package.
 * index.txt (made by tools/make_pkg_index.py) has one block per package,
 * blank lines between them:
 *
 *   name: snake
 *   version: 1.0
 *   desc: Snake for the arrow keys
 *   files: snake.c
 *   run: snake.c
 *   needs: other-package
 *   chip: rp2350         (optional: only installs on that chip)
 *
 * `pkg install snake` downloads the files to /pkg/snake/. If `run:` names
 * a program, it is compiled to /bin/snake.cbc, so typing `snake` runs it.
 * The installed packages are listed in /bin/pkg/installed.txt.
 */
#include <stdint.h>
#include "netcmds.h"
#include "net.h"
#include "netcfg.h"
#include "console.h"
#include "vfs.h"
#include "hal.h"
#include "shell.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

#define PKG_DIR     "/bin/pkg"
#define PKG_INDEX   PKG_DIR "/index.txt"
#define PKG_DB      PKG_DIR "/installed.txt"
#define PKG_ROOT    "/pkg"
#define MAX_PKGS    128
#define MAX_FILES   24

int version_newer(const char *a, const char *b);     /* update.c */

typedef struct {
    char name[32], version[16], desc[80], run[48];
    char files[MAX_FILES][48];
    int nfiles;
    char needs[4][32];
    int nneeds;
    char data[4][48];          /* files the user changes: kept on upgrade and remove */
    int ndata;
    char chip[16];             /* "rp2350": that chip only ("" any) */
} Pkg;

static Pkg *pk;         /* the index */
static int npk;
static char inst_name[MAX_PKGS][32], inst_ver[MAX_PKGS][16];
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
            if (npk >= MAX_PKGS || !valid_name(v)) continue;
            cur = &pk[npk++];
            memset(cur, 0, sizeof *cur);
            snprintf(cur->name, sizeof cur->name, "%s", v);
            strcpy(cur->version, "0");
        } else if (!cur) continue;
        else if (!strcmp(k, "version")) snprintf(cur->version, sizeof cur->version, "%s", v);
        else if (!strcmp(k, "desc")) snprintf(cur->desc, sizeof cur->desc, "%s", v);
        else if (!strcmp(k, "chip")) snprintf(cur->chip, sizeof cur->chip, "%s", v);
        else if (!strcmp(k, "run")) { if (valid_file(v)) snprintf(cur->run, sizeof cur->run, "%s", v); }
        else if (!strcmp(k, "data")) {
            char *w = strtok(v, " ,");
            for (; w; w = strtok(0, " ,"))
                if (cur->ndata < 4 && valid_file(w) && strlen(w) < 48) strcpy(cur->data[cur->ndata++], w);
        }
        else if (!strcmp(k, "files") || !strcmp(k, "needs")) {
            char *w = strtok(v, " ,");
            for (; w; w = strtok(0, " ,")) {
                if (k[0] == 'f' && cur->nfiles < MAX_FILES && valid_file(w) && strlen(w) < 48)
                    strcpy(cur->files[cur->nfiles++], w);
                else if (k[0] == 'n' && cur->nneeds < 4 && valid_name(w))
                    strcpy(cur->needs[cur->nneeds++], w);
            }
        }
    }
}

static void load_db(void)
{
    char *txt = vfs_load(PKG_DB, 0, 0), *line, *next;
    ninst = 0;
    if (!txt) return;
    for (line = txt; line && *line && ninst < MAX_PKGS; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if (*line == '#') continue;
        if (sscanf(line, "%31s %15s", inst_name[ninst], inst_ver[ninst]) == 2) ninst++;
    }
    free(txt);
}

static int save_db(void)
{
    char *buf = malloc(64 + (size_t)ninst * 52);
    int i, n, ok;
    if (!buf) return 0;
    n = sprintf(buf, "# installed packages: NAME VERSION (pkg keeps this up to date)\n");
    for (i = 0; i < ninst; i++) n += sprintf(buf + n, "%s %s\n", inst_name[i], inst_ver[i]);
    ok = vfs_save(PKG_DB, buf, n);
    free(buf);
    return ok;
}

static int db_find(const char *name)
{
    int i;
    for (i = 0; i < ninst; i++) if (!strcmp(inst_name[i], name)) return i;
    return -1;
}

static Pkg *find(const char *name)
{
    int i;
    for (i = 0; i < npk; i++) if (!strcmp(pk[i].name, name)) return &pk[i];
    return 0;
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

/* the index from the SD card, fetching it first if there is none */
static int open_index(int refresh)
{
    char *txt;
    if (!pk && !(pk = malloc(sizeof(Pkg) * MAX_PKGS))) { con_puts("pkg: out of memory\n"); return 0; }
    if (refresh || !vfs_stat(PKG_INDEX, 0, 0)) {
        if (!net_supported()) { con_printf("pkg: %s\n", net_strerror(NET_ENOTSUP)); return 0; }
        if (!fetch_index(1)) return 0;
    }
    if (!(txt = vfs_load(PKG_INDEX, 0, 0))) { con_printf("pkg: cannot read %s\n", PKG_INDEX); return 0; }
    parse_index(txt);
    free(txt);
    load_db();
    return 1;
}

static void close_index(void) { free(pk); pk = 0; npk = 0; }

static int install_one(Pkg *p, int depth);

static int install_named(const char *name, int depth)
{
    Pkg *p = find(name);
    if (!p) { con_printf("pkg: no package called %s (try: pkg list)\n", name); return 1; }
    return install_one(p, depth);
}

static int is_data(const Pkg *p, const char *f)
{
    int i;
    for (i = 0; i < p->ndata; i++) if (!strcmp(p->data[i], f)) return 1;
    return 0;
}

static int install_one(Pkg *p, int depth)
{
    char dir[VFS_PATH], path[VFS_PATH], url[300], err[160];
    int i, k;
    if (depth > 4) { con_puts("pkg: packages need each other in a loop\n"); return 1; }
    if (p->chip[0] && strcasecmp(p->chip, hal_chip()) && strcmp(hal_chip(), "host")) {
        con_printf("pkg: %s only runs on an %s; this PicoCalc has an %s, so it was not installed\n",
                   p->name, p->chip, hal_chip());
        return 1;
    }
    for (i = 0; i < p->nneeds; i++) {
        k = db_find(p->needs[i]);
        if (k >= 0) continue;
        con_printf("%s needs %s\n", p->name, p->needs[i]);
        if (install_named(p->needs[i], depth + 1)) return 1;
    }
    con_printf("installing %s %s\n", p->name, p->version);
    snprintf(dir, sizeof dir, PKG_ROOT "/%s", p->name);
    if (!vfs_mkdirs(dir)) { con_printf("pkg: cannot make %s: %s\n", dir, vfs_error()); return 1; }
    for (i = 0; i < p->nfiles; i++) {
        char *slash;
        snprintf(path, sizeof path, "%.*s/%.47s", (int)(sizeof path) - 50, dir, p->files[i]);
        if ((slash = strrchr(path, '/')) && slash > path + strlen(dir)) {
            *slash = 0;
            vfs_mkdirs(path);
            *slash = '/';
        }
        if (is_data(p, p->files[i]) && vfs_stat(path, 0, 0)) {   /* the user's own data stays */
            con_printf("  %s (kept)\n", p->files[i]);
            continue;
        }
        snprintf(url, sizeof url, "%s/%s/%s", g_net.pkg_repo, p->name, p->files[i]);
        con_printf("  %s\n", p->files[i]);
        con_flush();
        if (net_fetch(url, path, 1, err, sizeof err)) { con_printf("pkg: %s: %s\n", p->files[i], err); return 1; }
    }
    /* a package's scripts (NAME.sh) go to /bin, its themes to /bin/themes,
     * its headers (NAME.h) to /include for programs to #include */
    for (i = 0; i < p->nfiles; i++) {
        const char *f = p->files[i], *base = strrchr(f, '/') ? strrchr(f, '/') + 1 : f;
        size_t l = strlen(base);
        char to[VFS_PATH];
        if (l > 3 && !strcasecmp(base + l - 3, ".sh")) snprintf(to, sizeof to, "/bin/%s", base);
        else if (l > 6 && !strcasecmp(base + l - 6, ".theme")) { vfs_mkdirs("/bin/themes"); snprintf(to, sizeof to, "/bin/themes/%s", base); }
        else if (l > 2 && !strcasecmp(base + l - 2, ".h")) { vfs_mkdirs("/include"); snprintf(to, sizeof to, "/include/%s", base); }
        else continue;
        snprintf(path, sizeof path, "%.*s/%.47s", (int)(sizeof path) - 50, dir, f);
        if (vfs_copy(path, to)) con_printf("  %s -> %s\n", base, to);
    }
    if (p->run[0]) {
        char out[VFS_PATH], bin[VFS_PATH];
        int line;
        snprintf(path, sizeof path, "%s/%s", dir, p->run);
        snprintf(bin, sizeof bin, "/bin/%s.cbc", p->name);
        con_printf("  compiling %s: ", p->run);
        con_flush();
        if (shell_compile(path, out, &line) == 0 && vfs_copy(out, bin)) {
            vfs_remove(out);
            con_printf("  type '%s' to run it\n", p->name);
        } else
            con_printf("  could not compile it here; the source is in %s\n", dir);
    }
    k = db_find(p->name);
    if (k < 0 && ninst < MAX_PKGS) k = ninst++;
    if (k >= 0) {
        snprintf(inst_name[k], sizeof inst_name[k], "%s", p->name);
        snprintf(inst_ver[k], sizeof inst_ver[k], "%s", p->version);
        if (!save_db()) con_printf("pkg: cannot save %s\n", PKG_DB);
    }
    return 0;
}

static int rm_tree(const char *path)
{
    int isdir = 0;
    if (!vfs_stat(path, &isdir, 0)) return 1;
    if (isdir) {
        void *d;
        vdirent e;
        char child[VFS_PATH];
        while ((d = vfs_opendir(path)) != 0) {
            int got = vfs_readdir(d, &e) == 1;
            if (got) snprintf(child, sizeof child, "%s/%s", path, e.name);
            vfs_closedir(d);
            if (!got) break;
            if (!rm_tree(child)) return 0;
        }
    }
    return vfs_remove(path);
}

/* bytes used by a file or folder, and how many files */
static uint32_t du(const char *path, int *files)
{
    int isdir = 0;
    uint32_t size = 0, total = 0;
    if (!vfs_stat(path, &isdir, &size)) return 0;
    if (!isdir) { (*files)++; return size; }
    {
        void *d = vfs_opendir(path);
        vdirent e;
        char child[VFS_PATH];
        if (!d) return 0;
        while (vfs_readdir(d, &e) == 1) {
            if (!strcmp(e.name, ".") || !strcmp(e.name, "..")) continue;
            snprintf(child, sizeof child, "%s/%s", path, e.name);
            total += du(child, files);
        }
        vfs_closedir(d);
    }
    return total;
}

/* a package's files in /pkg/NAME plus its program /bin/NAME.cbc */
static uint32_t pkg_size(const char *name, int *files)
{
    char path[VFS_PATH];
    uint32_t n;
    *files = 0;
    snprintf(path, sizeof path, PKG_ROOT "/%s", name);
    n = du(path, files);
    snprintf(path, sizeof path, "/bin/%s.cbc", name);
    return n + du(path, files);
}

static void show_size(uint32_t n)
{
    if (n < 1024) con_printf("%5u B ", (unsigned)n);
    else con_printf("%5u KB", (unsigned)((n + 1023) / 1024));
}

/* pkg installed: works without the network; the cached index (if any)
 * marks packages that have a newer version */
static void list_installed(void)
{
    int i, files, w = con_cols();
    uint32_t total = 0;
    if (!ninst) { con_puts("no packages installed (pkg list shows what there is)\n"); return; }
    for (i = 0; i < ninst; i++) {
        Pkg *p = find(inst_name[i]);
        uint32_t n = pkg_size(inst_name[i], &files);
        total += n;
        con_printf("%c %-10s %-5s ", p && version_newer(p->version, inst_ver[i]) ? '^' : '*',
                   inst_name[i], inst_ver[i]);
        show_size(n);
        con_printf(" %2d file%s", files, files == 1 ? " " : "s");
        if (w >= 64 && p) con_printf("  %.*s", w - 43, p->desc);
        con_puts("\n");
    }
    con_printf("%d package%s, ", ninst, ninst == 1 ? "" : "s");
    show_size(total);
    con_puts(" in all (^ newer version: pkg upgrade)\n");
}

/* the scripts and themes a package put in /bin (see install_one) */
static void unlink_extras(const char *name)
{
    char dir[VFS_PATH];
    void *d;
    vdirent e;
    snprintf(dir, sizeof dir, PKG_ROOT "/%s", name);
    if (!(d = vfs_opendir(dir))) return;
    while (vfs_readdir(d, &e) == 1) {
        size_t l = strlen(e.name);
        char to[VFS_PATH];
        if (l > 3 && !strcasecmp(e.name + l - 3, ".sh")) snprintf(to, sizeof to, "/bin/%s", e.name);
        else if (l > 6 && !strcasecmp(e.name + l - 6, ".theme")) snprintf(to, sizeof to, "/bin/themes/%s", e.name);
        else if (l > 2 && !strcasecmp(e.name + l - 2, ".h")) snprintf(to, sizeof to, "/include/%s", e.name);
        else continue;
        vfs_remove(to);
    }
    vfs_closedir(d);
}

static int remove_one(const char *name, int ask)
{
    char path[VFS_PATH];
    int k = db_find(name), files, key;
    uint32_t n;
    if (k < 0) { con_printf("pkg: %s is not installed\n", name); return 1; }
    for (k = 0; k < ninst; k++)                  /* something else needs it? */
        if (strcmp(inst_name[k], name)) {
            Pkg *p = find(inst_name[k]);
            int j;
            for (j = 0; p && j < p->nneeds; j++)
                if (!strcmp(p->needs[j], name)) con_printf("note: %s needs %s\n", p->name, name);
        }
    k = db_find(name);
    if (ask) {
        n = pkg_size(name, &files);
        con_printf("Remove %s %s (%d file%s, ", name, inst_ver[k], files, files == 1 ? "" : "s");
        show_size(n);
        con_puts(")? [y/N] ");
        con_flush();
        key = con_getkey();
        con_printf("%c\n", key >= 32 && key < 127 ? key : ' ');
        if (key != 'y' && key != 'Y') { con_printf("kept %s\n", name); return 0; }
    }
    unlink_extras(name);
    snprintf(path, sizeof path, PKG_ROOT "/%s", name);
    {
        Pkg *p = find(name);
        int j, kept = 0;
        for (j = 0; p && j < p->ndata; j++) {    /* the user's data stays in /pkg/NAME */
            char f[VFS_PATH];
            snprintf(f, sizeof f, "%.100s/%.47s", path, p->data[j]);
            if (vfs_stat(f, 0, 0)) kept++;
        }
        if (kept) {
            void *d;
            vdirent e;
            char c[VFS_PATH];
            int again = 1;
            while (again && (d = vfs_opendir(path))) {
                again = 0;
                while (vfs_readdir(d, &e) == 1) {
                    int keep = 0;
                    for (j = 0; j < p->ndata; j++) if (!strcmp(p->data[j], e.name)) keep = 1;
                    if (keep || !strcmp(e.name, ".") || !strcmp(e.name, "..")) continue;
                    snprintf(c, sizeof c, "%.100s/%.50s", path, e.name);
                    vfs_closedir(d);
                    d = 0;
                    if (!rm_tree(c)) { con_printf("pkg: cannot remove %s: %s\n", c, vfs_error()); return 1; }
                    again = 1;
                    break;
                }
                if (d) vfs_closedir(d);
            }
            con_printf("kept your data in %s\n", path);
        } else if (!rm_tree(path)) { con_printf("pkg: cannot remove %s: %s\n", path, vfs_error()); return 1; }
    }
    snprintf(path, sizeof path, "/bin/%s.cbc", name);
    vfs_remove(path);
    memmove(inst_name[k], inst_name[k + 1], (size_t)(ninst - k - 1) * sizeof inst_name[0]);
    memmove(inst_ver[k], inst_ver[k + 1], (size_t)(ninst - k - 1) * sizeof inst_ver[0]);
    ninst--;
    save_db();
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
    for (i = 0; i < npk; i++) {
        Pkg *p = &pk[i];
        int k = db_find(p->name);
        char mark = k < 0 ? ' ' : version_newer(p->version, inst_ver[k]) ? '^' : '*';
        if (installed_only && k < 0) continue;
        if (word && !contains(p->name, word) && !contains(p->desc, word)) continue;
        con_printf("%c %-12s %-6s %.*s\n", mark, p->name, p->version, w - 23 > 0 ? w - 23 : 0, p->desc);
        shown++;
    }
    if (installed_only)
        for (i = 0; i < ninst; i++)
            if (!find(inst_name[i])) { con_printf("* %-12s %-6s (no longer in the repository)\n", inst_name[i], inst_ver[i]); shown++; }
    if (!shown) con_puts(word ? "nothing matches\n" : "no packages\n");
    else con_puts("(* installed, ^ newer version available)\n");
}

static void info(const char *name)
{
    Pkg *p = find(name);
    int i, k = db_find(name);
    if (!p) { con_printf("pkg: no package called %s\n", name); return; }
    con_printf("%s %s\n  %s\n", p->name, p->version, p->desc);
    con_puts("  files:");
    for (i = 0; i < p->nfiles; i++) con_printf(" %s", p->files[i]);
    con_puts("\n");
    if (p->chip[0]) con_printf("  needs an %s\n", p->chip);
    if (p->nneeds) { con_puts("  needs:"); for (i = 0; i < p->nneeds; i++) con_printf(" %s", p->needs[i]); con_puts("\n"); }
    if (p->run[0]) con_printf("  runs as: %s\n", p->name);
    if (k >= 0) con_printf("  installed: %s in " PKG_ROOT "/%s\n", inst_ver[k], p->name);
    else con_puts("  not installed\n");
}

int c_pkg(int argc, char **argv)
{
    const char *cmd = argc > 1 ? argv[1] : "help";
    int i, rc = 0;
    if (!vfs_mounted()) { con_puts("pkg: no SD card\n"); return 1; }
    if (!strcmp(cmd, "update")) {
        if (!open_index(1)) return 1;
        con_printf("%d packages in %s\n", npk, g_net.pkg_repo);
        for (i = 0; i < ninst; i++) {
            Pkg *p = find(inst_name[i]);
            if (p && version_newer(p->version, inst_ver[i]))
                con_printf("  %s %s -> %s (pkg upgrade)\n", p->name, inst_ver[i], p->version);
        }
    } else if (!strcmp(cmd, "installed") || ((!strcmp(cmd, "list") || !strcmp(cmd, "ls")) && argc > 2 && !strcmp(argv[2], "-i"))) {
        if (!(pk = malloc(sizeof(Pkg) * MAX_PKGS))) return 1;
        npk = 0;
        if (vfs_stat(PKG_INDEX, 0, 0)) {
            char *txt = vfs_load(PKG_INDEX, 0, 0);
            if (txt) { parse_index(txt); free(txt); }
        }
        load_db();
        list_installed();
    } else if (!strcmp(cmd, "list") || !strcmp(cmd, "ls") || !strcmp(cmd, "search")) {
        const char *word = !strcmp(cmd, "search") && argc > 2 ? argv[2] : 0;
        if (!open_index(0)) return 1;
        list(word, 0);
    } else if (!strcmp(cmd, "info") && argc > 2) {
        if (!open_index(0)) return 1;
        info(argv[2]);
    } else if (!strcmp(cmd, "install") && argc > 2) {
        if (!open_index(0)) return 1;
        for (i = 2; i < argc && !rc; i++) {
            if (!find(argv[i])) {   /* maybe it is new: look again */
                if (!fetch_index(0) || !open_index(0)) return 1;
            }
            rc = install_named(argv[i], 0);
        }
    } else if ((!strcmp(cmd, "remove") || !strcmp(cmd, "rm") || !strcmp(cmd, "uninstall")) && argc > 2) {
        int ask = 1;
        if (!pk && !(pk = malloc(sizeof(Pkg) * MAX_PKGS))) return 1;
        npk = 0;
        if (vfs_stat(PKG_INDEX, 0, 0)) {
            char *txt = vfs_load(PKG_INDEX, 0, 0);
            if (txt) { parse_index(txt); free(txt); }
        }
        load_db();
        for (i = 2; i < argc; i++) if (!strcmp(argv[i], "-y")) ask = 0;
        for (i = 2; i < argc; i++) if (strcmp(argv[i], "-y")) rc |= remove_one(argv[i], ask);
    } else if (!strcmp(cmd, "upgrade")) {
        int n = 0;
        if (!open_index(1)) return 1;
        for (i = 0; i < ninst && !rc; i++) {
            Pkg *p = find(inst_name[i]);
            if (!p || (argc > 2 && strcmp(argv[2], p->name))) continue;
            if (!version_newer(p->version, inst_ver[i])) continue;
            rc = install_one(p, 0);
            n++;
        }
        if (!n && !rc) con_puts("everything is up to date\n");
    } else {
        con_puts("usage: pkg list | search WORD | info NAME | install NAME...\n"
                 "       pkg remove [-y] NAME... (asks first unless -y)\n"
                 "       pkg installed (with sizes) | update | upgrade [NAME]\n");
        con_printf("packages come from %s (net set pkg_repo ...)\n", g_net.pkg_repo);
        rc = argc > 1 && strcmp(cmd, "help");
    }
    close_index();
    return rc;
}

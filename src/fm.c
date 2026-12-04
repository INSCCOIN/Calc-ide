/* fm.c - `fm`: a two-pane file manager.
 *
 *   Tab or Left/Right  the other pane        Enter   open a folder / view a file
 *   Up/Down PgUp PgDn  move                  Bksp    the folder above
 *   C (F5)  copy to the other pane           M (F6)  move there
 *   N (F7)  new folder                       D (F8, Del)  delete
 *   R       rename                           E       edit     X  run
 *   Space   mark (C, M and D then act on all marked)   *  mark all/none
 *   K       encrypt a file (decrypt a .enc file)
 *   Esc or Q  quit (the shell goes to the active pane's folder)
 * At / the mounted image drives (D:, E:, ...) are listed as folders.
 */
#include "fm.h"
#include "console.h"
#include "lineedit.h"
#include "shell.h"
#include "vfs.h"
#include "hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define FM_MAX 256

typedef struct { char *name; int isdir; uint32_t size, fdt; int mark; } Ent;   /* isdir 2: a drive root */
typedef struct { char path[VFS_PATH]; Ent *e; int n, sel, top; } Pane;

static Pane pane[2];
static int act;

static int is_root(const char *p)
{
    return !strcmp(p, "/") || (p[0] && p[1] == ':' && p[2] == '/' && !p[3]);
}

static int ent_cmp(const void *a, const void *b)
{
    const Ent *x = (const Ent *)a, *y = (const Ent *)b;
    if (!strcmp(x->name, "..")) return -1;
    if (!strcmp(y->name, "..")) return 1;
    if (x->isdir != y->isdir) return y->isdir - x->isdir;   /* drives, folders, files */
    return strcasecmp(x->name, y->name);
}

static void pane_free(Pane *p)
{
    int i;
    for (i = 0; i < p->n; i++) free(p->e[i].name);
    p->n = 0;
}

static void pane_load(Pane *p, const char *keep)
{
    void *d;
    vdirent de;
    int i;
    pane_free(p);
    if (!p->e) p->e = (Ent *)calloc(FM_MAX, sizeof(Ent));
    if (!p->e) return;
    if (strcmp(p->path, "/")) { p->e[0].name = strdup(".."); p->e[0].isdir = 1; p->e[0].size = p->e[0].fdt = 0; p->e[0].mark = 0; p->n = 1; }
    else {
        int k;
        for (k = 0; k < vfs_drive_count() && p->n < FM_MAX; k++) {
            char letter, nm[4];
            const char *img;
            int ro;
            if (!vfs_drive_info(k, &letter, &img, &ro)) continue;
            snprintf(nm, sizeof nm, "%c:", letter);
            p->e[p->n].name = strdup(nm);
            p->e[p->n].isdir = 2;
            p->e[p->n].size = p->e[p->n].fdt = 0;
            p->e[p->n].mark = 0;
            if (p->e[p->n].name) p->n++;
        }
    }
    if ((d = vfs_opendir(p->path)) != 0) {
        while (p->n < FM_MAX && vfs_readdir(d, &de) == 1) {
            if (!strcmp(de.name, ".") || !strcmp(de.name, "..")) continue;
            p->e[p->n].name = strdup(de.name);
            p->e[p->n].isdir = de.isdir;
            p->e[p->n].size = de.size;
            p->e[p->n].fdt = de.fdt;
            p->e[p->n].mark = 0;
            if (p->e[p->n].name) p->n++;
        }
        vfs_closedir(d);
    }
    qsort(p->e, (size_t)p->n, sizeof(Ent), ent_cmp);
    if (p->sel >= p->n) p->sel = p->n ? p->n - 1 : 0;
    if (keep) for (i = 0; i < p->n; i++) if (!strcmp(p->e[i].name, keep)) p->sel = i;
}

static void join(char *out, const char *dir, const char *name)
{
    if (name[0] && name[1] == ':' && !name[2]) { snprintf(out, VFS_PATH, "%s/", name); return; }   /* a drive */
    if (!strcmp(name, "..") && dir[0] && dir[1] == ':' && is_root(dir)) { strcpy(out, "/"); return; }
    snprintf(out, VFS_PATH, "%.*s%s%.*s", 100, dir, strcmp(dir, "/") ? "/" : "", 50, name);
}

static void size_str(uint32_t n, char *out)
{
    if (n < 10000) sprintf(out, "%u", (unsigned)n);
    else if (n < 10000u * 1024) sprintf(out, "%uK", (unsigned)(n / 1024));
    else sprintf(out, "%uM", (unsigned)(n / (1024 * 1024)));
}

static const char *MON[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

/* "4 Dec 2026 14:30", or "" when the date is not known */
static void date_str(uint32_t fdt, char *out)
{
    unsigned d = fdt >> 16, t = fdt & 0xFFFF, m = (d >> 5) & 15;
    if (!d || m < 1 || m > 12) { out[0] = 0; return; }
    sprintf(out, "%u %s %u %02u:%02u", d & 31, MON[m - 1], 1980 + (d >> 9), t >> 11, (t >> 5) & 63);
}

static int marked(Pane *p, uint32_t *bytes)
{
    int i, n = 0;
    if (bytes) *bytes = 0;
    for (i = 0; i < p->n; i++) if (p->e[i].mark) { n++; if (bytes) *bytes += p->e[i].size; }
    return n;
}

static void bar(int y, const char *t, int fg, int bg)
{
    con_gotoxy(0, y);
    con_set_color(fg, bg);
    con_printf("%-*.*s", con_cols() - 1, con_cols() - 1, t);
    con_set_color(7, 0);
}

static void draw_pane(int i, int x, int w)
{
    Pane *p = &pane[i];
    int rows = con_rows() - 4, r;
    if (p->sel < p->top) p->top = p->sel;
    if (p->sel >= p->top + rows) p->top = p->sel - rows + 1;
    con_gotoxy(x, 0);
    con_set_color(i == act ? 0 : 7, i == act ? 11 : 8);
    {
        const char *s = p->path;
        int l = (int)strlen(s);
        if (l > w - 1) s += l - (w - 1);
        con_printf("%-*.*s", w - 1, w - 1, s);
    }
    con_set_color(8, 0);
    con_putc((char)0xB3);
    for (r = 0; r < rows; r++) {
        int k = p->top + r, on = k == p->sel;
        con_gotoxy(x, 1 + r);
        if (k >= p->n) { con_set_color(7, 0); con_printf("%-*s", w - 1, ""); }
        else {
            Ent *e = &p->e[k];
            char sz[12];
            int nw = w - 1;
            if (e->isdir == 2) strcpy(sz, "<drv>"); else if (e->isdir) strcpy(sz, "<dir>"); else size_str(e->size, sz);
            if (w >= 26) nw = w - 8;
            con_set_color(on ? (i == act ? 15 : 0) : (e->mark ? 11 : e->isdir == 2 ? 13 : e->isdir ? 14 : 7), on ? (i == act ? 1 : 7) : 0);
            con_putc(e->mark ? '*' : ' ');
            con_printf("%-*.*s", nw - 1, nw - 1, e->name);
            if (w >= 26) { con_set_color(on ? (i == act ? 14 : 0) : 8, on ? (i == act ? 1 : 7) : 0); con_printf(" %6.6s", sz); }
        }
        con_set_color(8, 0);
        con_putc((char)0xB3);
    }
}

static void draw(const char *msg)
{
    int cols = con_cols(), w = cols / 2, rows = con_rows();
    Pane *p = &pane[act];
    draw_pane(0, 0, w);
    draw_pane(1, w, cols - w);
    con_gotoxy(0, rows - 3);
    con_set_color(msg && *msg ? 11 : 8, 0);
    if (msg && *msg) con_printf(" %-*.*s", cols - 2, cols - 2, msg);
    else if (marked(p, 0)) {
        uint32_t b;
        char sz[12];
        int n = marked(p, &b);
        size_str(b, sz);
        con_set_color(11, 0);
        con_printf(" %d marked, %s bytes", n, sz);
        con_clear_eol();
    } else if (p->n && p->sel < p->n) {
        Ent *e = &p->e[p->sel];
        char sz[12], dt[24];
        size_str(e->size, sz);
        date_str(e->fdt, dt);
        if (e->isdir == 2) con_printf(" image drive %s", e->name);
        else if (e->isdir) con_printf(" %.*s  %s", cols - 22, e->name, dt);
        else con_printf(" %.*s %s  %s", cols - 26 > 8 ? cols - 26 : 8, e->name, sz, dt);
        con_clear_eol();
    } else con_clear_eol();
    if (cols >= 64) {
        bar(rows - 2, " Tab pane  Enter open  E edit  X run  R rename  K encrypt  Bksp up", 0, 7);
        bar(rows - 1, " Space mark  C copy  M move  N new folder  D delete  Esc quit", 0, 7);
    } else {
        bar(rows - 2, " Tab Enter E edit X run R ren K crypt", 0, 7);
        bar(rows - 1, " Spc mark C copy M move N dir D del", 0, 7);
    }
    con_default_color();
    con_flush();
}

static int ask(const char *label, char *buf, int cap)
{
    int rows = con_rows(), r;
    bar(rows - 2, label, 15, 4);
    bar(rows - 1, "", 7, 0);
    con_gotoxy(0, rows - 1);
    con_set_color(14, 1);
    con_cursor(1);
    le_keep_text = 1;
    r = le_readline(buf, cap, "", 0);
    con_cursor(0);
    con_set_color(7, 0);
    return r >= 0 && buf[0];
}

static int yes(const char *q)
{
    int k;
    bar(con_rows() - 1, q, 15, 4);
    con_flush();
    k = con_getkey();
    return k == 'y' || k == 'Y';
}

/* copy a file or a folder with everything in it */
static int copy_tree(const char *from, const char *to)
{
    int isdir = 0;
    if (!vfs_stat(from, &isdir, 0)) return 0;
    if (!isdir) return vfs_copy(from, to);
    if (!strncmp(to, from, strlen(from)) && (to[strlen(from)] == '/' || !to[strlen(from)])) return 0;  /* into itself */
    if (!vfs_stat(to, 0, 0) && !vfs_mkdir(to)) return 0;
    {
        void *d = vfs_opendir(from);
        vdirent e;
        char a[VFS_PATH], b[VFS_PATH];
        int ok = 1;
        if (!d) return 0;
        while (ok && vfs_readdir(d, &e) == 1) {
            if (!strcmp(e.name, ".") || !strcmp(e.name, "..")) continue;
            join(a, from, e.name);
            join(b, to, e.name);
            ok = copy_tree(a, b);
        }
        vfs_closedir(d);
        return ok;
    }
}

static int delete_tree(const char *path)
{
    int isdir = 0;
    if (!vfs_stat(path, &isdir, 0)) return 1;
    if (isdir) {
        void *d;
        vdirent e;
        char c[VFS_PATH];
        for (;;) {                           /* reopen after each removal */
            int got = 0;
            if (!(d = vfs_opendir(path))) break;
            while (vfs_readdir(d, &e) == 1) {
                if (!strcmp(e.name, ".") || !strcmp(e.name, "..")) continue;
                join(c, path, e.name);
                got = 1;
                break;
            }
            vfs_closedir(d);
            if (!got) break;
            if (!delete_tree(c)) return 0;
        }
    }
    return vfs_remove(path);
}

static void run_cmd(const char *verb, const char *path)
{
    char cmd[VFS_PATH + 16];
    snprintf(cmd, sizeof cmd, "%s \"%s\"", verb, path);
    con_default_color();
    con_clear();
    con_cursor(1);
    shell_exec(cmd);
    if (strcmp(verb, "edit")) {
        con_default_color();
        con_puts("\n-- press any key to return to fm --");
        con_getkey();
    }
    con_cursor(0);
    con_clear();
}

int c_fm(int argc, char **argv)
{
    int k, cur = con_cursor_on();
    char msg[80] = "";
    if (!vfs_mounted()) { con_puts("fm: no SD card\n"); return 1; }
    snprintf(pane[0].path, VFS_PATH, "%s", vfs_cwd);
    if (argc > 1 && !vfs_resolve(argv[1], pane[0].path)) snprintf(pane[0].path, VFS_PATH, "%s", vfs_cwd);
    if (argc > 2) { if (!vfs_resolve(argv[2], pane[1].path)) strcpy(pane[1].path, "/"); }
    else if (!pane[1].path[0]) strcpy(pane[1].path, "/");
    {
        int i, isdir;
        for (i = 0; i < 2; i++) if (!vfs_stat(pane[i].path, &isdir, 0) || !isdir) strcpy(pane[i].path, "/");
    }
    act = 0;
    pane_load(&pane[0], 0);
    pane_load(&pane[1], 0);
    con_cursor(0);
    con_clear();
    for (;;) {
        Pane *p = &pane[act], *o = &pane[!act];
        Ent *e = p->n ? &p->e[p->sel] : 0;
        char path[VFS_PATH], to[VFS_PATH], name[64];
        draw(msg);
        msg[0] = 0;
        k = con_getkey();
        if (e) join(path, p->path, e->name);
        else path[0] = 0;
        if (k == KEY_ESC || k == 'q' || k == 'Q') break;
        else if (k == '\t' || k == KEY_LEFT || k == KEY_RIGHT) act = !act;
        else if (k == KEY_UP) { if (p->sel > 0) p->sel--; }
        else if (k == KEY_DOWN) { if (p->sel + 1 < p->n) p->sel++; }
        else if (k == KEY_PGUP) { p->sel -= con_rows() - 5; if (p->sel < 0) p->sel = 0; }
        else if (k == KEY_PGDN) { p->sel += con_rows() - 5; if (p->sel >= p->n) p->sel = p->n ? p->n - 1 : 0; }
        else if (k == KEY_HOME) p->sel = 0;
        else if (k == KEY_END) p->sel = p->n ? p->n - 1 : 0;
        else if ((k == '\b' || k == 127) || ((k == '\n' || k == '\r') && e && !strcmp(e->name, ".."))) {
            char *sl, was[64];
            if (!strcmp(p->path, "/")) continue;
            if (is_root(p->path)) {                 /* D:/ -> / */
                snprintf(was, sizeof was, "%.2s", p->path);
                strcpy(p->path, "/");
                p->sel = 0;
                pane_load(p, was);
                continue;
            }
            sl = strrchr(p->path, '/');
            snprintf(was, sizeof was, "%s", sl + 1);
            if (sl == p->path || (sl == p->path + 2 && p->path[1] == ':')) sl[1] = 0; else *sl = 0;
            p->sel = 0;
            pane_load(p, was);
        } else if ((k == '\n' || k == '\r') && e) {
            if (e->isdir) { snprintf(p->path, VFS_PATH, "%s", path); p->sel = p->top = 0; pane_load(p, 0); }
            else run_cmd("more", path);
        } else if ((k == 'e' || k == 'E') && e && !e->isdir) { run_cmd("edit", path); pane_load(p, e->name); }
        else if ((k == 'x' || k == 'X') && e && !e->isdir) {
            size_t l = strlen(path);
            run_cmd(l > 3 && !strcasecmp(path + l - 3, ".sh") ? "sh" : "run", path);
            pane_load(&pane[0], 0); pane_load(&pane[1], 0);
        } else if (k == ' ' && e && strcmp(e->name, "..") && e->isdir != 2) {
            e->mark = !e->mark;
            if (p->sel + 1 < p->n) p->sel++;
        } else if (k == '*') {
            int i, any = marked(p, 0);
            for (i = 0; i < p->n; i++) p->e[i].mark = !any && strcmp(p->e[i].name, "..") && p->e[i].isdir != 2;
        } else if ((k == 'k' || k == 'K') && e && !e->isdir) {
            size_t l = strlen(path);
            int dec = l > 4 && !strcasecmp(path + l - 4, ".enc");
            run_cmd(dec ? "decrypt" : "encrypt", path);
            pane_load(p, e->name);
            if (!strcmp(o->path, p->path)) pane_load(o, 0);
        } else if ((k == 'c' || k == 'C' || k == KEY_F5 || k == 'm' || k == 'M' || k == KEY_F6) && e) {
            int mv = k == 'm' || k == 'M' || k == KEY_F6, i, n = 0, bad = 0, all = marked(p, 0);
            char last[64] = "";
            if (!strcmp(p->path, o->path)) { snprintf(msg, sizeof msg, "it is the same folder"); continue; }
            if (all > 1) {
                char q[64];
                snprintf(q, sizeof q, "%s %d marked items? (y/n)", mv ? "Move" : "Copy", all);
                if (!yes(q)) continue;
            }
            for (i = 0; i < p->n; i++) {
                Ent *x = &p->e[i];
                if (all ? !x->mark : i != p->sel) continue;
                if (!strcmp(x->name, "..") || x->isdir == 2) continue;
                join(path, p->path, x->name);
                join(to, o->path, x->name);
                bar(con_rows() - 3, mv ? " moving..." : " copying...", 11, 0);
                con_flush();
                if (vfs_stat(to, 0, 0)) {
                    char q[96];
                    snprintf(q, sizeof q, "%.40s is there already. Replace it? (y/n)", x->name);
                    if (!yes(q)) continue;
                    if (!delete_tree(to)) { bad++; continue; }
                }
                if (mv ? (vfs_rename(path, to) || (copy_tree(path, to) && delete_tree(path))) : copy_tree(path, to)) {
                    n++;
                    snprintf(last, sizeof last, "%s", x->name);
                } else bad++;
            }
            if (bad) snprintf(msg, sizeof msg, "%d %s, %d failed: %.40s", n, mv ? "moved" : "copied", bad, vfs_error());
            else snprintf(msg, sizeof msg, "%s %d to %.50s", mv ? "moved" : "copied", n, o->path);
            if (mv) pane_load(p, 0); else for (i = 0; i < p->n; i++) p->e[i].mark = 0;
            pane_load(o, last[0] ? last : 0);
        } else if (k == 'n' || k == 'N' || k == KEY_F7) {
            name[0] = 0;
            if (ask("New folder name:", name, sizeof name)) {
                join(to, p->path, name);
                snprintf(msg, sizeof msg, vfs_mkdir(to) ? "made %.60s" : "cannot make %.60s", name);
                pane_load(p, name);
            }
        } else if ((k == 'r' || k == 'R') && e && strcmp(e->name, "..")) {
            snprintf(name, sizeof name, "%s", e->name);
            if (ask("Rename to:", name, sizeof name) && strcmp(name, e->name)) {
                join(to, p->path, name);
                if (strchr(name, '/')) snprintf(msg, sizeof msg, "a name cannot have /");
                else if (vfs_rename(path, to)) { snprintf(msg, sizeof msg, "renamed"); pane_load(p, name); }
                else snprintf(msg, sizeof msg, "rename failed: %.60s", vfs_error());
            }
        } else if ((k == 'd' || k == 'D' || k == KEY_F8 || k == KEY_DEL) && e) {
            char q[96];
            int all = marked(p, 0), i, n = 0, bad = 0;
            if (!all && (!strcmp(e->name, "..") || e->isdir == 2)) continue;
            if (all) snprintf(q, sizeof q, "Delete %d marked items? (y/n)", all);
            else snprintf(q, sizeof q, "Delete %.40s%s? (y/n)", e->name, e->isdir ? " and all in it" : "");
            if (yes(q)) {
                for (i = 0; i < p->n; i++) {
                    if (all ? !p->e[i].mark : i != p->sel) continue;
                    join(path, p->path, p->e[i].name);
                    if (delete_tree(path)) n++; else bad++;
                }
                if (bad) snprintf(msg, sizeof msg, "%d deleted, %d failed: %.40s", n, bad, vfs_error());
                else snprintf(msg, sizeof msg, "deleted %d", n);
                pane_load(p, 0);
                if (!strcmp(o->path, p->path)) pane_load(o, 0);
            }
        }
        if (!strcmp(pane[0].path, pane[1].path) && (k == 'n' || k == 'N' || k == 'r' || k == 'R' || k == KEY_F7)) pane_load(o, 0);
    }
    snprintf(vfs_cwd, VFS_PATH, "%s", pane[act].path);
    pane_free(&pane[0]);
    pane_free(&pane[1]);
    con_cursor(cur);
    con_default_color();
    con_clear();
    return 0;
}

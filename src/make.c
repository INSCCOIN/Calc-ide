/* make.c - `make`: build a program from several .c files.
 *
 * A folder with a project.txt is a project:
 *
 *   name: game                # the program: game.cbc (default: the folder's name)
 *   files: main.c player.c map.c
 *
 * `make` builds it, `make run [ARGS]` builds and runs it, `make clean`
 * removes what make wrote, `make new NAME` starts a project. The files are
 * compiled together, as one program: every function and global can be used
 * from every file (declare it first, or put the declarations in a .h).
 * In the editor, F5 and F9 build the whole project when the file is in one. */
#include "make.h"
#include "shell.h"
#include "console.h"
#include "vfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MAX_FILES 32

typedef struct {
    char name[40];
    char files[MAX_FILES][48];
    int nfiles;
} Project;

static int load(const char *dir, Project *p)
{
    char path[VFS_PATH], *t, *line, *next;
    memset(p, 0, sizeof *p);
    snprintf(path, sizeof path, "%.120s/" PROJECT_FILE, dir);
    if (!(t = vfs_load(path, 0, 0))) return 0;
    snprintf(p->name, sizeof p->name, "%.39s", vfs_basename(dir)[0] ? vfs_basename(dir) : "main");
    for (line = t; line && *line; line = next) {
        char *c, *v, *w;
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        if ((c = strchr(line, '#'))) *c = 0;
        if (!(c = strchr(line, ':'))) continue;
        *c = 0;
        v = c + 1;
        while (*v == ' ' || *v == '\t') v++;
        for (w = v + strlen(v); w > v && (w[-1] == ' ' || w[-1] == '\r' || w[-1] == '\t'); ) *--w = 0;
        while (*line == ' ') line++;
        if (!strcasecmp(line, "name") && *v && !strchr(v, '/')) snprintf(p->name, sizeof p->name, "%.39s", v);
        else if (!strcasecmp(line, "files"))
            for (w = strtok(v, " ,\t"); w && p->nfiles < MAX_FILES; w = strtok(0, " ,\t"))
                if (!strstr(w, "..") && w[0] != '/') snprintf(p->files[p->nfiles++], 48, "%.47s", w);
    }
    free(t);
    return 1;
}

int make_find(const char *file, char *dir)
{
    char path[VFS_PATH], *slash;
    Project p;
    int isdir = 0, i;
    if (!vfs_resolve(file, path)) return 0;
    if (vfs_stat(path, &isdir, 0) && isdir) {
        snprintf(dir, VFS_PATH, "%s", path);
        return load(dir, &p);
    }
    slash = strrchr(path, '/');
    if (!slash) return 0;
    if (slash == path) snprintf(dir, VFS_PATH, "/");
    else snprintf(dir, VFS_PATH, "%.*s", (int)(slash - path), path);
    if (!load(dir, &p)) return 0;
    for (i = 0; i < p.nfiles; i++) if (!strcmp(p.files[i], slash + 1)) return 1;
    /* a header of the project counts too */
    i = (int)strlen(slash + 1);
    return i > 2 && !strcasecmp(slash + 1 + i - 2, ".h");
}

int make_build(const char *dir, char *out, int *errline)
{
    Project p;
    char unity[VFS_PATH], obj[VFS_PATH], *buf;
    int i, n = 0, rc, cap = 64 + MAX_FILES * (VFS_PATH + 16);
    const char *sep = strcmp(dir, "/") ? "/" : "";
    if (errline) *errline = 0;
    if (!load(dir, &p)) { con_printf("make: no %s in %s\n", PROJECT_FILE, dir); return 1; }
    if (!p.nfiles) { con_printf("make: %s/%s lists no files (files: main.c ...)\n", dir, PROJECT_FILE); return 1; }
    for (i = 0; i < p.nfiles; i++) {
        char f[VFS_PATH];
        snprintf(f, sizeof f, "%.150s%s%s", dir, sep, p.files[i]);
        if (!vfs_stat(f, 0, 0)) { con_printf("make: %s is missing\n", f); return 1; }
    }
    if (!(buf = (char *)malloc((size_t)cap))) return 1;
    n += snprintf(buf + n, (size_t)(cap - n), "// written by make from %s - do not edit\n", PROJECT_FILE);
    for (i = 0; i < p.nfiles; i++)
        n += snprintf(buf + n, (size_t)(cap - n), "#include \"%.150s%s%s\"\n", dir, sep, p.files[i]);
    snprintf(unity, sizeof unity, "%.150s%s.make.c", dir, sep);
    if (!vfs_save(unity, buf, n)) { free(buf); con_printf("make: cannot write %s\n", unity); return 1; }
    free(buf);
    con_printf("make %s: %d file%s\n", p.name, p.nfiles, p.nfiles == 1 ? "" : "s");
    rc = shell_compile(unity, obj, errline);
    vfs_remove(unity);
    snprintf(out, VFS_PATH, "%.100s%s%.40s.cbc", dir, sep, p.name);
    if (rc == 0) {
        vfs_remove(out);
        if (!vfs_rename(obj, out)) { con_printf("make: cannot write %s\n", out); return 1; }
        con_printf("built %s\n", out);
    }
    return rc;
}

int c_make(int argc, char **argv)
{
    char dir[VFS_PATH], out[VFS_PATH];
    int line, rc;
    const char *what = argc > 1 ? argv[1] : "";
    if (!strcmp(what, "new") && argc == 3) {
        char path[VFS_PATH], txt[300];
        int n;
        if (!vfs_resolve(argv[2], dir) || vfs_stat(dir, 0, 0)) { con_printf("make: %s exists already\n", argv[2]); return 1; }
        if (!vfs_mkdirs(dir)) { con_printf("make: cannot make %s\n", dir); return 1; }
        n = snprintf(txt, sizeof txt, "# a CalcIDE project: make builds it, make run runs it\nname: %.39s\nfiles: main.c util.c\n",
                     vfs_basename(dir));
        snprintf(path, sizeof path, "%.120s/" PROJECT_FILE, dir);
        vfs_save(path, txt, n);
        n = snprintf(txt, sizeof txt, "// util.h - shared by the project's files\nint twice(int x);\n");
        snprintf(path, sizeof path, "%.120s/util.h", dir);
        vfs_save(path, txt, n);
        n = snprintf(txt, sizeof txt, "#include \"util.h\"\n\nint twice(int x)\n{\n    return x * 2;\n}\n");
        snprintf(path, sizeof path, "%.120s/util.c", dir);
        vfs_save(path, txt, n);
        n = snprintf(txt, sizeof txt, "#include <stdio.h>\n#include \"util.h\"\n\nint main(void)\n{\n"
                     "    printf(\"twice 21 is %%d\\n\", twice(21));\n    return 0;\n}\n");
        snprintf(path, sizeof path, "%.120s/main.c", dir);
        vfs_save(path, txt, n);
        con_printf("made %s: project.txt, main.c, util.c, util.h\n  cd %s, then make run\n", dir, argv[2]);
        return 0;
    }
    if (!strcmp(what, "clean")) {
        Project p;
        if (!make_find(".", dir) || !load(dir, &p)) { con_printf("make: no %s here\n", PROJECT_FILE); return 1; }
        snprintf(out, sizeof out, "%.100s%s%.40s.cbc", dir, strcmp(dir, "/") ? "/" : "", p.name);
        con_printf(vfs_remove(out) ? "removed %s\n" : "nothing to clean (%s)\n", out);
        return 0;
    }
    if (*what && strcmp(what, "run")) {
        con_puts("usage: make | make run [ARGS] | make clean | make new FOLDER\n"
                 "  builds the program listed in project.txt in this folder\n");
        return 1;
    }
    if (!make_find(".", dir)) {
        con_printf("make: no %s here. Start one with: make new FOLDER\n", PROJECT_FILE);
        return 1;
    }
    rc = make_build(dir, out, &line);
    if (rc || strcmp(what, "run")) return rc;
    {
        char cmd[300];
        int i, n = snprintf(cmd, sizeof cmd, "run %s", out);
        for (i = 2; i < argc && n < (int)sizeof cmd - 2; i++) n += snprintf(cmd + n, sizeof cmd - (size_t)n, " %s", argv[i]);
        return shell_exec(cmd);
    }
}

// db.c - a tiny database: key/value stores and CSV tables in /files/db.
//   db set STORE KEY VALUE...     db get STORE KEY     db del STORE KEY
//   db keys STORE
//   db new TABLE COL,COL,...      db add TABLE VAL,VAL,...
//   db query TABLE [COLS] [where COL OP VALUE] [sort COL [desc]] [limit N]
//        OP: = != lt gt le ge ~ (contains); < > <= >= work in quotes;
//        numbers compare as numbers
//   db delete TABLE where COL OP VALUE
//   db list                       the stores and tables
// Programs: #include <db.h> (db_get, db_set, db_add, db_find, db_field...).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <db.h>

#define MAXR 300
#define POOL 24000

char pool[POOL];
int rows[MAXR], nrows, used;
char head[300];
int wcol = -1, scol = -1, desc, limit = -1;
char wop[4], wval[80];
int show[16], nshow;

int isnum(char *s)
{
    char *e;
    if (!*s) return 0;
    strtod(s, &e);
    return *e == 0;
}

// -1, 0 or 1 comparing two field values
int cmpv(char *a, char *b)
{
    if (isnum(a) && isnum(b)) {
        double x = atof(a), y = atof(b);
        return x < y ? -1 : x > y;
    }
    return strcmp(a, b);
}

int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

int contains(char *s, char *w)
{
    int i, n = strlen(w);
    for (; *s; s++) {
        for (i = 0; i < n && lower(s[i]) == lower(w[i]); i++) ;
        if (i == n) return 1;
    }
    return 0;
}

int matches(char *row)
{
    char v[100];
    int c;
    if (wcol < 0) return 1;
    if (!db_field(row, wcol, v, sizeof v)) v[0] = 0;
    if (!strcmp(wop, "~")) return contains(v, wval);
    c = cmpv(v, wval);
    if (!strcmp(wop, "=")) return c == 0;
    if (!strcmp(wop, "!=")) return c != 0;
    if (!strcmp(wop, "<")) return c < 0;
    if (!strcmp(wop, ">")) return c > 0;
    if (!strcmp(wop, "<=")) return c <= 0;
    if (!strcmp(wop, ">=")) return c >= 0;
    return 0;
}

int load(char *table)
{
    char p[80], line[300];
    FILE *f;
    int n;
    db_path(p, table, "csv");
    f = fopen(p, "r");
    if (!f) { printf("db: no table %s (db new %s COL,COL...)\n", table, table); return 0; }
    head[0] = 0;
    fgets(head, sizeof head, f);
    db_chomp(head);
    nrows = used = 0;
    while (fgets(line, sizeof line, f)) {
        db_chomp(line);
        n = strlen(line) + 1;
        if (n == 1) continue;
        if (nrows >= MAXR || used + n > POOL) { printf("(only the first %d rows)\n", nrows); break; }
        strcpy(pool + used, line);
        rows[nrows++] = used;
        used += n;
    }
    fclose(f);
    return 1;
}

int colnum(char *name)
{
    char v[64];
    int i;
    for (i = 0; db_field(head, i, v, sizeof v); i++)
        if (!strcmp(v, name)) return i;
    printf("db: no column %s (columns: %s)\n", name, head);
    return -1;
}

// parses where/sort/limit and a column list from argv[i..]; 0 on an error
int options(int argc, char **argv, int i)
{
    for (; i < argc; i++) {
        if (!strcmp(argv[i], "where") && i + 3 < argc) {
            if ((wcol = colnum(argv[i + 1])) < 0) return 0;
            strncpy(wop, argv[i + 2], 3);
            if (!strcmp(wop, "lt")) strcpy(wop, "<");
            else if (!strcmp(wop, "gt")) strcpy(wop, ">");
            else if (!strcmp(wop, "le")) strcpy(wop, "<=");
            else if (!strcmp(wop, "ge")) strcpy(wop, ">=");
            else if (!strcmp(wop, "eq")) strcpy(wop, "=");
            else if (!strcmp(wop, "ne")) strcpy(wop, "!=");
            strncpy(wval, argv[i + 3], 79);
            if (!strchr("=!<>~", wop[0])) { printf("db: OP is one of = != lt gt le ge ~\n"); return 0; }
            i += 3;
        } else if (!strcmp(argv[i], "where")) { printf("db: where COL OP VALUE\n"); return 0; }
        else if (!strcmp(argv[i], "sort") && i + 1 < argc) {
            if ((scol = colnum(argv[++i])) < 0) return 0;
            if (i + 1 < argc && !strcmp(argv[i + 1], "desc")) { desc = 1; i++; }
        } else if (!strcmp(argv[i], "limit") && i + 1 < argc) limit = atoi(argv[++i]);
        else {      // a column list: a,b,c
            char *p = argv[i], name[64];
            int n;
            while (*p && nshow < 16) {
                n = 0;
                while (*p && *p != ',') { if (n < 63) name[n++] = *p; p++; }
                name[n] = 0;
                if (*p) p++;
                if ((show[nshow++] = colnum(name)) < 0) return 0;
            }
        }
    }
    return 1;
}

int before(int a, int b)
{
    char x[100], y[100];
    int c;
    db_field(pool + a, scol, x, sizeof x);
    db_field(pool + b, scol, y, sizeof y);
    c = cmpv(x, y);
    return desc ? c > 0 : c < 0;
}

void query(char *table)
{
    int i, j, k, t, w[16], ncol = 0, out = 0, sel[MAXR], ns = 0;
    char v[100];
    // the columns shown and their widths
    if (!nshow) { for (i = 0; db_field(head, i, v, sizeof v) && i < 16; i++) show[i] = i; nshow = i; }
    for (k = 0; k < nshow; k++) { db_field(head, show[k], v, sizeof v); w[k] = strlen(v); }
    for (i = 0; i < nrows; i++) if (matches(pool + rows[i])) sel[ns++] = rows[i];
    if (scol >= 0)          // insertion sort, stable
        for (i = 1; i < ns; i++) {
            t = sel[i];
            for (j = i; j > 0 && before(t, sel[j - 1]); j--) sel[j] = sel[j - 1];
            sel[j] = t;
        }
    if (limit >= 0 && ns > limit) ns = limit;
    for (i = 0; i < ns; i++)
        for (k = 0; k < nshow; k++) {
            if (!db_field(pool + sel[i], show[k], v, sizeof v)) v[0] = 0;
            if ((int)strlen(v) > w[k]) w[k] = strlen(v);
        }
    for (k = 0; k < nshow; k++) if (w[k] > 20) w[k] = 20;
    for (k = 0; k < nshow; k++) { db_field(head, show[k], v, sizeof v); printf("%-*.*s ", w[k], w[k], v); }
    printf("\n");
    for (k = 0; k < nshow; k++) { for (j = 0; j < w[k]; j++) putchar('-'); putchar(' '); }
    printf("\n");
    for (i = 0; i < ns; i++) {
        for (k = 0; k < nshow; k++) {
            if (!db_field(pool + sel[i], show[k], v, sizeof v)) v[0] = 0;
            if (isnum(v)) printf("%*.*s ", w[k], w[k], v); else printf("%-*.*s ", w[k], w[k], v);
        }
        printf("\n");
        out++;
    }
    printf("(%d row%s)\n", out, out == 1 ? "" : "s");
}

int save(char *table, int drop_matches)
{
    char p[80], t[84];
    int i, gone = 0;
    FILE *f;
    db_path(p, table, "csv");
    sprintf(t, "%s.new", p);
    f = fopen(t, "w");
    if (!f) return -1;
    fprintf(f, "%s\n", head);
    for (i = 0; i < nrows; i++) {
        if (drop_matches && matches(pool + rows[i])) { gone++; continue; }
        fprintf(f, "%s\n", pool + rows[i]);
    }
    fclose(f);
    remove(p);
    rename(t, p);
    return gone;
}

// joins argv[i..] with spaces
void join(char *out, int max, int argc, char **argv, int i)
{
    out[0] = 0;
    for (; i < argc; i++) {
        if (strlen(out) + strlen(argv[i]) + 2 >= max) break;
        if (out[0]) strcat(out, " ");
        strcat(out, argv[i]);
    }
}

void list(void)
{
    printf("stores (.kv) and tables (.csv) are files in %s:  ls %s\n", DB_DIR, DB_DIR);
}

int usage(void)
{
    printf("db set|get|del STORE KEY [VALUE]   db keys STORE\n"
           "db new TABLE COL,COL...   db add TABLE VAL,VAL...\n"
           "  OP: = != lt gt le ge ~\n"
           "db query TABLE [COLS] [where COL OP VAL] [sort COL [desc]] [limit N]\n"
           "db delete TABLE where COL OP VAL   db list\n");
    return 1;
}

int main(int argc, char **argv)
{
    char v[300], p[80], line[300];
    FILE *f;
    char *c = argc > 1 ? argv[1] : "";
    if (!strcmp(c, "list") || argc == 1) { if (argc == 1) usage(); list(); return 0; }
    if (argc < 3) return usage();
    if (!strcmp(c, "get")) {
        if (argc < 4) return usage();
        if (!db_get(argv[2], argv[3], v, sizeof v)) return 1;     // nothing: a script can test for it
        printf("%s\n", v);
        return 0;
    }
    if (!strcmp(c, "set")) {
        if (argc < 5) return usage();
        join(v, sizeof v, argc, argv, 4);
        return !db_set(argv[2], argv[3], v);
    }
    if (!strcmp(c, "del")) {
        if (argc < 4) return usage();
        if (!db_del(argv[2], argv[3])) { printf("db: no key %s\n", argv[3]); return 1; }
        return 0;
    }
    if (!strcmp(c, "keys")) {
        db_path(p, argv[2], "kv");
        if (!(f = fopen(p, "r"))) { printf("db: no store %s\n", argv[2]); return 1; }
        while (fgets(line, sizeof line, f)) {
            char *t = strchr(line, '\t');
            if (t) { *t = 0; printf("%s\n", line); }
        }
        fclose(f);
        return 0;
    }
    if (!strcmp(c, "new")) {
        if (argc < 4) return usage();
        db_path(p, argv[2], "csv");
        if ((f = fopen(p, "r"))) { fclose(f); printf("db: %s already exists\n", argv[2]); return 1; }
        join(v, sizeof v, argc, argv, 3);
        if (!(f = fopen(p, "w"))) return 1;
        fprintf(f, "%s\n", v);
        fclose(f);
        printf("made table %s: %s\n", argv[2], v);
        return 0;
    }
    if (!strcmp(c, "add")) {
        if (argc < 4) return usage();
        db_path(p, argv[2], "csv");
        if (!(f = fopen(p, "r"))) { printf("db: no table %s (db new %s COL,COL...)\n", argv[2], argv[2]); return 1; }
        fclose(f);
        join(v, sizeof v, argc, argv, 3);
        return !db_add(argv[2], v);
    }
    if (!strcmp(c, "query") || !strcmp(c, "q")) {
        if (!load(argv[2]) || !options(argc, argv, 3)) return 1;
        query(argv[2]);
        return 0;
    }
    if (!strcmp(c, "delete")) {
        int n;
        if (!load(argv[2]) || !options(argc, argv, 3)) return 1;
        if (wcol < 0) { printf("db: delete needs where COL OP VALUE\n"); return 1; }
        n = save(argv[2], 1);
        printf("deleted %d row%s\n", n, n == 1 ? "" : "s");
        return 0;
    }
    return usage();
}

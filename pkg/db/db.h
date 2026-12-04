// db.h - a tiny database for programs and scripts. Installed to /include
// by the db package. Data lives in /files/db as plain text you can edit:
//   NAME.kv    one "key<TAB>value" per line
//   NAME.csv   a table: a header line of column names, then rows
//
//   #include <db.h>
//   db_set("prefs", "level", "3");
//   if (db_get("prefs", "level", buf, sizeof buf)) ...
//   db_add("scores", "ann,120");                    // a row of a table
//   if (db_find("scores", "name", "ann", row, sizeof row))
//       db_field(row, db_col("scores", "score"), buf, sizeof buf);
#ifndef DB_H
#define DB_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DB_DIR "/files/db"

void db_path(char *out, char *name, char *ext)
{
    mkdir("/files");
    mkdir(DB_DIR);
    sprintf(out, "%s/%s.%s", DB_DIR, name, ext);
}

void db_chomp(char *s)
{
    int n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r')) s[--n] = 0;
}

// the value of key in store; 1 if found
int db_get(char *store, char *key, char *out, int max)
{
    char p[80], line[300];
    int kl = strlen(key);
    FILE *f;
    db_path(p, store, "kv");
    f = fopen(p, "r");
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        db_chomp(line);
        if (!strncmp(line, key, kl) && line[kl] == '\t') {
            strncpy(out, line + kl + 1, max - 1);
            out[max - 1] = 0;
            fclose(f);
            return 1;
        }
    }
    fclose(f);
    return 0;
}

// rewrites the store with key set to value (value 0: removed); 1 if it worked
int db_put(char *store, char *key, char *value)
{
    char p[80], t[84], line[300];
    int kl = strlen(key), done = 0, found = 0;
    FILE *f, *o;
    db_path(p, store, "kv");
    sprintf(t, "%s.new", p);
    o = fopen(t, "w");
    if (!o) return 0;
    f = fopen(p, "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            db_chomp(line);
            if (!strncmp(line, key, kl) && line[kl] == '\t') {
                found = 1;
                if (value && !done) fprintf(o, "%s\t%s\n", key, value);
                done = 1;
            } else if (line[0]) fprintf(o, "%s\n", line);
        }
        fclose(f);
    }
    if (value && !done) fprintf(o, "%s\t%s\n", key, value);
    fclose(o);
    remove(p);
    rename(t, p);
    return value ? 1 : found;
}

int db_set(char *store, char *key, char *value) { return db_put(store, key, value); }
int db_del(char *store, char *key) { return db_put(store, key, 0); }

// field i (from 0) of a CSV row into out ("quoted, fields" work); 1 if there is one
int db_field(char *row, int i, char *out, int max)
{
    int n = 0, q;
    char *p = row;
    if (i < 0) return 0;
    while (i > 0) {             // skip i fields
        q = 0;
        while (*p && (q || *p != ',')) { if (*p == '"') q = !q; p++; }
        if (!*p) return 0;
        p++;
        i--;
    }
    q = 0;
    while (*p == ' ') p++;
    while (*p && (q || *p != ',')) {
        if (*p == '"') { if (q && p[1] == '"') { if (n < max - 1) out[n++] = '"'; p += 2; continue; } q = !q; p++; continue; }
        if (n < max - 1) out[n++] = *p;
        p++;
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
    return 1;
}

// the column number of name in table, -1 if there is none
int db_col(char *table, char *name)
{
    char p[80], line[300], v[64];
    int i;
    FILE *f;
    db_path(p, table, "csv");
    f = fopen(p, "r");
    if (!f) return -1;
    line[0] = 0;
    fgets(line, sizeof line, f);
    fclose(f);
    db_chomp(line);
    for (i = 0; db_field(line, i, v, sizeof v); i++)
        if (!strcmp(v, name)) return i;
    return -1;
}

// adds a row ("a,b,c") to a table made with db new (or by hand)
int db_add(char *table, char *row)
{
    char p[80];
    FILE *f;
    db_path(p, table, "csv");
    f = fopen(p, "a");
    if (!f) return 0;
    fprintf(f, "%s\n", row);
    fclose(f);
    return 1;
}

// the first row whose column col equals value; 1 if found
int db_find(char *table, char *col, char *value, char *row, int max)
{
    char p[80], line[300], v[100];
    int c = db_col(table, col), first = 1;
    FILE *f;
    if (c < 0) return 0;
    db_path(p, table, "csv");
    f = fopen(p, "r");
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        db_chomp(line);
        if (first) { first = 0; continue; }
        if (db_field(line, c, v, sizeof v) && !strcmp(v, value)) {
            strncpy(row, line, max - 1);
            row[max - 1] = 0;
            fclose(f);
            return 1;
        }
    }
    fclose(f);
    return 0;
}
#endif

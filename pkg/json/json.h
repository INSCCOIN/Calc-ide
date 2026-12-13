// json.h - read and write JSON without building a tree.     #include <json.h>
// Installed to /include by the json package (pkg install json).
//
// Reading: give the text and a path. Paths use dots and [n]:
//   "name"   "main.temp"   "list[0].weather[0].description"   "[2]"
//   json_type(js, path)           J_NONE (not there), J_OBJ, J_ARR, J_STR, J_NUM,
//                                 J_TRUE, J_FALSE or J_NULL
//   json_str(js, path, buf, max)  a string (unescaped), or the raw text of a
//                                 number or true/false/null; 1 if found
//   json_num(js, path, def)       a number (def if missing)    json_int(...)
//   json_bool(js, path, def)      1 for true, 0 for false
//   json_len(js, path)            members of an object or array (-1 if neither)
//   json_key(js, path, i, buf, max)   the name of an object's i-th member
//   json_find(js, path, &len)     where the value starts, and its length
//
// Writing into a buffer (commas and quotes are done for you):
//   JsonOut o;  json_begin(&o, buf, sizeof buf);
//   json_obj(&o, 0);                     {            (a key inside objects)
//   json_put_str(&o, "name", "Pico");    json_put_num(&o, "temp", 21.5)
//   json_put_int(&o, "n", 3)  json_put_bool(&o, "on", 1)  json_put_null(&o, "x")
//   json_arr(&o, "list");  ... json_end(&o);    [ ... ]
//   json_end(&o);                        }
//   json_done(&o)                        1 if it all fitted in the buffer
//   json_pretty(js, out, max)            indented, for people to read
#ifndef JSON_H
#define JSON_H
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

#define J_NONE 0
#define J_OBJ 1
#define J_ARR 2
#define J_STR 3
#define J_NUM 4
#define J_TRUE 5
#define J_FALSE 6
#define J_NULL 7

static char *j__ws(char *p) { while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++; return p; }

// the end of the value starting at p (0 if it is broken)
static char *j__skip(char *p)
{
    int depth = 0;
    p = j__ws(p);
    if (*p == '"') {
        for (p++; *p && *p != '"'; p++) if (*p == '\\' && p[1]) p++;
        return *p ? p + 1 : 0;
    }
    if (*p == '{' || *p == '[') {
        for (; *p; p++) {
            if (*p == '"') {
                for (p++; *p && *p != '"'; p++) if (*p == '\\' && p[1]) p++;
                if (!*p) return 0;
            } else if (*p == '{' || *p == '[') depth++;
            else if (*p == '}' || *p == ']') { if (--depth == 0) return p + 1; }
        }
        return 0;
    }
    if (!*p) return 0;
    while (*p && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\n' && *p != '\r' && *p != '\t') p++;
    return p;
}

// does the string at p (a quoted key) equal the n characters at k?
static int j__keyis(char *p, char *k, int n)
{
    int i = 0;
    p++;
    while (*p && *p != '"' && i < n) { if (*p == '\\') return 0; if (*p != k[i]) return 0; p++; i++; }
    return i == n && *p == '"';
}

// the value at path, inside the value at p
static char *j__walk(char *p, char *path)
{
    p = j__ws(p);
    while (*path) {
        if (*path == '.') { path++; continue; }
        if (*path == '[') {
            int want = atoi(path + 1), i = 0;
            while (*path && *path != ']') path++;
            if (*path) path++;
            if (*p != '[') return 0;
            p = j__ws(p + 1);
            if (*p == ']') return 0;
            for (;;) {
                if (i == want) break;
                p = j__skip(p);
                if (!p) return 0;
                p = j__ws(p);
                if (*p != ',') return 0;
                p = j__ws(p + 1);
                i++;
            }
        } else {
            char *k = path;
            int n = 0;
            while (k[n] && k[n] != '.' && k[n] != '[') n++;
            path += n;
            if (*p != '{') return 0;
            p = j__ws(p + 1);
            for (;;) {
                int hit;
                if (*p != '"') return 0;
                hit = j__keyis(p, k, n);
                p = j__skip(p);
                if (!p) return 0;
                p = j__ws(p);
                if (*p != ':') return 0;
                p = j__ws(p + 1);
                if (hit) break;
                p = j__skip(p);
                if (!p) return 0;
                p = j__ws(p);
                if (*p != ',') return 0;
                p = j__ws(p + 1);
            }
        }
    }
    return p;
}

char *json_find(char *js, char *path, int *len)
{
    char *p = j__walk(js, path ? path : ""), *e;
    if (!p) return 0;
    e = j__skip(p);
    if (!e) return 0;
    if (len) *len = (int)(e - p);
    return p;
}

int json_type(char *js, char *path)
{
    char *p = json_find(js, path, 0);
    if (!p) return J_NONE;
    if (*p == '{') return J_OBJ;
    if (*p == '[') return J_ARR;
    if (*p == '"') return J_STR;
    if (!strncmp(p, "true", 4)) return J_TRUE;
    if (!strncmp(p, "false", 5)) return J_FALSE;
    if (!strncmp(p, "null", 4)) return J_NULL;
    return J_NUM;
}

// a JSON string's text, unescaped (\uXXXX above 127 becomes '?')
static int j__unquote(char *p, char *buf, int max)
{
    int n = 0;
    for (p++; *p && *p != '"' && n < max - 1; p++) {
        int c = *p;
        if (c == '\\') {
            p++;
            c = *p == 'n' ? '\n' : *p == 't' ? '\t' : *p == 'r' ? '\r' : *p == 'b' ? 8 : *p == 'f' ? 12 : *p;
            if (*p == 'u') {
                int v = 0, i;
                for (i = 1; i <= 4 && p[i]; i++) v = v * 16 + (isdigit(p[i]) ? p[i] - '0' : (tolower(p[i]) - 'a' + 10));
                p += 4;
                c = v < 128 ? v : '?';
            }
        }
        buf[n++] = (char)c;
    }
    buf[n] = 0;
    return n;
}

int json_str(char *js, char *path, char *buf, int max)
{
    int n;
    char *p = json_find(js, path, &n);
    if (max > 0) buf[0] = 0;
    if (!p || max <= 0) return 0;
    if (*p == '"') { j__unquote(p, buf, max); return 1; }
    if (n > max - 1) n = max - 1;
    memcpy(buf, p, n);
    buf[n] = 0;
    return 1;
}

double json_num(char *js, char *path, double def)
{
    char *p = json_find(js, path, 0);
    if (!p) return def;
    if (*p == '"') p++;                 // "21.5" counts too
    if (!isdigit(*p) && *p != '-' && *p != '.') return def;
    return atof(p);
}

int json_int(char *js, char *path, int def) { return (int)json_num(js, path, def); }

int json_bool(char *js, char *path, int def)
{
    int t = json_type(js, path);
    return t == J_TRUE ? 1 : t == J_FALSE ? 0 : def;
}

int json_len(char *js, char *path)
{
    char *p = json_find(js, path, 0);
    int n = 0;
    if (!p || (*p != '{' && *p != '[')) return -1;
    p = j__ws(p + 1);
    if (*p == '}' || *p == ']') return 0;
    for (;;) {
        p = j__skip(p);
        if (!p) return n;
        p = j__ws(p);
        if (*p == ':') { p = j__skip(j__ws(p + 1)); if (!p) return n; p = j__ws(p); }
        n++;
        if (*p != ',') return n;
        p = j__ws(p + 1);
    }
}

int json_key(char *js, char *path, int i, char *buf, int max)
{
    char *p = json_find(js, path, 0);
    int k = 0;
    if (max > 0) buf[0] = 0;
    if (!p || *p != '{') return 0;
    p = j__ws(p + 1);
    while (*p == '"') {
        if (k == i) { j__unquote(p, buf, max); return 1; }
        p = j__skip(p);
        if (!p) return 0;
        p = j__ws(p);
        if (*p != ':') return 0;
        p = j__skip(j__ws(p + 1));
        if (!p) return 0;
        p = j__ws(p);
        if (*p != ',') return 0;
        p = j__ws(p + 1);
        k++;
    }
    return 0;
}

// ---- writing ----
typedef struct { char *buf; int max, n, first, over, depth; char open[16]; } JsonOut;

void json_begin(JsonOut *o, char *buf, int max) { o->buf = buf; o->max = max; o->n = 0; o->first = 1; o->over = 0; o->depth = 0; if (max) buf[0] = 0; }

static void j__put(JsonOut *o, char *s)
{
    int l = strlen(s);
    if (o->n + l >= o->max) { o->over = 1; return; }
    memcpy(o->buf + o->n, s, l + 1);
    o->n += l;
}

static void j__putq(JsonOut *o, char *s)
{
    char t[8];
    j__put(o, "\"");
    for (; *s; s++) {
        int c = (unsigned char)*s;
        if (c == '"' || c == '\\') { t[0] = '\\'; t[1] = (char)c; t[2] = 0; }
        else if (c == '\n') strcpy(t, "\\n");
        else if (c == '\t') strcpy(t, "\\t");
        else if (c == '\r') strcpy(t, "\\r");
        else if (c < 32) snprintf(t, sizeof t, "\\u%04x", c);
        else { t[0] = (char)c; t[1] = 0; }
        j__put(o, t);
    }
    j__put(o, "\"");
}

static void j__key(JsonOut *o, char *key)
{
    if (!o->first) j__put(o, ",");
    o->first = 0;
    if (key) { j__putq(o, key); j__put(o, ":"); }
}

void json_obj(JsonOut *o, char *key)
{
    j__key(o, key);
    j__put(o, "{");
    if (o->depth < 16) o->open[o->depth] = '}';
    o->depth++;
    o->first = 1;
}

void json_arr(JsonOut *o, char *key)
{
    j__key(o, key);
    j__put(o, "[");
    if (o->depth < 16) o->open[o->depth] = ']';
    o->depth++;
    o->first = 1;
}

void json_end(JsonOut *o)
{
    if (o->depth <= 0) return;
    o->depth--;
    j__put(o, o->depth < 16 && o->open[o->depth] == ']' ? "]" : "}");
    o->first = 0;
}

void json_put_str(JsonOut *o, char *key, char *v) { j__key(o, key); j__putq(o, v); }
void json_put_int(JsonOut *o, char *key, int v) { char t[16]; j__key(o, key); snprintf(t, sizeof t, "%d", v); j__put(o, t); }
void json_put_num(JsonOut *o, char *key, double v) { char t[32]; j__key(o, key); snprintf(t, sizeof t, "%.10g", v); j__put(o, t); }
void json_put_bool(JsonOut *o, char *key, int v) { j__key(o, key); j__put(o, v ? "true" : "false"); }
void json_put_null(JsonOut *o, char *key) { j__key(o, key); j__put(o, "null"); }
int json_done(JsonOut *o) { return !o->over && !o->depth; }

// indented, two spaces a level
int json_pretty(char *js, char *out, int max)
{
    int n = 0, d = 0, i, inq = 0;
    char *p;
    for (p = js; *p && n < max - 1; p++) {
        char c = *p;
        if (inq) {
            out[n++] = c;
            if (c == '\\' && p[1] && n < max - 1) out[n++] = *++p;
            else if (c == '"') inq = 0;
            continue;
        }
        if (c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
        if (c == '"') { inq = 1; out[n++] = c; continue; }
        if (c == '{' || c == '[') {
            char *q = j__ws(p + 1);
            if (*q == '}' || *q == ']') { out[n++] = c; if (n < max - 1) out[n++] = *q; p = q; continue; }
            out[n++] = c;
            d++;
            if (n < max - 1) out[n++] = '\n';
            for (i = 0; i < d * 2 && n < max - 1; i++) out[n++] = ' ';
        } else if (c == '}' || c == ']') {
            d--;
            if (n < max - 1) out[n++] = '\n';
            for (i = 0; i < d * 2 && n < max - 1; i++) out[n++] = ' ';
            if (n < max - 1) out[n++] = c;
        } else if (c == ',') {
            out[n++] = c;
            if (n < max - 1) out[n++] = '\n';
            for (i = 0; i < d * 2 && n < max - 1; i++) out[n++] = ' ';
        } else if (c == ':') { out[n++] = c; if (n < max - 1) out[n++] = ' '; }
        else out[n++] = c;
    }
    out[n] = 0;
    return n;
}
#endif

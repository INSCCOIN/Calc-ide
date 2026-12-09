/* c - a C prompt. Type a line of C and it runs at once.
 *
 *   c> int x = 6 * 7;                    a variable, kept for later lines
 *   c> x / 2                             an expression: its value is shown
 *   c> for (int i = 0; i < 3; i++) printf("%d ", i);
 *   c> int sq(int n) { return n * n; }   a function, kept
 *   c> #include <ui.h>                   kept for every line after it
 *
 * Each line becomes a small program with everything kept so far, compiled
 * and run; then the prompt comes back. Kept variables are set again by their
 * own line each time. Expressions show as integers. Lines with an open {
 * continue on the next line. Commands: .list .clear .help .quit
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DIR "/home/.c"
#define DEFS DIR "/defs.c"      /* includes and functions */
#define DECLS DIR "/decls.c"    /* variables: start of main */
#define PROG DIR "/line.c"
#define SCRIPT DIR "/go.sh"

char line[1200];

int starts(char *s, char *w)
{
    int n = strlen(w);
    return !strncmp(s, w, n) && (s[n] == ' ' || s[n] == '*' || s[n] == '\t');
}

int is_type(char *s)
{
    char *t[] = {"int", "char", "long", "short", "unsigned", "signed", "float", "double", "void",
                 "struct", "const", "static", "uint8_t", "uint16_t", "uint32_t", "int32_t", "FILE", 0};
    int i;
    for (i = 0; t[i]; i++) if (starts(s, t[i])) return 1;
    return 0;
}

void append(char *path, char *s)
{
    FILE *f = fopen(path, "a");
    if (!f) { printf("c: cannot write %s\n", path); return; }
    fputs(s, f);
    fputs("\n", f);
    fclose(f);
}

void copy(FILE *out, char *path)
{
    char b[256];
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(b, sizeof b, f)) fputs(b, out);
    fclose(f);
}

int depth(char *s)
{
    int d = 0, q = 0;
    for (; *s; s++) {
        if (q) { if (*s == '\\' && s[1]) s++; else if (*s == q) q = 0; continue; }
        if (*s == '"' || *s == 39) q = *s;
        else if (*s == '{') d++;
        else if (*s == '}') d--;
    }
    return d;
}

int main(int argc, char **argv)
{
    FILE *f;
    char *s, *e, *eq, *par;
    int n;
    mkdir("/home");
    mkdir(DIR);
    if (argc < 2 || strcmp(argv[1], "-r")) {
        printf("C prompt. A line of C runs at once; .help for more, .quit to leave.\n");
        remove(DEFS);
        remove(DECLS);
    }
    for (;;) {
        printf("c> ");
        if (!gets(line)) return 0;
        while (depth(line) > 0 && (n = strlen(line)) < sizeof line - 2) {
            printf("..> ");
            line[n] = '\n';
            if (!gets(line + n + 1)) break;
        }
        s = line;
        while (*s == ' ') s++;
        e = s + strlen(s);
        while (e > s && e[-1] == ' ') *--e = 0;
        if (!*s) continue;
        if (!strcmp(s, ".quit") || !strcmp(s, "exit") || !strcmp(s, ".q")) return 0;
        if (!strcmp(s, ".help")) {
            printf("  int x = 1;       a variable (kept)\n  x * 2            an expression (value shown)\n"
                   "  int f(int a) { return a; }   a function (kept)\n  #include <ui.h>  kept\n"
                   "  .list  what is kept   .clear  forget it   .quit  leave\n");
            continue;
        }
        if (!strcmp(s, ".clear")) { remove(DEFS); remove(DECLS); printf("cleared\n"); continue; }
        if (!strcmp(s, ".list")) {
            if ((f = fopen(DEFS, "r"))) { fclose(f); system("cat " DEFS); }
            if ((f = fopen(DECLS, "r"))) { fclose(f); system("cat " DECLS); }
            continue;
        }
        par = strchr(s, '(');
        eq = strchr(s, '=');
        if (*s == '#') { append(DEFS, s); continue; }
        if (is_type(s) && par && (!eq || par < eq) && strchr(s, '{')) { append(DEFS, s); continue; }
        if (!(f = fopen(PROG, "w"))) { printf("c: cannot write %s\n", PROG); return 1; }
        fputs("#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n", f);
        copy(f, DEFS);
        fputs("int main(void) {\n", f);
        copy(f, DECLS);
        if (is_type(s)) {
            fprintf(f, "%s\n", s);
            append(DECLS, s);
        } else if (e[-1] == ';' || e[-1] == '}') fprintf(f, "%s\n", s);
        else fprintf(f, "printf(\"%%d\\n\", (int)(%s));\n", s);
        fputs("return 0;\n}\n", f);
        fclose(f);
        remove(DIR "/line.cbc");
        if (!(f = fopen(SCRIPT, "w"))) return 1;
        fputs("cc " PROG " -q\nrun " DIR "/line.cbc\nc -r\n", f);
        fclose(f);
        exec_after("sh " SCRIPT);
        return 0;
    }
}

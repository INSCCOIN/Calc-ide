/* learn.c - `learn`: a C tutorial with exercises the IDE checks.
 *
 *   learn            the lessons, and which are done
 *   learn N          read lesson N; its exercise goes in /files/learn/lessonN.c
 *   learn check      compile and run your answer to the current lesson
 *   learn next       the next lesson not done yet
 *   learn hint       a hint for the current lesson
 *
 * An answer is right when the program prints what the lesson asks for
 * (spaces at the ends of lines do not matter). Progress is kept in
 * /bin/settings/learn.txt.
 */
#include "learn.h"
#include "shell.h"
#include "console.h"
#include "config.h"
#include "vfs.h"
#include "vm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LEARN_DIR "/files/learn"
#define LEARN_CONF CONF_DIR "/learn.txt"

typedef struct {
    const char *title;
    const char *text;       /* the lesson */
    const char *task;       /* the exercise */
    const char *starter;    /* the file it starts from */
    const char *expect;     /* what the program must print */
    const char *must;       /* a word the answer must use, or 0 */
    const char *hint;
} Lesson;

static const Lesson lessons[] = {
    {"Hello", 
     "A C program starts in main(). printf prints text; \\n starts a\n"
     "new line. #include <stdio.h> brings in printf.\n\n"
     "    #include <stdio.h>\n\n"
     "    int main(void)\n"
     "    {\n"
     "        printf(\"Hi there\\n\");\n"
     "        return 0;\n"
     "    }\n",
     "Print exactly:  Hello, PicoCalc!",
     "#include <stdio.h>\n\nint main(void)\n{\n    // print the greeting here\n    return 0;\n}\n",
     "Hello, PicoCalc!", "printf",
     "printf(\"Hello, PicoCalc!\\n\");"},
    {"Variables",
     "A variable holds a value. int is a whole number, double one with\n"
     "a fraction. printf shows them with %d and %g:\n\n"
     "    int apples = 3;\n"
     "    int pears = apples * 2;\n"
     "    printf(\"%d %d\\n\", apples, pears);    // 3 6\n\n"
     "Arithmetic: + - * / and % (the remainder). 7 / 2 is 3 with ints.\n",
     "a is 7 and b is 5. Print their sum and their product,\n"
     "with a space between:  12 35",
     "#include <stdio.h>\n\nint main(void)\n{\n    int a = 7;\n    int b = 5;\n    // print a + b and a * b\n    return 0;\n}\n",
     "12 35", 0,
     "printf(\"%d %d\\n\", a + b, a * b);"},
    {"Decisions",
     "if runs code only when a condition is true; else when it is not:\n\n"
     "    if (t > 30)\n"
     "        printf(\"hot\\n\");\n"
     "    else\n"
     "        printf(\"fine\\n\");\n\n"
     "Comparisons: == != < > <= >=. Join them with && (and) and || (or).\n"
     "n % 2 is 0 for an even number.\n",
     "n is 17. Print \"17 is odd\" or \"17 is even\" - work it out with\n"
     "if and %, so it would also be right for other numbers.",
     "#include <stdio.h>\n\nint main(void)\n{\n    int n = 17;\n    // odd or even?\n    return 0;\n}\n",
     "17 is odd", "if",
     "if (n % 2 == 0) printf(\"%d is even\\n\", n); else printf(\"%d is odd\\n\", n);"},
    {"Loops",
     "for repeats code. It has a start, a condition and a step:\n\n"
     "    for (int i = 0; i < 3; i++)\n"
     "        printf(\"%d\\n\", i);           // 0 1 2, one a line\n\n"
     "i++ adds one to i. Leave out the \\n to stay on one line.\n",
     "Print the numbers 1 to 10 on one line, a space between them:\n"
     "1 2 3 4 5 6 7 8 9 10",
     "#include <stdio.h>\n\nint main(void)\n{\n    // a for loop from 1 to 10\n    printf(\"\\n\");\n    return 0;\n}\n",
     "1 2 3 4 5 6 7 8 9 10", "for",
     "Print i and then a space, except after the last one: if (i < 10) printf(\" \");"},
    {"While",
     "while repeats as long as its condition is true:\n\n"
     "    int n = 100;\n"
     "    while (n > 1) {\n"
     "        n = n / 2;\n"
     "    }\n\n"
     "Dividing by 10 drops the last digit of a number: 1234 / 10 is 123.\n",
     "Count the digits of 90210 with a while loop and print the count: 5",
     "#include <stdio.h>\n\nint main(void)\n{\n    int n = 90210;\n    int digits = 0;\n    // count them\n    printf(\"%d\\n\", digits);\n    return 0;\n}\n",
     "5", "while",
     "while (n > 0) { n = n / 10; digits++; }"},
    {"Functions",
     "A function is a piece of code with a name. It takes values and\n"
     "can give one back with return:\n\n"
     "    int twice(int x)\n"
     "    {\n"
     "        return x * 2;\n"
     "    }\n\n"
     "    printf(\"%d\\n\", twice(21));       // 42\n",
     "Write int square(int n) that returns n * n, and print square(12): 144",
     "#include <stdio.h>\n\n// write square here\n\nint main(void)\n{\n    printf(\"%d\\n\", square(12));\n    return 0;\n}\n",
     "144", "int square",
     "int square(int n) { return n * n; }  - above main"},
    {"Arrays",
     "An array is a row of values of one type, numbered from 0:\n\n"
     "    int days[3] = {31, 28, 31};\n"
     "    printf(\"%d\\n\", days[1]);         // 28\n\n"
     "A for loop visits each one: for (i = 0; i < 3; i++) ...\n",
     "Add up the numbers in the array and print the total: 31",
     "#include <stdio.h>\n\nint main(void)\n{\n    int a[8] = {3, 1, 4, 1, 5, 9, 2, 6};\n    int total = 0;\n    // add them up\n    printf(\"%d\\n\", total);\n    return 0;\n}\n",
     "31", "for",
     "for (int i = 0; i < 8; i++) total += a[i];"},
    {"Strings",
     "A string is an array of char ending with a 0 (written '\\0').\n"
     "strlen (from <string.h>) gives its length, s[i] one letter:\n\n"
     "    char s[] = \"pico\";\n"
     "    printf(\"%c\\n\", s[0]);           // p\n"
     "    printf(\"%d\\n\", (int)strlen(s));   // 4\n\n"
     "putchar(c) prints one letter.\n",
     "Print the word backwards: clac",
     "#include <stdio.h>\n#include <string.h>\n\nint main(void)\n{\n    char word[] = \"calc\";\n    // print it backwards, then a new line\n    return 0;\n}\n",
     "clac", "strlen",
     "for (int i = strlen(word) - 1; i >= 0; i--) putchar(word[i]);"},
    {"Pointers",
     "A pointer holds the address of a variable. &x is the address of x;\n"
     "*p is the variable p points to:\n\n"
     "    int x = 1;\n"
     "    int *p = &x;\n"
     "    *p = 5;                         // x is 5 now\n\n"
     "Through pointers a function can change the caller's variables.\n",
     "Finish swap so it swaps the two variables. The program prints: 2 1",
     "#include <stdio.h>\n\nvoid swap(int *a, int *b)\n{\n    // swap *a and *b\n}\n\nint main(void)\n{\n    int x = 1, y = 2;\n    swap(&x, &y);\n    printf(\"%d %d\\n\", x, y);\n    return 0;\n}\n",
     "2 1", 0,
     "int t = *a; *a = *b; *b = t;"},
    {"Structs",
     "A struct groups values into one type:\n\n"
     "    struct point { int x, y; };\n"
     "    struct point p = {1, 2};\n"
     "    p.x = 10;\n\n"
     "With a pointer to a struct, use -> :  q->x = 10;\n",
     "Finish move so it moves the point by dx, dy. It prints: (3, 4)",
     "#include <stdio.h>\n\nstruct point { int x, y; };\n\nvoid move(struct point *p, int dx, int dy)\n{\n    // move it\n}\n\nint main(void)\n{\n    struct point p = {1, 1};\n    move(&p, 2, 3);\n    printf(\"(%d, %d)\\n\", p.x, p.y);\n    return 0;\n}\n",
     "(3, 4)", "->",
     "p->x += dx; p->y += dy;"},
    {"Recursion",
     "A function can call itself, if it stops somewhere:\n\n"
     "    int sum(int n)                  // 1 + 2 + ... + n\n"
     "    {\n"
     "        if (n == 0) return 0;\n"
     "        return n + sum(n - 1);\n"
     "    }\n\n"
     "Use long long (and %lld) for numbers past two thousand million.\n",
     "Write a recursive factorial and print factorial(10): 3628800",
     "#include <stdio.h>\n\nint factorial(int n)\n{\n    // n! = n * (n - 1)!, and 0! = 1\n    return 1;\n}\n\nint main(void)\n{\n    printf(\"%d\\n\", factorial(10));\n    return 0;\n}\n",
     "3628800", "factorial(n - 1)",
     "if (n == 0) return 1; return n * factorial(n - 1);"},
    {"Files",
     "fopen opens a file: \"w\" to write, \"r\" to read. fprintf writes\n"
     "to it, fgets reads a line, fclose closes it:\n\n"
     "    FILE *f = fopen(\"/files/a.txt\", \"w\");\n"
     "    fprintf(f, \"%d\\n\", 42);\n"
     "    fclose(f);\n\n"
     "fopen gives NULL when it cannot open the file: check it.\n",
     "Write the line \"saved on the PicoCalc\" to /files/learn/note.txt,\n"
     "then read it back and print it.",
     "#include <stdio.h>\n\nint main(void)\n{\n    char line[80];\n    // write the file, close it, open it again and read the line\n    return 0;\n}\n",
     "saved on the PicoCalc", "fgets",
     "fopen(..., \"w\"), fprintf, fclose; then fopen(..., \"r\"), fgets(line, sizeof line, f), printf(\"%s\", line)"},
};
#define NLESSONS ((int)(sizeof lessons / sizeof lessons[0]))

static int done[32], current = 1;

static void load(void)
{
    char *t;
    int n, i;
    memset(done, 0, sizeof done);
    current = 1;
    t = vfs_load(LEARN_CONF, &n, 0);
    if (!t) return;
    if (!strncmp(t, "current ", 8)) current = atoi(t + 8);
    for (i = 0; i < n; i++)
        if (!strncmp(t + i, "done ", 5)) { int k = atoi(t + i + 5); if (k >= 1 && k <= NLESSONS) done[k] = 1; }
    if (current < 1 || current > NLESSONS) current = 1;
    free(t);
}

static void save(void)
{
    char b[400];
    int n, i;
    n = snprintf(b, sizeof b, "current %d\n", current);
    for (i = 1; i <= NLESSONS && n < (int)sizeof b - 12; i++) if (done[i]) n += snprintf(b + n, sizeof b - (size_t)n, "done %d\n", i);
    vfs_mkdirs(CONF_DIR);
    vfs_save(LEARN_CONF, b, n);
}

static void path_of(int k, char *p) { snprintf(p, VFS_PATH, LEARN_DIR "/lesson%d.c", k); }

static void show(int k)
{
    const Lesson *l = &lessons[k - 1];
    char p[VFS_PATH];
    path_of(k, p);
    con_set_fg(14);
    con_printf("Lesson %d of %d: %s\n\n", k, NLESSONS, l->title);
    con_default_color();
    con_puts(l->text);
    con_set_fg(11);
    con_puts("\nExercise: ");
    con_default_color();
    con_printf("%s\n", l->task);
    if (!vfs_stat(p, 0, 0)) {
        vfs_mkdirs(LEARN_DIR);
        vfs_save(p, l->starter, (int)strlen(l->starter));
    }
    con_set_fg(8);
    con_printf("\nedit %s, then: learn check  (learn hint helps)\n", p);
    con_default_color();
    current = k;
    save();
}

/* the text without spaces at line ends or blank lines at the end */
static void tidy(char *s)
{
    char *r = s, *w = s;
    while (*r) {
        if (*r == '\r') { r++; continue; }
        if (*r == '\n') { while (w > s && (w[-1] == ' ' || w[-1] == '\t')) w--; }
        *w++ = *r++;
    }
    while (w > s && (w[-1] == '\n' || w[-1] == ' ' || w[-1] == '\t')) w--;
    *w = 0;
}

/* the code without comments or spaces, to look for a word in it */
static void squeeze(char *s)
{
    char *r = s, *w = s;
    while (*r) {
        if (r[0] == '/' && r[1] == '/') { while (*r && *r != '\n') r++; continue; }
        if (r[0] == '/' && r[1] == '*') { r += 2; while (*r && !(r[0] == '*' && r[1] == '/')) r++; if (*r) r += 2; continue; }
        if (*r != ' ' && *r != '\t' && *r != '\n' && *r != '\r') *w++ = *r;
        r++;
    }
    *w = 0;
}

static int check(int k)
{
    const Lesson *l = &lessons[k - 1];
    char p[VFS_PATH], out[VFS_PATH], *src, *got;
    vfile *tmp, *old;
    int n, line, rc;
    path_of(k, p);
    src = vfs_load(p, &n, 0);
    if (!src) { con_printf("no %s yet: learn %d\n", p, k); return 1; }
    squeeze(src);
    if (l->must) {
        char m[40];
        snprintf(m, sizeof m, "%s", l->must);
        squeeze(m);
        if (!strstr(src, m)) {
            con_printf("Not yet: this lesson's answer uses %s.\n", l->must);
            free(src);
            return 1;
        }
    }
    free(src);
    if (shell_compile(p, out, &line) != 0) { con_puts("Fix the error first (edit shows the line).\n"); return 1; }
    tmp = vfs_open(LEARN_DIR "/.out", "w");
    old = tmp ? con_redirect_out(tmp) : 0;
    rc = shell_run_program(out, 0);
    if (tmp) { con_redirect_out(old); vfs_close(tmp); }
    got = vfs_load(LEARN_DIR "/.out", &n, 0);
    vfs_remove(LEARN_DIR "/.out");
    if (!got) { con_puts("learn: cannot read the output\n"); return 1; }
    {   /* without the [instr ...] statistics line */
        char *st = strstr(got, "\n[");
        if (st && strstr(st, " instr,")) st[1] = 0;
        else if (!strncmp(got, "[", 1) && strstr(got, " instr,")) got[0] = 0;
    }
    tidy(got);
    con_set_fg(8);
    con_printf("your program printed:\n");
    con_default_color();
    con_printf("%s\n", got);
    if (rc == 0 && !strcmp(got, l->expect)) {
        con_set_fg(10);
        con_printf("\nRight! Lesson %d done.", k);
        con_default_color();
        done[k] = 1;
        if (k < NLESSONS) { con_printf(" Next: learn %d\n", k + 1); current = k + 1; }
        else con_puts(" That was the last lesson - well done.\n");
        save();
        free(got);
        return 0;
    }
    con_set_fg(11);
    con_printf("\nNot yet. Wanted:\n");
    con_default_color();
    con_printf("%s\n", l->expect);
    if (rc) con_puts("(the program did not end with return 0)\n");
    free(got);
    return 1;
}

int c_learn(int argc, char **argv)
{
    int i;
    load();
    if (argc < 2) {
        int n = 0;
        con_set_fg(14);
        con_puts("Learn C - a lesson, then an exercise the IDE checks\n");
        con_default_color();
        for (i = 1; i <= NLESSONS; i++) {
            con_set_fg(done[i] ? 10 : i == current ? 15 : 7);
            con_printf(" %s %2d  %s\n", done[i] ? "*" : i == current ? ">" : " ", i, lessons[i - 1].title);
            n += done[i];
        }
        con_default_color();
        con_printf("%d of %d done.  learn N reads one, learn next goes on\n", n, NLESSONS);
        return 0;
    }
    if (!strcmp(argv[1], "check")) return check(argc > 2 ? atoi(argv[2]) > 0 && atoi(argv[2]) <= NLESSONS ? atoi(argv[2]) : current : current);
    if (!strcmp(argv[1], "hint")) { con_printf("hint: %s\n", lessons[current - 1].hint); return 0; }
    if (!strcmp(argv[1], "next")) {
        for (i = 1; i <= NLESSONS && done[i]; i++) ;
        if (i > NLESSONS) { con_puts("all lessons are done\n"); return 0; }
        show(i);
        return 0;
    }
    if (!strcmp(argv[1], "reset")) { memset(done, 0, sizeof done); current = 1; save(); con_puts("progress cleared (your files stay)\n"); return 0; }
    i = atoi(argv[1]);
    if (i < 1 || i > NLESSONS) { con_printf("usage: learn [N|next|check|hint|reset]  (lessons 1-%d)\n", NLESSONS); return 1; }
    show(i);
    return 0;
}

// rpn.c - a reverse Polish notation calculator.
// Type numbers and operators separated by spaces: 3 4 + 2 *
// Operators: + - * / ^ neg sqrt sin cos tan ln log exp inv dup drop swap clear pi e
// The stack is shown after every line. q quits.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

double st[64];
int sp;
char line[128];

void push(double v) { if (sp < 64) st[sp++] = v; else printf("stack full\n"); }
int need(int n) { if (sp < n) { printf("need %d number%s\n", n, n > 1 ? "s" : ""); return 0; } return 1; }

int word(char *w)
{
    double a, b;
    char *end;
    double v = strtod(w, &end);
    if (end != w && *end == 0) { push(v); return 1; }
    if (!strcmp(w, "pi")) { push(M_PI); return 1; }
    if (!strcmp(w, "e")) { push(M_E); return 1; }
    if (!strcmp(w, "clear")) { sp = 0; return 1; }
    if (strchr("+-*/^", w[0]) && w[1] == 0) {
        if (!need(2)) return 0;
        b = st[--sp];
        a = st[--sp];
        if (w[0] == '+') push(a + b);
        if (w[0] == '-') push(a - b);
        if (w[0] == '*') push(a * b);
        if (w[0] == '/') push(a / b);
        if (w[0] == '^') push(pow(a, b));
        return 1;
    }
    if (!strcmp(w, "swap")) { if (!need(2)) return 0; a = st[sp - 1]; st[sp - 1] = st[sp - 2]; st[sp - 2] = a; return 1; }
    if (!need(1)) return 0;
    a = st[sp - 1];
    if (!strcmp(w, "dup")) push(a);
    else if (!strcmp(w, "drop")) sp--;
    else if (!strcmp(w, "neg")) st[sp - 1] = -a;
    else if (!strcmp(w, "sqrt")) st[sp - 1] = sqrt(a);
    else if (!strcmp(w, "sin")) st[sp - 1] = sin(a);
    else if (!strcmp(w, "cos")) st[sp - 1] = cos(a);
    else if (!strcmp(w, "tan")) st[sp - 1] = tan(a);
    else if (!strcmp(w, "ln")) st[sp - 1] = log(a);
    else if (!strcmp(w, "log")) st[sp - 1] = log10(a);
    else if (!strcmp(w, "exp")) st[sp - 1] = exp(a);
    else if (!strcmp(w, "inv")) st[sp - 1] = 1 / a;
    else { printf("unknown: %s\n", w); return 0; }
    return 1;
}

int main(void)
{
    int i;
    char *w;
    printf("RPN calculator. Example: 3 4 + 2 *   (q quits)\n");
    for (;;) {
        printf("> ");
        if (!fgets(line, sizeof(line), stdin)) break;
        if (line[0] == 'q') break;
        for (w = strtok(line, " \t\n"); w; w = strtok(0, " \t\n"))
            if (!word(w)) break;
        for (i = 0; i < sp; i++) printf("%d: %.10g\n", sp - i, st[i]);
    }
    return 0;
}

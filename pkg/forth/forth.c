// forth - a Forth to type into, for the PicoCalc.
//   forth               the interpreter: type words, see " ok"
//   forth prog.fs       run a file first (then stay; forth prog.fs -x exits)
// Try:  2 3 + .     : sq dup * ;  7 sq .     words     see sq     bye
// What it has: integers (32-bit), the stack words, arithmetic and logic,
// variables, constants, create/does>, if else then, begin until/again/
// while repeat, do loop +loop i j leave, recursion, strings (." s" type),
// number bases (hex decimal), include FILE, and words for the PicoCalc:
// page at-xy key key? ms beep color pixel rand.  See "help" for the list.
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <setjmp.h>
#include <picocalc.h>

#define MEMC 12288          // cells of memory (48 KB): code and data
#define NWORDS 600
#define DS 256
#define RS 256

enum {  // the primitives, in the same order as their names below
    P_EXIT, P_LIT, P_BRANCH, P_0BRANCH, P_DO, P_QDO, P_LOOP, P_PLOOP, P_SLIT, P_DOES,
    P_ADD, P_SUB, P_MUL, P_DIV, P_MOD, P_DIVMOD, P_NEG, P_ABS, P_MIN, P_MAX,
    P_AND, P_OR, P_XOR, P_INV, P_LSH, P_RSH, P_EQ, P_NE, P_LT, P_GT, P_ULT, P_ZEQ, P_ZLT, P_ZGT,
    P_INC, P_DEC, P_MUL2, P_DIV2, P_MULDIV,
    P_DUP, P_DROP, P_SWAP, P_OVER, P_ROT, P_MROT, P_NIP, P_TUCK, P_PICK, P_ROLL, P_QDUP,
    P_2DUP, P_2DROP, P_2SWAP, P_2OVER, P_DEPTH, P_TOR, P_FROMR, P_RAT,
    P_FETCH, P_STORE, P_PSTORE, P_CFETCH, P_CSTORE, P_COMMA, P_CCOMMA, P_HERE, P_ALLOT, P_CELLS, P_CELLP,
    P_DOT, P_UDOT, P_DOTR, P_DOTS, P_EMIT, P_CR, P_SPACE, P_SPACES, P_TYPE, P_KEY, P_KEYQ,
    P_I, P_J, P_LEAVE, P_UNLOOP, P_EXECUTE, P_FILL, P_MOVE, P_COUNT,
    P_PAGE, P_ATXY, P_MS, P_BEEP, P_COLOR, P_PIXEL, P_RAND, P_MILLIS, P_BYE, P_WORDS, P_BASE,
    P_CREATE, P_VARIABLE, P_CONSTANT,
    NPRIM
};

char *prim_names[] = {
    "exit", "(lit)", "(branch)", "(0branch)", "(do)", "(?do)", "(loop)", "(+loop)", "(s\")", "(does>)",
    "+", "-", "*", "/", "mod", "/mod", "negate", "abs", "min", "max",
    "and", "or", "xor", "invert", "lshift", "rshift", "=", "<>", "<", ">", "u<", "0=", "0<", "0>",
    "1+", "1-", "2*", "2/", "*/",
    "dup", "drop", "swap", "over", "rot", "-rot", "nip", "tuck", "pick", "roll", "?dup",
    "2dup", "2drop", "2swap", "2over", "depth", ">r", "r>", "r@",
    "@", "!", "+!", "c@", "c!", ",", "c,", "here", "allot", "cells", "cell+",
    ".", "u.", ".r", ".s", "emit", "cr", "space", "spaces", "type", "key", "key?",
    "i", "j", "leave", "unloop", "execute", "fill", "move", "count",
    "page", "at-xy", "ms", "beep", "color", "pixel", "rand", "millis", "bye", "words", "base",
    "create", "variable", "constant",
    0};

#define K_PRIM 0
#define K_COLON 1
#define K_VAR 2
#define K_CONST 3
#define K_CREATE 4

typedef struct { char name[24]; int kind, imm, val, does, hidden; } Word;

int mem[MEMC];
Word dict[NWORDS];
int nwords, here_, base = 10, state, latest = -1;
int ds[DS], sp, rs[RS], rp;
char line[160];
int in_pos, in_len, done, colon_start;
jmp_buf err_jb;
int ctrl[64], csp;              // the control stack while compiling: if/begin/do places
char *mem_b;                    // the same memory, as bytes

void fail(char *what, char *name)
{
    if (name) printf("%s: %s\n", name, what); else printf("%s\n", what);
    if (state && latest >= 0) { here_ = colon_start; nwords = latest; latest = nwords - 1; }   // drop the half-made word
    state = 0;
    sp = rp = csp = 0;
    longjmp(err_jb, 1);
}

void push(int v) { if (sp >= DS) fail("stack overflow", 0); ds[sp++] = v; }
int pop(void) { if (sp <= 0) fail("stack empty", 0); return ds[--sp]; }
void rpush(int v) { if (rp >= RS) fail("return stack overflow", 0); rs[rp++] = v; }
int rpop(void) { if (rp <= 0) fail("return stack empty", 0); return rs[--rp]; }

void comma(int v) { if (here_ >= MEMC * 4 - 4) fail("memory full", 0); here_ = (here_ + 3) & ~3; mem[here_ / 4] = v; here_ += 4; }
int cell(int a) { if (a < 0 || a > MEMC * 4 - 4 || (a & 3)) fail("bad address", 0); return a / 4; }
int byte(int a) { if (a < 0 || a >= MEMC * 4) fail("bad address", 0); return a; }

int find(char *name)
{
    int i;
    for (i = nwords - 1; i >= 0; i--) if (!dict[i].hidden && !strcasecmp(dict[i].name, name)) return i;
    return -1;
}

int add_word(char *name, int kind, int val)
{
    if (nwords >= NWORDS) fail("dictionary full", 0);
    snprintf(dict[nwords].name, 24, "%s", name);
    dict[nwords].kind = kind;
    dict[nwords].val = val;
    dict[nwords].imm = 0;
    dict[nwords].does = -1;
    dict[nwords].hidden = 0;
    return nwords++;
}

// the next word of input, or 0 at the end of the line
char *word(void)
{
    static char w[64];
    int n = 0;
    while (in_pos < in_len && isspace(line[in_pos])) in_pos++;
    if (in_pos >= in_len) return 0;
    while (in_pos < in_len && !isspace(line[in_pos]) && n < 63) w[n++] = line[in_pos++];
    w[n] = 0;
    return w;
}

// text up to a delimiter (for ." s" ( and comments)
int upto(char d, char *out, int max)
{
    int n = 0;
    if (in_pos < in_len && line[in_pos] == ' ') in_pos++;
    while (in_pos < in_len && line[in_pos] != d) { if (n < max - 1) out[n++] = line[in_pos]; in_pos++; }
    if (in_pos < in_len) in_pos++;
    out[n] = 0;
    return n;
}

int number(char *s, int *v)
{
    int neg = 0, d, b = base, any = 0;
    long long n = 0;
    if (s[0] == '\'' && s[1] && s[2] == '\'' && !s[3]) { *v = s[1]; return 1; }
    if (*s == '-' && s[1]) { neg = 1; s++; }
    if (*s == '$') { b = 16; s++; } else if (*s == '#') { b = 10; s++; } else if (*s == '%') { b = 2; s++; }
    for (; *s; s++) {
        int c = tolower(*s);
        d = isdigit(c) ? c - '0' : c >= 'a' && c <= 'z' ? c - 'a' + 10 : 99;
        if (d >= b) return 0;
        n = n * b + d;
        any = 1;
    }
    if (!any) return 0;
    *v = (int)(neg ? -n : n);
    return 1;
}

void print_num(int v, int width, int unsign)
{
    char t[40];
    int n = 0, neg = !unsign && v < 0, i;
    unsigned u = neg ? (unsigned)-v : (unsigned)v;
    do { int d = (int)(u % (unsigned)base); t[n++] = (char)(d < 10 ? '0' + d : 'A' + d - 10); u /= (unsigned)base; } while (u && n < 38);
    if (neg) t[n++] = '-';
    for (i = n; i < width; i++) putchar(' ');
    while (n) putchar(t[--n]);
}

void run(int xt);

// the inner interpreter: run the code at cell index ip until its exit
void inner(int ip)
{
    int base_rp = rp, a, b, xt;
    rpush(-1);
    for (;;) {
        if ((xt = mem[ip++]) >= NPRIM || xt < 0) {
            if (xt < 0 || xt >= nwords) fail("bad code", 0);
            if (dict[xt].kind == K_COLON) { rpush(ip); ip = dict[xt].val; }
            else if (dict[xt].kind == K_CREATE && dict[xt].does >= 0) { push(dict[xt].val); rpush(ip); ip = dict[xt].does; }
            else run(xt);
            continue;
        }
        switch (xt) {
        case P_EXIT:
            ip = rpop();
            if (ip < 0) { rp = base_rp; return; }
            break;
        case P_LIT: push(mem[ip++]); break;
        case P_BRANCH: ip = mem[ip]; break;
        case P_0BRANCH: if (pop() == 0) ip = mem[ip]; else ip++; break;
        case P_DO: case P_QDO:
            a = pop(); b = pop();               // ( limit start -- )
            if (xt == P_QDO && a == b) { ip = mem[ip]; break; }
            rpush(mem[ip++]); rpush(b); rpush(a);
            break;
        case P_LOOP: case P_PLOOP: {
            int step = xt == P_PLOOP ? pop() : 1, old, lim, nw;
            if (rp < 3) fail("loop without do", 0);
            old = rs[rp - 1];
            lim = rs[rp - 2];
            nw = old + step;
            // done when the index crosses the line between limit-1 and limit
            if (((old - lim) ^ (nw - lim)) < 0) {
                rp -= 3;
                ip++;
            } else { rs[rp - 1] = nw; ip = mem[ip]; }
            break;
        }
        case P_LEAVE: if (rp < 3) fail("leave without do", 0); ip = rs[rp - 3]; rp -= 3; break;
        case P_UNLOOP: if (rp < 3) fail("unloop without do", 0); rp -= 3; break;
        case P_I: if (rp < 3) fail("i outside a loop", 0); push(rs[rp - 1]); break;
        case P_J: if (rp < 6) fail("j outside two loops", 0); push(rs[rp - 4]); break;
        case P_SLIT: a = mem[ip++]; push(ip * 4); push(a); ip += (a + 3) / 4; break;
        case P_DOES:                // the rest of this word becomes what the newest word does
            if (latest < 0) fail("does> without create", 0);
            dict[latest].does = ip;
            ip = rpop();
            if (ip < 0) { rp = base_rp; return; }
            break;
        case P_TOR: rpush(pop()); break;
        case P_FROMR: push(rpop()); break;
        case P_RAT: if (rp <= base_rp + 1) fail("return stack empty", 0); push(rs[rp - 1]); break;
        case P_EXECUTE: a = pop(); if (a < 0 || a >= nwords) fail("bad execution token", 0);
            if (dict[a].kind == K_COLON) { rpush(ip); ip = dict[a].val; }
            else if (dict[a].kind == K_CREATE && dict[a].does >= 0) { push(dict[a].val); rpush(ip); ip = dict[a].does; }
            else run(a);
            break;
        default: run(xt);
        }
    }
}

void words(void)
{
    int i, col = 0, w = screen_cols();
    for (i = nwords - 1; i >= 0; i--) {
        int l = strlen(dict[i].name);
        if (dict[i].hidden || dict[i].name[0] == '(') continue;
        if (col + l + 1 > w) { printf("\n"); col = 0; }
        printf("%s ", dict[i].name);
        col += l + 1;
    }
    printf("\n");
}

// one primitive (or a variable, constant or created word)
void run(int xt)
{
    int a, b, c;
    if (xt >= NPRIM) {
        Word *w = &dict[xt];
        if (w->kind == K_VAR || w->kind == K_CREATE) { push(w->val); if (w->does >= 0) inner(w->does); return; }
        if (w->kind == K_CONST) { push(w->val); return; }
        if (w->kind == K_COLON) { inner(w->val); return; }
    }
    switch (xt) {
    case P_ADD: b = pop(); a = pop(); push(a + b); break;
    case P_SUB: b = pop(); a = pop(); push(a - b); break;
    case P_MUL: b = pop(); a = pop(); push(a * b); break;
    case P_DIV: b = pop(); a = pop(); if (!b) fail("divide by 0", 0); push(a / b); break;
    case P_MOD: b = pop(); a = pop(); if (!b) fail("divide by 0", 0); push(a % b); break;
    case P_DIVMOD: b = pop(); a = pop(); if (!b) fail("divide by 0", 0); push(a % b); push(a / b); break;
    case P_MULDIV: c = pop(); b = pop(); a = pop(); if (!c) fail("divide by 0", 0); push((int)((long long)a * b / c)); break;
    case P_NEG: push(-pop()); break;
    case P_ABS: a = pop(); push(a < 0 ? -a : a); break;
    case P_MIN: b = pop(); a = pop(); push(a < b ? a : b); break;
    case P_MAX: b = pop(); a = pop(); push(a > b ? a : b); break;
    case P_AND: b = pop(); a = pop(); push(a & b); break;
    case P_OR: b = pop(); a = pop(); push(a | b); break;
    case P_XOR: b = pop(); a = pop(); push(a ^ b); break;
    case P_INV: push(~pop()); break;
    case P_LSH: b = pop(); a = pop(); push(a << b); break;
    case P_RSH: b = pop(); a = pop(); push((int)((unsigned)a >> b)); break;
    case P_EQ: b = pop(); a = pop(); push(a == b ? -1 : 0); break;
    case P_NE: b = pop(); a = pop(); push(a != b ? -1 : 0); break;
    case P_LT: b = pop(); a = pop(); push(a < b ? -1 : 0); break;
    case P_GT: b = pop(); a = pop(); push(a > b ? -1 : 0); break;
    case P_ULT: b = pop(); a = pop(); push((unsigned)a < (unsigned)b ? -1 : 0); break;
    case P_ZEQ: push(pop() == 0 ? -1 : 0); break;
    case P_ZLT: push(pop() < 0 ? -1 : 0); break;
    case P_ZGT: push(pop() > 0 ? -1 : 0); break;
    case P_INC: push(pop() + 1); break;
    case P_DEC: push(pop() - 1); break;
    case P_MUL2: push(pop() * 2); break;
    case P_DIV2: push(pop() >> 1); break;
    case P_DUP: a = pop(); push(a); push(a); break;
    case P_DROP: pop(); break;
    case P_SWAP: b = pop(); a = pop(); push(b); push(a); break;
    case P_OVER: b = pop(); a = pop(); push(a); push(b); push(a); break;
    case P_ROT: c = pop(); b = pop(); a = pop(); push(b); push(c); push(a); break;
    case P_MROT: c = pop(); b = pop(); a = pop(); push(c); push(a); push(b); break;
    case P_NIP: b = pop(); pop(); push(b); break;
    case P_TUCK: b = pop(); a = pop(); push(b); push(a); push(b); break;
    case P_PICK: a = pop(); if (a < 0 || a >= sp) fail("pick: not that deep", 0); push(ds[sp - 1 - a]); break;
    case P_ROLL: a = pop(); if (a < 0 || a >= sp) fail("roll: not that deep", 0);
        b = ds[sp - 1 - a]; memmove(&ds[sp - 1 - a], &ds[sp - a], a * 4); ds[sp - 1] = b; break;
    case P_QDUP: a = pop(); push(a); if (a) push(a); break;
    case P_2DUP: b = pop(); a = pop(); push(a); push(b); push(a); push(b); break;
    case P_2DROP: pop(); pop(); break;
    case P_2SWAP: { int d = pop(); c = pop(); b = pop(); a = pop(); push(c); push(d); push(a); push(b); } break;
    case P_2OVER: { int d = pop(); c = pop(); b = pop(); a = pop(); push(a); push(b); push(c); push(d); push(a); push(b); } break;
    case P_DEPTH: push(sp); break;
    case P_TOR: case P_FROMR: case P_RAT: case P_I: case P_J: case P_LEAVE: case P_UNLOOP:
        fail("only inside a definition", prim_names[xt]);
    case P_FETCH: a = pop(); push(a == -1 ? base : mem[cell(a)]); break;
    case P_STORE:
        a = pop(); b = pop();
        if (a == -1) { if (b < 2 || b > 36) fail("base must be 2 to 36", 0); base = b; }
        else mem[cell(a)] = b;
        break;
    case P_PSTORE: a = pop(); b = pop(); mem[cell(a)] += b; break;
    case P_CFETCH: push((unsigned char)mem_b[byte(pop())]); break;
    case P_CSTORE: a = pop(); b = pop(); mem_b[byte(a)] = (char)b; break;
    case P_COMMA: comma(pop()); break;
    case P_CCOMMA: if (here_ >= MEMC * 4) fail("memory full", 0); mem_b[here_++] = (char)pop(); break;
    case P_HERE: push(here_); break;
    case P_ALLOT: a = pop(); if (here_ + a > MEMC * 4 || here_ + a < 0) fail("memory full", 0); here_ += a; break;
    case P_CELLS: push(pop() * 4); break;
    case P_CELLP: push(pop() + 4); break;
    case P_DOT: print_num(pop(), 0, 0); putchar(' '); break;
    case P_UDOT: print_num(pop(), 0, 1); putchar(' '); break;
    case P_DOTR: b = pop(); a = pop(); print_num(a, b, 0); break;
    case P_DOTS: printf("<%d> ", sp); for (a = 0; a < sp; a++) { print_num(ds[a], 0, 0); putchar(' '); } break;
    case P_EMIT: putchar(pop()); break;
    case P_CR: putchar('\n'); break;
    case P_SPACE: putchar(' '); break;
    case P_SPACES: for (a = pop(); a > 0; a--) putchar(' '); break;
    case P_TYPE: b = pop(); a = pop(); for (c = 0; c < b; c++) putchar(mem_b[byte(a + c)]); break;
    case P_KEY: push(getkey()); break;
    case P_KEYQ: push(kbhit() ? -1 : 0); break;
    case P_FILL: c = pop(); b = pop(); a = pop(); if (b > 0) { byte(a); byte(a + b - 1); memset(mem_b + a, c, b); } break;
    case P_MOVE: c = pop(); b = pop(); a = pop(); if (c > 0) { byte(a); byte(a + c - 1); byte(b); byte(b + c - 1); memmove(mem_b + b, mem_b + a, c); } break;
    case P_COUNT: a = pop(); push(a + 1); push((unsigned char)mem_b[byte(a)]); break;
    case P_PAGE: cls(); break;
    case P_ATXY: b = pop(); a = pop(); gotoxy(a, b); break;
    case P_MS: delay(pop()); break;
    case P_BEEP: b = pop(); a = pop(); beep(a, b); break;
    case P_COLOR: b = pop(); a = pop(); setcolor(a, b); break;
    case P_PIXEL: c = pop(); b = pop(); a = pop(); pixel(a, b, c); break;
    case P_RAND: a = pop(); push(a > 0 ? rand() % a : 0); break;
    case P_MILLIS: push(millis()); break;
    case P_BYE: done = 1; break;
    case P_WORDS: words(); break;
    case P_BASE: push(-1); break;          // base is a pseudo address: base @ and base ! work
    case P_EXECUTE:
        a = pop();
        if (a < 0 || a >= nwords) fail("bad execution token", 0);
        if (dict[a].kind == K_COLON) inner(dict[a].val); else run(a);
        break;
    case P_CREATE: case P_VARIABLE: case P_CONSTANT: {    // they take the next word of input as the name
        char *n = word();
        if (!n) fail("needs a name", prim_names[xt]);
        if (xt == P_CONSTANT) { latest = add_word(n, K_CONST, pop()); break; }
        here_ = (here_ + 3) & ~3;
        latest = add_word(n, xt == P_CREATE ? K_CREATE : K_VAR, here_);
        if (xt == P_VARIABLE) comma(0);
        break;
    }
    default: fail("cannot run that here", prim_names[xt]);
    }
}

void compile_lit(int v) { comma(P_LIT); comma(v); }

// a string into the code: (s") length bytes...
void compile_str(char *s)
{
    int n = strlen(s);
    comma(P_SLIT);
    comma(n);
    if (here_ + n + 4 > MEMC * 4) fail("memory full", 0);
    memcpy(mem_b + here_, s, n);
    here_ = (here_ + n + 3) & ~3;
}

// see WORD: its definition, decompiled
void see(char *name)
{
    int xt = find(name), ip, op;
    if (xt < 0) { printf("%s ?\n", name); return; }
    if (dict[xt].kind == K_PRIM) { printf("%s is built in\n", name); return; }
    if (dict[xt].kind == K_CONST) { printf("%d constant %s\n", dict[xt].val, name); return; }
    if (dict[xt].kind == K_VAR) { printf("variable %s ( = %d)\n", name, mem[dict[xt].val / 4]); return; }
    if (dict[xt].kind == K_CREATE && dict[xt].does < 0) { printf("create %s\n", name); return; }
    ip = dict[xt].kind == K_COLON ? dict[xt].val : dict[xt].does;
    {
        int end = here_ / 4, k;     // the word ends where the next one starts
        for (k = 0; k < nwords; k++) {
            if (dict[k].kind == K_COLON && dict[k].val > ip && dict[k].val < end) end = dict[k].val;
            if (dict[k].kind != K_PRIM && dict[k].kind != K_CONST && dict[k].kind != K_COLON && dict[k].val / 4 > ip && dict[k].val / 4 < end) end = dict[k].val / 4;
        }
        printf(": %s ", name);
        while (ip < end) {
            op = mem[ip++];
            if (op == P_EXIT && ip >= end) break;
            if (op == P_LIT) printf("%d ", mem[ip++]);
            else if (op == P_BRANCH || op == P_0BRANCH || op == P_DO || op == P_QDO || op == P_LOOP || op == P_PLOOP)
                printf("%s>%d ", prim_names[op], mem[ip++]);
            else if (op == P_SLIT) { int n = mem[ip++]; printf("s\" %.*s\" ", n, mem_b + ip * 4); ip += (n + 3) / 4; }
            else if (op == P_DOES) printf("does> ");
            else if (op >= 0 && op < nwords) printf("%s ", dict[op].name);
            else printf("?%d ", op);
        }
    }
    printf(";\n");
}

void include_file(char *path);

// the compiler's immediate words; 1 if w was one
int immediate(char *w)
{
    int a;
    char s[160];
    if (!strcmp(w, ";")) {
        if (csp) fail("unfinished if/do/begin", ";");
        comma(P_EXIT);
        dict[latest].hidden = 0;
        state = 0;
        return 1;
    }
    if (!strcasecmp(w, "if")) { comma(P_0BRANCH); ctrl[csp++] = here_ / 4; comma(0); return 1; }
    if (!strcasecmp(w, "else")) {
        if (!csp) fail("else without if", 0);
        comma(P_BRANCH); a = here_ / 4; comma(0);
        mem[ctrl[--csp]] = here_ / 4;
        ctrl[csp++] = a;
        return 1;
    }
    if (!strcasecmp(w, "then")) { if (!csp) fail("then without if", 0); mem[ctrl[--csp]] = here_ / 4; return 1; }
    if (!strcasecmp(w, "begin")) { ctrl[csp++] = here_ / 4; return 1; }
    if (!strcasecmp(w, "until")) { if (!csp) fail("until without begin", 0); comma(P_0BRANCH); comma(ctrl[--csp]); return 1; }
    if (!strcasecmp(w, "again")) { if (!csp) fail("again without begin", 0); comma(P_BRANCH); comma(ctrl[--csp]); return 1; }
    if (!strcasecmp(w, "while")) {
        if (!csp) fail("while without begin", 0);
        comma(P_0BRANCH); a = here_ / 4; comma(0);
        ctrl[csp] = ctrl[csp - 1]; ctrl[csp - 1] = a; csp++;       // ( dest -- orig dest )
        return 1;
    }
    if (!strcasecmp(w, "repeat")) {
        if (csp < 2) fail("repeat without while", 0);
        comma(P_BRANCH); comma(ctrl[--csp]);
        mem[ctrl[--csp]] = here_ / 4;
        return 1;
    }
    if (!strcasecmp(w, "do") || !strcasecmp(w, "?do")) {
        comma(w[0] == '?' ? P_QDO : P_DO);
        ctrl[csp++] = here_ / 4;       // the exit address goes here, filled in by loop
        comma(0);
        ctrl[csp++] = here_ / 4;       // the loop starts here
        return 1;
    }
    if (!strcasecmp(w, "loop") || !strcasecmp(w, "+loop")) {
        if (csp < 2) fail("loop without do", 0);
        comma(w[0] == '+' ? P_PLOOP : P_LOOP);
        comma(ctrl[--csp]);
        mem[ctrl[--csp]] = here_ / 4;
        return 1;
    }
    if (!strcasecmp(w, "recurse")) { comma(latest); return 1; }
    if (!strcasecmp(w, "does>")) { comma(P_DOES); return 1; }
    if (!strcmp(w, "[']")) { char *n = word(); if (!n || (a = find(n)) < 0) fail("?", n); compile_lit(a); return 1; }
    if (!strcasecmp(w, "[char]")) { char *n = word(); if (!n) fail("[char] needs a letter", 0); compile_lit(n[0]); return 1; }
    if (!strcasecmp(w, "literal")) { compile_lit(pop()); return 1; }
    if (!strcmp(w, ".\"")) { upto('"', s, sizeof s); compile_str(s); comma(P_TYPE); return 1; }
    if (!strcasecmp(w, "s\"")) { upto('"', s, sizeof s); compile_str(s); return 1; }
    if (!strcmp(w, "[")) { state = 0; return 1; }
    if (!strcasecmp(w, "exit")) { comma(P_EXIT); return 1; }
    return 0;
}

// words that read the rest of the line, or define things; 1 if w was one
int special(char *w)
{
    char s[160], *n;
    int a;
    if (!strcmp(w, "(")) { upto(')', s, sizeof s); return 1; }
    if (!strcmp(w, "\\")) { in_pos = in_len; return 1; }
    if (state) return immediate(w);
    if (!strcmp(w, ":")) {
        n = word();
        if (!n) fail(": needs a name", 0);
        colon_start = here_;
        here_ = (here_ + 3) & ~3;
        latest = add_word(n, K_COLON, here_ / 4);
        dict[latest].hidden = 1;            // not findable until ;  (recurse calls itself)
        state = 1;
        csp = 0;
        return 1;
    }
    if (!strcasecmp(w, "immediate")) { if (latest >= 0) dict[latest].imm = 1; return 1; }
    if (!strcmp(w, ".\"")) { upto('"', s, sizeof s); printf("%s", s); return 1; }
    if (!strcasecmp(w, ".(")) { upto(')', s, sizeof s); printf("%s", s); return 1; }
    if (!strcasecmp(w, "s\"")) {           // a string in the scratch area at the end of memory
        a = upto('"', s, sizeof s);
        memcpy(mem_b + MEMC * 4 - 256, s, a);
        push(MEMC * 4 - 256);
        push(a);
        return 1;
    }
    if (!strcmp(w, "'")) { n = word(); if (!n || (a = find(n)) < 0) fail("?", n); push(a); return 1; }
    if (!strcasecmp(w, "char")) { n = word(); if (!n) fail("char needs a letter", 0); push(n[0]); return 1; }
    if (!strcasecmp(w, "see")) { n = word(); if (n) see(n); return 1; }
    if (!strcasecmp(w, "include")) { n = word(); if (n) include_file(n); return 1; }
    if (!strcasecmp(w, "forget")) {
        n = word();
        if (!n || (a = find(n)) < NPRIM) fail("cannot forget that", n);
        if (dict[a].kind == K_COLON) here_ = dict[a].val * 4;
        else if (dict[a].kind != K_CONST) here_ = dict[a].val;
        nwords = a;
        latest = a - 1;
        return 1;
    }
    if (!strcasecmp(w, "hex")) { base = 16; return 1; }
    if (!strcasecmp(w, "decimal")) { base = 10; return 1; }
    if (!strcasecmp(w, "binary")) { base = 2; return 1; }
    if (!strcmp(w, "]")) { state = 1; return 1; }
    if (!strcasecmp(w, "help")) {
        printf("Stack: dup drop swap over rot -rot nip tuck pick roll ?dup 2dup 2drop 2swap 2over depth .s\n"
               "Maths: + - * / mod /mod */ negate abs min max 1+ 1- 2* 2/ and or xor invert lshift rshift\n"
               "Tests: = <> < > u< 0= 0< 0>  (true is -1)\n"
               "Memory: @ ! +! c@ c! , c, here allot cells cell+ fill move count variable constant create does>\n"
               "Words: : ; if else then begin until again while repeat do ?do loop +loop i j leave unloop exit recurse\n"
               "Text: . u. .r emit cr space spaces type .\" s\" ( \\ .( char [char]\n"
               "Other: ' ['] execute literal immediate see words forget include hex decimal binary base\n"
               "PicoCalc: page at-xy key key? ms beep color pixel rand millis bye\n");
        return 1;
    }
    return 0;
}

void interpret(void)
{
    char *w;
    int xt, v;
    while ((w = word()) != 0) {
        if (special(w)) { if (done) return; continue; }
        xt = find(w);
        if (xt >= 0) {
            if (state && !dict[xt].imm) {
                if (xt == P_BASE) fail("base is a variable here: use hex or decimal", 0);
                comma(xt);
            } else if (xt == P_BASE) push(-1);
            else if (dict[xt].kind == K_COLON) inner(dict[xt].val);
            else {
                run(xt);
                if (done) return;
            }
            continue;
        }
        if (number(w, &v)) {
            if (state) compile_lit(v); else push(v);
            continue;
        }
        fail("?", w);
    }
}

void do_line(char *s)
{
    snprintf(line, sizeof line, "%s", s);
    in_len = strlen(line);
    in_pos = 0;
    interpret();
}

void include_file(char *path)
{
    FILE *f = fopen(path, "r");
    char l[160];
    int n = 0;
    if (!f) fail("cannot open", path);
    while (!done && fgets(l, sizeof l, f)) {
        char *nl = strchr(l, 10), save[160];
        int p = in_pos, len = in_len;
        if (nl) *nl = 0;
        n++;
        memcpy(save, line, sizeof line);
        do_line(l);
        memcpy(line, save, sizeof line);
        in_pos = p;
        in_len = len;
    }
    fclose(f);
}

// a line typed at the keyboard, with Backspace and Up (the last line again)
int read_line(char *buf, int max)
{
    static char last[160];
    int n = 0, k;
    for (;;) {
        k = getkey();
        if (k == KEY_ENTER || k == 13) { buf[n] = 0; putchar(' '); if (n) snprintf(last, sizeof last, "%s", buf); return n; }
        if (k == KEY_BACKSPACE || k == 127) { if (n) { n--; printf("\b \b"); } continue; }
        if (k == KEY_UP && last[0]) { while (n) { n--; printf("\b \b"); } n = strlen(last); memcpy(buf, last, n); buf[n] = 0; printf("%s", buf); continue; }
        if (k == KEY_ESC && !n) { strcpy(buf, "bye"); return 3; }
        if (k == -1 || k == 0) { buf[0] = 0; return -1; }
        if (k >= 32 && k < 127 && n < max - 1) { buf[n++] = (char)k; putchar(k); }
    }
}

int main(int argc, char **argv)
{
    int i, exit_after = 0;
    char buf[160];
    mem_b = (char *)mem;
    for (i = 0; prim_names[i]; i++) add_word(prim_names[i], K_PRIM, i);
    here_ = 64;                             // 0 stays an obviously bad address
    // a few words written in Forth itself
    if (setjmp(err_jb) == 0) {
        do_line(": cell 4 ;  : true -1 ;  : false 0 ;  : bl 32 ;  : ? @ . ;  : within over - >r - r> u< ;");
        do_line(": squared dup * ;  : cubed dup dup * * ;  : 2@ dup cell+ @ swap @ ;  : 2! swap over ! cell+ ! ;");
    }
    for (i = 1; i < argc; i++) if (!strcmp(argv[i], "-x")) exit_after = 1;
    for (i = 1; i < argc; i++)
        if (argv[i][0] != '-') {
            if (setjmp(err_jb) == 0) include_file(argv[i]);
        }
    if (exit_after || done) return 0;
    printf("Forth for the PicoCalc. 'help' lists the words, 'bye' leaves.\n");
    while (!done) {
        if (setjmp(err_jb) == 0) {
            int n = read_line(buf, sizeof buf);
            if (n < 0) break;
            do_line(buf);
            if (!done) printf(state ? " compiled\n" : " ok\n");
        }
    }
    return 0;
}

// asmview - the viewer behind the asm command (asm.sh compiles, then runs it).
//   asm prog.c          compile it, then show each line with its instructions
//   asm prog.c -p       print it all instead (asm prog.c -p > prog.txt)
//   asmview prog.cbc [prog.c] [-p]   a compiled program, with its source if given
// Keys: Up/Down/PgUp/PgDn scroll, F jumps to a function, Esc quits.
// The instructions run on a stack machine: IMM 5 pushes 5, ADD pops two and
// pushes their sum, LLW -8 pushes the local variable at fp-8, JZ jumps when
// the top is 0... See compiler.md, "How it works".
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <picocalc.h>

char *op_names[] = {
    "HALT", "IMM", "IMM8", "IMM16", "LEA", "LEA32", "LDB", "LDBU", "LDH", "LDHU", "LDW", "STB", "STH", "STW",
    "ADD", "SUB", "MUL", "DIV", "MOD", "DIVU", "MODU", "AND", "OR", "XOR", "SHL", "SHR", "SAR", "NEG", "NOT", "LNOT",
    "EQ", "NE", "LT", "LE", "GT", "GE", "LTU", "LEU", "GTU", "GEU",
    "FADD", "FSUB", "FMUL", "FDIV", "FNEG", "FEQ", "FNE", "FLT", "FLE", "FGT", "FGE",
    "ITOF", "UTOF", "FTOI", "FTOU", "ITOF2", "UTOF2", "SEXT8", "ZEXT8", "SEXT16", "ZEXT16",
    "JMP", "JZ", "JNZ", "CALL", "CALLI", "ENTER", "RET", "RETV", "POP", "DUP", "SWAP", "MEMCPY", "SYS", "INC",
    "LLW", "MEMSET", "ADDI", "LGW", "LDD", "STD",
    "LADD", "LSUB", "LMUL", "LDIV", "LMOD", "LDIVU", "LMODU", "LAND", "LOR", "LXOR", "LSHL", "LSHR", "LSAR",
    "LNEG", "LCOM", "LEQ", "LNE", "LLT", "LLE", "LGT", "LGE", "LLTU", "LLEU", "LGTU", "LGEU",
    "DADD", "DSUB", "DMUL", "DDIV", "DNEG", "DEQ", "DNE", "DLT", "DLE", "DGT", "DGE",
    "I2L", "U2L", "L2I", "I2D", "U2D", "L2D", "UL2D", "F2D", "D2F", "D2I", "D2U", "D2L", "D2UL", "L2B", "D2B",
    "CVTU", "ENTERV", "VASTART", "STWP", "STBP", "STHP", "STDP",
    "JEQ", "JNE", "JLT", "JLE", "JGT", "JGE", "LLD", "LDWO", 0};

// the operands after each opcode: b = 1 byte, h = 2, i = 4 (signed), a = 4 (code address)
char *op_args(int o)
{
    switch (o) {
    case 1: case 5: case 72: case 76: case 77: case 78: case 146: return "i";
    case 2: return "b";
    case 3: case 4: case 75: case 145: return "h";
    case 61: case 62: case 63: case 64: case 139: case 140: case 141: case 142: case 143: case 144: return "a";
    case 65: return "b";
    case 66: case 133: return "bi";
    case 73: return "hb";
    case 74: return "bi";
    case 132: return "bb";
    }
    return "";
}

unsigned char *img, *code;
int csize, nlines, nfuncs, nfiles;
int *lpc, *lline;                   // line table: code address, line | file << 24
int *faddr;
char **fname, **files;
char **src;
int nsrc;
char out[64][60];                   // the view: a line of text, and its colour
int ocol[64];

int rd(unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | p[3] << 24; }

char *func_at(int a)
{
    int i;
    for (i = 0; i < nfuncs; i++) if (faddr[i] == a) return fname[i];
    return 0;
}

// one instruction as text; returns its length in bytes
int dis(int pc, char *t, int max)
{
    int o = code[pc], n = 1, k;
    char *a = o < 148 ? op_args(o) : "";
    char *nm = o < 148 ? op_names[o] : "?";
    int l = snprintf(t, max, "%5d %-7s", pc, nm ? nm : "?");
    for (k = 0; a[k]; k++) {
        int v;
        if (a[k] == 'b') { v = (signed char)code[pc + n]; n += 1; }
        else if (a[k] == 'h') { v = (short)(code[pc + n] | code[pc + n + 1] << 8); n += 2; }
        else { v = rd(code + pc + n); n += 4; }
        if (o == 73 && k == 0) { l += snprintf(t + l, max - l, " %d", v & 0x7FFF); continue; }
        if (a[k] == 'a') {
            char *f = func_at(v);
            if (f && o == 64) l += snprintf(t + l, max - l, " %s", f);
            else l += snprintf(t + l, max - l, " @%d", v);
        } else l += snprintf(t + l, max - l, " %d", v);
    }
    return n;
}

int load_cbc(char *path)
{
    FILE *f = fopen(path, "rb");
    int n, off, ftsz, lsize, i, p;
    if (!f) return 0;
    n = fsize(f);
    img = malloc(n + 1);
    if (!img) { fclose(f); return 0; }
    fread(img, 1, n, f);
    fclose(f);
    if (rd(img) != 0x31434243) { printf("asm: %s is not a CalcIDE program\n", path); return 0; }
    csize = rd(img + 8);
    nlines = rd(img + 24);
    nfuncs = rd(img + 28);
    ftsz = rd(img + 32);
    nfiles = rd(img + 36);
    lsize = rd(img + 40);
    code = img + 48;
    off = 48 + csize + rd(img + 12);
    lpc = malloc(nlines * 4 + 4);
    lline = malloc(nlines * 4 + 4);
    for (i = 0; i < nlines; i++) { lpc[i] = rd(img + off + i * 8); lline[i] = rd(img + off + i * 8 + 4); }
    off += nlines * 8;
    faddr = malloc(nfuncs * 4 + 4);
    fname = malloc(nfuncs * 4 + 4);
    for (i = 0, p = off; i < nfuncs && p < off + ftsz; i++) {
        int len = img[p + 4];
        faddr[i] = rd(img + p);
        fname[i] = malloc(len + 1);
        memcpy(fname[i], img + p + 5, len);
        fname[i][len] = 0;
        p += 5 + len;
    }
    nfuncs = i;
    off += ftsz;
    files = malloc(nfiles * 4 + 4);
    for (i = 0, p = off; i < nfiles; i++) { files[i] = (char *)img + p; p += strlen(files[i]) + 1; }
    (void)lsize;
    return 1;
}

void load_src(char *path)
{
    FILE *f = fopen(path, "r");
    char line[200];
    int cap = 256;
    src = malloc(cap * 4);
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *nl = strchr(line, 10);
        if (nl) *nl = 0;
        if (nsrc == cap) {
            char **b = malloc(cap * 2 * 4);
            memcpy(b, src, cap * 4);
            free(src);
            src = b;
            cap *= 2;
        }
        src[nsrc++] = strdup(line);
    }
    fclose(f);
}

// the whole listing is made on the fly: entry k is either a source line or an instruction
typedef struct { int pc, line; } Row;     // pc < 0: source line -pc-1... see below
Row *rows;
int nrows, rcap;

void add_row(int pc, int line)
{
    if (nrows == rcap) {
        Row *b = malloc((rcap ? rcap * 2 : 512) * sizeof(Row));
        if (rows) { memcpy(b, rows, rcap * sizeof(Row)); free(rows); }
        rows = b;
        rcap = rcap ? rcap * 2 : 512;
    }
    rows[nrows].pc = pc;
    rows[nrows].line = line;
    nrows++;
}

// walk the code in order: source lines appear where their code starts,
// and a heading where each function starts
void build(void)
{
    int pc = 0, li = 0, shown = 0, i;
    char t[60];
    while (pc < csize) {
        if (func_at(pc)) add_row(-100, -pc - 1);
        while (li < nlines && lpc[li] <= pc) {
            int ln = lline[li] & 0xFFFFFF, fi = lline[li] >> 24;
            if (fi == 0 && ln > shown && ln <= nsrc) {
                for (i = shown + 1; i <= ln; i++) add_row(-1, i);
                shown = ln;
            } else if (fi != 0 && fi < nfiles && files[fi][0] != '<') add_row(-2 - fi, ln);   // from an #include
            li++;
        }
        add_row(pc, 0);
        pc += dis(pc, t, 60);
    }
    for (i = shown + 1; i <= nsrc; i++) add_row(-1, i);
}

// row r as text and a colour
int row_text(int r, char *t, int max)
{
    Row *w = &rows[r];
    if (w->pc == -1) { snprintf(t, max, "%4d %s", w->line, w->line <= nsrc ? src[w->line - 1] : ""); return BRIGHT_WHITE; }
    if (w->pc == -100) {
        int a = -w->line - 1;
        snprintf(t, max, "     -- %s --", func_at(a));
        return BRIGHT_YELLOW;
    }
    if (w->pc <= -2) {
        int fi = -2 - w->pc;
        snprintf(t, max, "     (%s:%d)", fi < nfiles ? files[fi] : "?", w->line);
        return GRAY;
    }
    dis(w->pc, t, max);
    return BRIGHT_CYAN;
}

int main(int argc, char **argv)
{
    char t[120];
    int print = 0, i, top = 0, k, cols, scr;
    char *cbc = 0, *c = 0;
    for (i = 1; i < argc; i++) {
        int l = strlen(argv[i]);
        if (!strcmp(argv[i], "-p")) print = 1;
        else if (l > 4 && !strcmp(argv[i] + l - 4, ".cbc")) cbc = argv[i];
        else c = argv[i];
    }
    if (!cbc) { printf("usage: asm FILE.c [-p]   or   asmview FILE.cbc [FILE.c] [-p]\n"); return 1; }
    if (c) load_src(c);
    if (!load_cbc(cbc)) { printf("asm: cannot read %s\n", cbc); return 1; }
    build();
    if (print) {
        for (i = 0; i < nrows; i++) { row_text(i, t, sizeof t); printf("%s\n", t); }
        printf("%d bytes of code, %d functions\n", csize, nfuncs);
        return 0;
    }
    cols = screen_cols();
    scr = screen_rows() - 2;
    cursor(0);
    for (;;) {
        setcolor(BLACK, CYAN);
        gotoxy(0, 0);
        snprintf(t, sizeof t, " asm %s: %d bytes, %d functions", c ? c : cbc, csize, nfuncs);
        printf("%-*.*s", cols, cols, t);
        for (i = 0; i < scr; i++) {
            int c = WHITE;
            gotoxy(0, i + 1);
            t[0] = 0;
            if (top + i < nrows) c = row_text(top + i, t, sizeof t);
            setcolor(c, BLACK);
            printf("%-*.*s", cols, cols, t);
        }
        gotoxy(0, scr + 1);
        setcolor(BLACK, CYAN);
        printf("%-*.*s", cols, cols, " Up/Down PgUp/PgDn  F function  Esc");
        k = getkey();
        if (k == KEY_ESC || k == 'q') break;
        if (k == KEY_UP && top > 0) top--;
        if (k == KEY_DOWN && top < nrows - scr) top++;
        if (k == KEY_PGUP) top = top > scr ? top - scr : 0;
        if (k == KEY_PGDN) top = top + scr < nrows - scr ? top + scr : (nrows > scr ? nrows - scr : 0);
        if (k == KEY_HOME) top = 0;
        if (k == KEY_END) top = nrows > scr ? nrows - scr : 0;
        if (k == 'f' || k == 'F') {             // the next function after this screen, round and round
            for (i = 1; i <= nrows; i++) {
                int r = (top + i) % nrows;
                if (rows[r].pc == -100) { top = r; break; }
            }
        }
    }
    setcolor(WHITE, BLACK);
    cls();
    cursor(1);
    return 0;
}

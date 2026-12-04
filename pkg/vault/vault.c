// vault.c - named passwords, kept encrypted on the SD card.
//   vault                  open it: Up/Down, Enter shows one, A add, E edit,
//                          D delete, G new password, L lock, Esc quit
//   vault get NAME         print the user and password
//   vault list             the names
//   vault add NAME [USER]  add one (asks for the password; Enter makes one)
//   vault gen [LENGTH]     make a random password
//   vault lock             forget the master password now
//   vault passwd           change the master password
// The vault is /files/vault.enc, encrypted like `encrypt` does (PBKDF2,
// ChaCha20, HMAC). Once unlocked, the master password is kept in RAM for a
// few minutes (settings -> vault), so `vault get` works without asking
// again; after that, or with `vault lock`, it is forgotten. The vault
// screen also locks itself when no key is pressed for that long.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ui.h>

#define FILE_ "/files/vault.enc"
#define CFG "/bin/settings/vault.cfg"
#define MAXE 100

char ename[MAXE][32], euser[MAXE][48], epass[MAXE][64], enote[MAXE][80];
int ne, dirty;
char master[80];
int lock_min = 5, bits = 256;

void load_cfg(void)
{
    char line[80], k[16];
    int v;
    FILE *f = fopen(CFG, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "%15s %d", k, &v) == 2) {
            if (!strcmp(k, "lock") && v >= 1 && v <= 120) lock_min = v;
            if (!strcmp(k, "bits") && (v == 128 || v == 256 || v == 512)) bits = v;
        }
    fclose(f);
}

void wipe(void)
{
    memset(epass, 0, sizeof epass);
    memset(master, 0, sizeof master);
    ne = 0;
}

// a field up to a tab or newline; returns the next one
char *field(char *p, char *out, int cap)
{
    int n = 0;
    while (*p && *p != '\t' && *p != '\n') { if (n < cap - 1) out[n++] = *p; p++; }
    out[n] = 0;
    if (*p == '\t') p++;
    return p;
}

// 1 opened, 0 wrong password, -1 no vault or unreadable
int open_vault(char *pass)
{
    FILE *f = fopen(FILE_, "rb");
    int n, m;
    char *enc, *txt, *p;
    if (!f) return -1;
    n = fsize(f);
    enc = malloc(n + 1);
    txt = malloc(n + 1);
    if (!enc || !txt) { fclose(f); free(enc); free(txt); return -1; }
    fread(enc, 1, n, f);
    fclose(f);
    m = decrypt_buf(enc, n, txt, n, pass);
    free(enc);
    if (m < 0) { free(txt); return m == -2 ? 0 : -1; }
    txt[m] = 0;
    ne = 0;
    for (p = txt; *p && ne < MAXE; ) {
        p = field(p, ename[ne], 32);
        p = field(p, euser[ne], 48);
        p = field(p, epass[ne], 64);
        p = field(p, enote[ne], 80);
        while (*p && *p != '\n') p++;
        if (*p) p++;
        if (ename[ne][0]) ne++;
    }
    memset(txt, 0, m);
    free(txt);
    return 1;
}

int save_vault(void)
{
    int i, n = 0, cap = ne * 230 + 16, m;
    char *txt = malloc(cap), *enc = malloc(cap + CRYPT_OVERHEAD);
    FILE *f;
    if (!txt || !enc) { free(txt); free(enc); printf("vault: out of memory\n"); return 0; }
    txt[0] = 0;
    for (i = 0; i < ne; i++) n += sprintf(txt + n, "%s\t%s\t%s\t%s\n", ename[i], euser[i], epass[i], enote[i]);
    m = encrypt_buf(txt, n, enc, cap + CRYPT_OVERHEAD, master, bits);
    memset(txt, 0, n);
    free(txt);
    mkdir("/files");
    if (m < 0 || !(f = fopen(FILE_ ".new", "wb"))) { free(enc); printf("vault: cannot save\n"); return 0; }
    fwrite(enc, 1, m, f);
    fclose(f);
    free(enc);
    remove(FILE_);
    rename(FILE_ ".new", FILE_);
    dirty = 0;
    return 1;
}

// asks for the master password (or uses the one kept in RAM); 1 if open
int unlock(int screen)
{
    char pass[80];
    int r, tries;

    FILE *f = fopen(FILE_, "rb");
    if (!f) {                                   // a new vault
        char again[80];
        if (screen) cls();
        printf("No vault yet. Choose a master password\n(8 or more characters; it cannot be recovered).\n");
        if (getpass("New master password: ", pass, sizeof pass) < 0) return 0;
        if (strlen(pass) < 8) { printf("vault: use at least 8 characters\n"); return 0; }
        if (getpass("Again: ", again, sizeof again) < 0 || strcmp(pass, again)) { printf("vault: not the same\n"); return 0; }
        strcpy(master, pass);
        ne = 0;
        if (!save_vault()) return 0;
        secret_put(master, lock_min);
        printf("made %s\n", FILE_);
        return 1;
    }
    fclose(f);
    if (secret_get(pass, sizeof pass) && open_vault(pass) == 1) { strcpy(master, pass); secret_put(master, lock_min); return 1; }
    for (tries = 0; tries < 3; tries++) {
        if (screen) {
            cls();
            ui_title("vault - locked");
            r = ui_password("Master password:", pass, sizeof pass);
            if (r != 1) return 0;
        } else if (getpass("Master password: ", pass, sizeof pass) < 0) return 0;
        printf(screen ? "" : "unlocking...\n");
        if (screen) { ui_status("unlocking..."); refresh(); }
        r = open_vault(pass);
        if (r == 1) { strcpy(master, pass); memset(pass, 0, sizeof pass); secret_put(master, lock_min); return 1; }
        if (r < 0) { printf("vault: cannot read %s\n", FILE_); return 0; }
        if (screen) { ui_status("wrong password"); refresh(); delay(900); }
        else printf("wrong password\n");
        delay(1000 * (tries + 1));
    }
    return 0;
}

void gen(char *out, int len)
{
    char *set = "abcdefghijkmnopqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789!#%+-=?@";
    unsigned char h[32];
    int i, n = strlen(set), t = millis();
    for (i = 0; i < len && i < 63; i++) {
        int seed[3];
        seed[0] = t; seed[1] = rand() ^ millis(); seed[2] = i;
        sha256(seed, sizeof seed, h);
        out[i] = set[(h[0] * 256 + h[1]) % n];
        t = t * 31 + h[2];
    }
    out[i] = 0;
}

int ncase(char *a, char *b, int n)
{
    while (n-- > 0) {
        int x = tolower(*a++), y = tolower(*b++);
        if (x != y) return x - y;
        if (!x) return 0;
    }
    return 0;
}

int find(char *name)
{
    int i;
    for (i = 0; i < ne; i++) if (!strcasecmp(ename[i], name)) return i;
    for (i = 0; i < ne; i++) if (!ncase(ename[i], name, strlen(name))) return i;
    return -1;
}

// edit entry i (or a new one when i == ne); 1 if changed, UI_TIMEOUT if idle
int edit(int i)
{
    char n[32], u[48], p[64], o[80];
    int r;
    if (i == ne && ne == MAXE) { ui_message("vault", "The vault is full."); return 0; }
    strcpy(n, i < ne ? ename[i] : "");
    strcpy(u, i < ne ? euser[i] : "");
    strcpy(p, i < ne ? epass[i] : "");
    strcpy(o, i < ne ? enote[i] : "");
    if ((r = ui_input("Name:", n, sizeof n)) != 1 || !n[0]) return r == UI_TIMEOUT ? r : 0;
    if ((r = ui_input("User:", u, sizeof u)) != 1) return r == UI_TIMEOUT ? r : 0;
    if (!p[0]) gen(p, 16);
    if ((r = ui_input("Password:", p, sizeof p)) != 1) return r == UI_TIMEOUT ? r : 0;
    if ((r = ui_input("Note:", o, sizeof o)) != 1) return r == UI_TIMEOUT ? r : 0;
    if (strchr(n, '\t') || strchr(u, '\t') || strchr(p, '\t') || strchr(o, '\t')) return 0;
    strcpy(ename[i], n); strcpy(euser[i], u); strcpy(epass[i], p); strcpy(enote[i], o);
    if (i == ne) ne++;
    dirty = 1;
    return 1;
}

// one entry; returns UI_TIMEOUT if it locked
int show(int i)
{
    int k, shown = 0, y;
    for (;;) {
        cls();
        ui_title(ename[i]);
        y = 2;
        gotoxy(1, y++); textcolor(GRAY); printf("User      "); textcolor(WHITE); printf("%s", euser[i]);
        gotoxy(1, y++); textcolor(GRAY); printf("Password  "); textcolor(BRIGHT_YELLOW);
        if (shown) printf("%s", epass[i]); else printf("%.*s", (int)strlen(epass[i]), "********************************************************");
        textcolor(WHITE);
        if (enote[i][0]) { gotoxy(1, y + 1); textcolor(GRAY); printf("Note"); textcolor(WHITE); ui_wrap(1, y + 2, screen_cols() - 3, 6, enote[i]); }
        ui_status(shown ? "S hide  E edit  Esc back" : "S show  E edit  Esc back");
        refresh();
        k = ui_getkey();
        if (k == UI_TIMEOUT) return UI_TIMEOUT;
        if (k == KEY_ESC || k == KEY_BACKSPACE) return 0;
        if (k == 's' || k == 'S' || k == ' ') shown = !shown;
        if (k == 'e' || k == 'E') { k = edit(i); if (k == UI_TIMEOUT) return k; }
    }
}

int screen(void)
{
    char *names[MAXE], t[60];
    int sel = 0, k, i;
    ui_idle_ms = lock_min * 60000;
    for (;;) {
        for (i = 0; i < ne; i++) names[i] = ename[i];
        sprintf(t, "vault - %d entr%s%s", ne, ne == 1 ? "y" : "ies", dirty ? " *" : "");
        ui_hint = "Enter show A add E edit D del G gen L lock";
        k = ui_list(t, names, ne, sel, "aedgl");
        if (k == UI_TIMEOUT || (k != -1 && (ui_key == 'l' || ui_key == 'L'))) {   // lock
            if (dirty) save_vault();
            wipe();
            secret_put("", 0);
            ui_idle_ms = 0;
            if (!unlock(1)) { cls(); printf("vault locked\n"); return 0; }
            ui_idle_ms = lock_min * 60000;
            continue;
        }
        if (k == -1) break;
        if (k >= 0) sel = k;
        if (ui_key == 'a' || ui_key == 'A') { if (edit(ne) == 1) sel = ne - 1; }
        else if (k >= 0 && (ui_key == 'e' || ui_key == 'E')) edit(k);
        else if (k >= 0 && (ui_key == 'd' || ui_key == 'D')) {
            sprintf(t, "Delete %.30s?", ename[k]);
            if (ui_confirm(t)) {
                memset(epass[k], 0, 64);
                for (i = k; i < ne - 1; i++) {
                    strcpy(ename[i], ename[i + 1]); strcpy(euser[i], euser[i + 1]);
                    strcpy(epass[i], epass[i + 1]); strcpy(enote[i], enote[i + 1]);
                }
                ne--;
                dirty = 1;
                if (sel >= ne) sel = ne ? ne - 1 : 0;
            }
        } else if (ui_key == 'g' || ui_key == 'G') {
            char p[64];
            gen(p, 20);
            sprintf(t, "A new password: %s", p);
            ui_message("vault", t);
        } else if (k >= 0) {
            if (show(k) == UI_TIMEOUT) { ui_key = 'l'; continue; }
        }
        if (dirty) { ui_status("saving..."); refresh(); save_vault(); }
    }
    if (dirty) save_vault();
    wipe();
    cls();
    return 0;
}

int main(int argc, char **argv)
{
    int i;
    char p[64], again[80];
    load_cfg();
    srand(millis());
    if (argc >= 2 && !strcmp(argv[1], "gen")) {
        gen(p, argc >= 3 ? atoi(argv[2]) : 16);
        printf("%s\n", p);
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "lock")) { secret_put("", 0); printf("vault locked\n"); return 0; }
    if (argc < 2) return unlock(1) ? screen() : 1;
    if (!unlock(0)) return 1;
    if (!strcmp(argv[1], "list")) {
        for (i = 0; i < ne; i++) printf("%-20s %s\n", ename[i], euser[i]);
        if (!ne) printf("the vault is empty (vault add NAME)\n");
    } else if (!strcmp(argv[1], "get") && argc >= 3) {
        i = find(argv[2]);
        if (i < 0) { printf("vault: no entry called %s\n", argv[2]); wipe(); return 1; }
        printf("%s\nuser:     %s\npassword: %s\n", ename[i], euser[i], epass[i]);
        if (enote[i][0]) printf("note:     %s\n", enote[i]);
    } else if (!strcmp(argv[1], "add") && argc >= 3) {
        if (ne == MAXE) { printf("vault: full\n"); wipe(); return 1; }
        if (find(argv[2]) >= 0 && !strcasecmp(ename[find(argv[2])], argv[2])) { printf("vault: %s is there already\n", argv[2]); wipe(); return 1; }
        strncpy(ename[ne], argv[2], 31);
        strncpy(euser[ne], argc >= 4 ? argv[3] : "", 47);
        if (getpass("Password (Enter makes one): ", epass[ne], 64) < 0) { wipe(); return 1; }
        if (!epass[ne][0]) { gen(epass[ne], 16); printf("made: %s\n", epass[ne]); }
        enote[ne][0] = 0;
        ne++;
        if (save_vault()) printf("added %s\n", argv[2]);
    } else if (!strcmp(argv[1], "passwd")) {
        if (getpass("New master password: ", p, sizeof p) < 0 || strlen(p) < 8) { printf("vault: use at least 8 characters\n"); wipe(); return 1; }
        if (getpass("Again: ", again, sizeof again) < 0 || strcmp(p, again)) { printf("vault: not the same\n"); wipe(); return 1; }
        strcpy(master, p);
        if (save_vault()) { secret_put(master, lock_min); printf("master password changed\n"); }
    } else {
        printf("usage: vault | vault get NAME | vault list | vault add NAME [USER]\n       vault gen [LEN] | vault lock | vault passwd\n");
    }
    wipe();
    return 0;
}

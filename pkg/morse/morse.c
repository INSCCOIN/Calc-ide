// morse - hear text as Morse code, or practise reading it by ear.
//
//   morse                  the menu: send text, practise, the alphabet
//   morse TEXT...          play TEXT and show its dots and dashes
//   morse -d ".- -... / -.-."   decode dots and dashes (/ between words)
//   morse -s TEXT          show it without the sound
//
// Speed and pitch are in the settings app (Package: morse).
#include <picocalc.h>
#define CFG "/bin/settings/morse.cfg"

char *letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,?/=+-@:'!()\"";
char *codes[50] = {
    ".-", "-...", "-.-.", "-..", ".", "..-.", "--.", "....", "..", ".---", "-.-", ".-..", "--",
    "-.", "---", ".--.", "--.-", ".-.", "...", "-", "..-", "...-", ".--", "-..-", "-.--", "--..",
    "-----", ".----", "..---", "...--", "....-", ".....", "-....", "--...", "---..", "----.",
    ".-.-.-", "--..--", "..--..", "-..-.", "-...-", ".-.-.", "-....-", ".--.-.", "---...", ".----.",
    "-.-.--", "-.--.", "-.--.-", ".-..-."
};
// a learning order: the easy-to-hear letters first (Koch)
char *koch = "KMURESNAPTLWI.JZ=FOY,VG5/Q9H38B?427C1D60X";
char *words[40] = {
    "THE", "AND", "CQ", "SOS", "TEST", "NAME", "RIG", "ANT", "WX", "HELLO", "PICO", "CALC", "CODE",
    "RADIO", "MORSE", "KEY", "TIME", "NEWS", "SEND", "COPY", "WORK", "HOME", "RAIN", "SUN", "TREE",
    "FISH", "BIRD", "STAR", "MOON", "BOAT", "ROAD", "MAP", "DOG", "CAT", "RED", "BLUE", "GOLD", "IRON",
    "SALT", "WIND"
};
int wpm = 15, fwpm = 10, hz = 650, silent;
int stop;           // a key was pressed while playing

void load(void)
{
    char line[60], k[16];
    int v;
    FILE *f = fopen(CFG, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "%15s %d", k, &v) == 2) {
            if (!strcmp(k, "wpm") && v >= 5 && v <= 40) wpm = v;
            else if (!strcmp(k, "fwpm") && v >= 3 && v <= 40) fwpm = v;
            else if (!strcmp(k, "hz") && v >= 300 && v <= 1200) hz = v;
        }
    fclose(f);
    if (fwpm > wpm) fwpm = wpm;
}

char *code_of(int c)
{
    char *p;
    c = toupper(c);
    p = strchr(letters, c);
    if (!c || !p) return 0;
    return codes[p - letters];
}

int dit(void) { return 1200 / wpm; }
// Farnsworth: the gaps between letters and words use the slower speed
int gap(void) { return 1200 / fwpm; }

void wait(int ms)
{
    int end = millis() + ms;
    if (silent) return;
    while (millis() - end < 0) {
        if (kbhit()) { stop = 1; return; }
        delay(5);
    }
}

void play_char(int c, int show)
{
    char *s = code_of(c);
    if (c == ' ') { if (show) printf(" / "); wait(gap() * 4); return; }
    if (!s) return;
    for (; *s && !stop; s++) {
        if (show) { putchar(*s); refresh(); }
        if (!silent) beep(hz, *s == '.' ? dit() : dit() * 3);
        wait(dit());
    }
    if (show) putchar(' ');
    wait(gap() * 2);
}

void play(char *t, int show)
{
    stop = 0;
    for (; *t && !stop; t++) play_char(*t, show);
    if (show) printf("\n");
}

int decode(char *s)
{
    char sym[10];
    int i, n;
    while (*s) {
        while (*s == ' ') s++;
        if (*s == '/' || *s == '|') { putchar(' '); s++; continue; }
        n = 0;
        while (*s == '.' || *s == '-' || *s == '_') { if (n < 9) sym[n++] = *s == '_' ? '-' : *s; s++; }
        sym[n] = 0;
        if (!n) { if (*s) s++; continue; }
        for (i = 0; i < 50 && strcmp(codes[i], sym); i++) ;
        putchar(i < 50 ? letters[i] : '?');
    }
    printf("\n");
    return 0;
}

void table(void)
{
    int i;
    cls();
    for (i = 0; i < 50; i++) {
        printf("%c %-7s", letters[i], codes[i]);
        if (i % 4 == 3) printf("\n");
    }
    printf("\n\npress a key");
    getkey();
}

void readline(char *buf, int max)
{
    int n = 0, k;
    while (1) {
        k = getkey();
        if (k == KEY_ENTER || k < 0) break;
        if (k == KEY_ESC) { n = 0; buf[0] = 27; buf[1] = 0; printf("\n"); return; }
        if (k == KEY_BACKSPACE) { if (n) { n--; printf("\b \b"); } continue; }
        if (k >= 32 && k < 127 && n < max - 1) { buf[n++] = toupper(k); putchar(toupper(k)); }
    }
    buf[n] = 0;
    printf("\n");
}

// practise: it plays something, you type what you heard
void practise(int mode)
{
    char want[16], got[16];
    int right = 0, tries = 0, n, i, level = 2;
    char *set;
    cls();
    printf("Practise %s. Type what you hear, then Enter.\n", mode ? "words" : "letters");
    printf("Enter on its own plays it again. Esc stops.\n\n");
    while (1) {
        if (mode) strcpy(want, words[rand() % 40]);
        else {
            // letters from the first few of the learning order; more as you get them right
            n = 2 + rand() % 3;
            for (i = 0; i < n; i++) want[i] = koch[rand() % level];
            want[n] = 0;
        }
        while (1) {
            delay(300);
            play(want, 0);
            printf("? ");
            readline(got, 16);
            if (got[0] != 0) break;
        }
        if (got[0] == 27) break;
        tries++;
        if (!strcmp(got, want)) {
            right++;
            textcolor(BRIGHT_GREEN); printf("  right!");
            if (!mode && level < strlen(koch) && right % 3 == 0) { level++; printf("  new letter: %c", koch[level - 1]); }
        } else {
            textcolor(BRIGHT_RED); printf("  it was %s", want);
            for (i = 0; want[i]; i++) printf("  %s", code_of(want[i]));
        }
        textcolor(WHITE);
        printf("   (%d of %d)\n", right, tries);
    }
    printf("\n%d right out of %d. Press a key.", right, tries);
    getkey();
}

void send_text(void)
{
    char t[80];
    cls();
    printf("Type text and press Enter to hear it. Esc goes back.\n\n");
    while (1) {
        printf("> ");
        readline(t, 80);
        if (t[0] == 27) return;
        if (t[0]) play(t, 1);
    }
}

int main(int argc, char **argv)
{
    int i, k;
    char t[200];
    load();
    srand(millis());
    if (argc > 1) {
        if (!strcmp(argv[1], "-d")) {
            t[0] = 0;
            for (i = 2; i < argc; i++) { strncat(t, argv[i], 190 - strlen(t)); strcat(t, " "); }
            return decode(t);
        }
        i = 1;
        if (!strcmp(argv[1], "-s")) { silent = 1; i = 2; }
        t[0] = 0;
        for (; i < argc; i++) { strncat(t, argv[i], 190 - strlen(t)); if (i < argc - 1) strcat(t, " "); }
        play(t, 1);
        return 0;
    }
    while (1) {
        cls();
        textcolor(BRIGHT_CYAN);
        printf("Morse code  -  %d wpm, letters at %d wpm, %d Hz\n\n", wpm, fwpm, hz);
        textcolor(WHITE);
        printf("  1  type text and hear it\n");
        printf("  2  practise letters (a new one each time you get 3 right)\n");
        printf("  3  practise words\n");
        printf("  4  the alphabet\n");
        printf("  +/-  faster / slower\n");
        printf("  Esc  quit\n");
        k = getkey();
        if (k == '1') send_text();
        else if (k == '2') practise(0);
        else if (k == '3') practise(1);
        else if (k == '4') table();
        else if (k == '+' && wpm < 40) wpm++;
        else if (k == '-' && wpm > 5) { wpm--; if (fwpm > wpm) fwpm = wpm; }
        else if (k == KEY_ESC || k < 0) break;
    }
    cls();
    return 0;
}

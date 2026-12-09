// play - tunes, .song files and .wav files through the speaker.
//
//   play T140 C4 E4 G4/2 R C5/2 | K/4 SN/4 K/4 SN/4   notes (| splits channels)
//   play FILE.song                                    a song (pkg install songs)
//   play FILE.wav                                     PCM audio
//   play FILE.song -o OUT.wav                         render to a file
#include <stdio.h>
#include <string.h>
#include <picocalc.h>

char buf[400];

int ends(char *s, char *suf)
{
    int a = strlen(s), b = strlen(suf);
    return a > b && !strcasecmp(s + a - b, suf);
}

int main(int argc, char **argv)
{
    int i, n = argc, r;
    char *out = 0;
    if (argc < 2) {
        printf("usage: play NOTES | play FILE.song | play FILE.wav [-o OUT.wav]\n");
        printf("  e.g. play T140 C4 E4 G4/2 R C5/2 | K/4 SN/4 K/4 SN/4\n");
        return 1;
    }
    for (i = 1; i + 1 < argc; i++)
        if (!strcmp(argv[i], "-o")) { out = argv[i + 1]; n = i; }
    buf[0] = 0;
    if (n == 2 && (ends(argv[1], ".song") || ends(argv[1], ".txt"))) {
        strcpy(buf, "@");
        strncat(buf, argv[1], sizeof buf - 2);
    } else if (n == 2 && ends(argv[1], ".wav")) {
        r = play_wav(argv[1]);
        if (r < 0) { printf("play: cannot play %s\n", argv[1]); return 1; }
        return 0;
    } else {
        for (i = 1; i < n; i++) {
            if (i > 1) strncat(buf, " ", sizeof buf - strlen(buf) - 1);
            strncat(buf, argv[i], sizeof buf - strlen(buf) - 1);
        }
    }
    if (out) {
        printf("rendering to %s...\n", out);
        r = play_to_wav(buf, out);
        if (r < 0) { printf("play: could not render it\n"); return 1; }
        printf("%s: done\n", out);
        return 0;
    }
    r = play(buf);
    if (r < 0) { printf("play: could not play that\n"); return 1; }
    return 0;
}

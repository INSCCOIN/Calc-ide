#!/usr/bin/env python3
"""0.66 on the PC build: the new malloc, the Wi-Fi reserve, the code cache,
update notes and older firmware, blit/keydown, and the game and wifitool
packages."""
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from net_test import ROOT, check, fails, free_port, run, serve  # noqa: E402

IDE = os.path.join(ROOT, "build-host", "calcide")


def env_run(sd, script, extra, timeout=60):
    env = dict(os.environ, CALCIDE_ROOT=sd, CALCIDE_BATCH="1", **extra)
    p = subprocess.run([IDE], input=script.encode(), env=env, capture_output=True, timeout=timeout)
    return p.stdout.decode("utf-8", "replace")


MALLOC_C = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
char *p[400];
int sz[400];
int main(void) {
    int i, r, bad = 0, before = heap_free();
    srand(11);
    for (r = 0; r < 4000; r++) {
        i = rand() % 400;
        if (p[i] && rand() % 3 == 0) {
            int n = 1 + rand() % 900, k, keep = n < sz[i] ? n : sz[i];
            char *q = realloc(p[i], n);
            if (!q) { bad++; continue; }
            for (k = 0; k < keep; k++) if (q[k] != (char)(i + k)) bad++;
            for (k = 0; k < n; k++) q[k] = (char)(i + k);
            p[i] = q; sz[i] = n;
        } else if (p[i]) {
            int k;
            for (k = 0; k < sz[i]; k++) if (p[i][k] != (char)(i + k)) bad++;
            free(p[i]); p[i] = 0;
        } else {
            int n = rand() % 8 == 0 ? 500 + rand() % 3000 : 1 + rand() % 64, k;
            p[i] = malloc(n); sz[i] = n;
            if (!p[i]) { bad++; continue; }
            for (k = 0; k < n; k++) p[i][k] = (char)(i + k);
        }
    }
    for (i = 0; i < 400; i++) free(p[i]);
    printf("malloc: %d bad, heap back %s\n", bad, heap_free() == before ? "whole" : "NOT whole");
    {
        char *a = malloc(1000), *b = malloc(1000), *c = malloc(1000);
        free(a); free(c); free(b);              /* merges both ways */
        a = malloc(2900);
        printf("merged: %s\n", a ? "yes" : "no");
        free(a);
        printf("big: %s\n", malloc(1 << 30) ? "yes" : "no");
        a = malloc(10);
        free(a);
        free(a);
    }
    return 0;
}
"""

NET_C = r"""
#include <stdio.h>
int main(int argc, char **argv) {
    if (argc > 5) ping("127.0.0.1");     /* never runs: only there to make it a network program */
    printf("net program\n");
    return 0;
}
"""

PLAIN_C = r"""
#include <stdio.h>
int main(void) { printf("plain program\n"); return 0; }
"""

BLIT_C = r"""
#include <stdio.h>
#include <picocalc.h>
unsigned short px[4] = {0xF800, 0x07E0, 0x001F, 0xFFFF};
unsigned char ix[2] = {1, 2};
unsigned short pal[3] = {0, 0x1234, 0xABCD};
int main(void) {
    int t0 = millis(), held = 0;
    blit(10, 20, 2, 2, px);
    blit8(100, 100, 2, 1, ix, pal, 3);
    blit(319, 319, 2, 2, px);              /* clipped: only its first pixel shows */
    while (millis() - t0 < 2000) { if (keydown('x')) { held = 1; break; } delay(10); }
    printf("keydown: %s\n", held ? "held" : "not seen");
    return 0;
}
"""


def pixel(fb, x, y):
    i = (y * 320 + x) * 2
    return fb[i] | fb[i + 1] << 8


def test_memory(work):
    sd = os.path.join(work, "sd-mem")
    os.makedirs(sd)
    open(os.path.join(sd, "m.c"), "w").write(MALLOC_C)
    out = run(sd, "cc m.c\nrun m.cbc\n")
    check("malloc: random malloc/realloc/free keeps every byte", "malloc: 0 bad, heap back whole" in out, out[-600:])
    check("malloc: free merges with both neighbours", "merged: yes" in out and "big: no" in out, out[-600:])
    check("malloc: a double free is caught", "already freed" in out, out[-600:])

    open(os.path.join(sd, "net.c"), "w").write(NET_C)
    open(os.path.join(sd, "plain.c"), "w").write(PLAIN_C)
    w = {"CALCIDE_WIFI_RESERVE": "1"}
    out = env_run(sd, "set show_stats on\ncc net.c\ncc plain.c\nrun plain.cbc\nwifi off\nrun plain.cbc\nrun net.cbc\n"
                      "set wifi_off_reserve_kb 40\nrun plain.cbc\nmem\nset wifi_reserve_kb 120\nwifi join x y\nrun plain.cbc\n", w)
    blocks = out.split("plain program")
    check("reserve: 96 KB while Wi-Fi is on", "reserve 96 KB" in blocks[1].split("\n")[1], out[-1500:])
    check("reserve: 16 KB with Wi-Fi off", "reserve 16 KB" in blocks[2].split("\n")[1], out[-1500:])
    check("reserve: a network program keeps 96 KB", "reserve 96 KB" in out.split("net program")[1].split("\n")[1], out[-1500:])
    check("reserve: the settings change it", "reserve 40 KB" in blocks[3].split("\n")[1] and "reserve         40 KB" in out
          and "reserve 120 KB" in blocks[4].split("\n")[1], out[-1500:])
    out = run(sd, "settings system\n")
    run(sd, "set wifi_reserve_kb 96\nset wifi_off_reserve_kb 16\n")

    cc = os.path.join(work, "cc.bin")
    out = env_run(sd, "set show_stats on\nrun plain.cbc\nrun plain.cbc\nmem\n", {"CALCIDE_CC": cc})
    check("code cache: programs run from flash", out.count("code in flash") == 2 and "1 program" in out, out[-900:])
    open(os.path.join(sd, "plain.c"), "w").write(PLAIN_C.replace("plain program", "plain program 2"))
    out = env_run(sd, "cc plain.c\nrun plain.cbc\nrun net.cbc\nmem\n", {"CALCIDE_CC": cc})
    check("code cache: a changed program is stored again", "plain program 2" in out and "3 programs" in out, out[-900:])
    data = bytearray(open(cc, "rb").read())
    i = data.find(b"plain program 2")
    data[i] ^= 0xFF                                  # damage the stored copy
    open(cc, "wb").write(bytes(data))
    out = env_run(sd, "run plain.cbc\nmem cache clear\nmem\n", {"CALCIDE_CC": cc})
    check("code cache: a damaged copy is not used", "plain program 2" in out and "code cache cleared" in out
          and "0 programs" in out, out[-900:])
    out = env_run(sd, "set code_cache_kb 0\n", {})
    out = env_run(sd, "set show_stats on\nrun plain.cbc\nmem\n", {"CALCIDE_CC": cc})
    check("code cache: off with code_cache_kb 0", "code in flash" not in out and "code cache    off" in out, out[-600:])
    run(sd, "set code_cache_kb 256\n")
    out = run(sd, "help mem\n")

    open(os.path.join(sd, "blit.c"), "w").write(BLIT_C)
    fbp = os.path.join(work, "fb.raw")
    out = env_run(sd, "cc blit.c\nrun blit.cbc\nx", {"CALCIDE_FB": fbp, "CALCIDE_EOF_WAIT": "2500"})
    fb = open(fbp, "rb").read()
    check("blit: RGB565 pixels", [pixel(fb, 10, 20), pixel(fb, 11, 20), pixel(fb, 10, 21), pixel(fb, 11, 21)]
          == [0xF800, 0x07E0, 0x001F, 0xFFFF] and pixel(fb, 319, 319) == 0xF800, out[-300:])
    check("blit8: palette and scale", pixel(fb, 100, 100) == 0x1234 and pixel(fb, 102, 102) == 0x1234
          and pixel(fb, 103, 100) == 0xABCD and pixel(fb, 105, 102) == 0xABCD and pixel(fb, 106, 100) != 0xABCD, out[-300:])
    check("keydown: a held key", "keydown: held" in out, out[-300:])


def test_update(work):
    sd = os.path.join(work, "sd-upd")
    os.makedirs(sd)
    www = os.path.join(work, "www-upd")
    os.makedirs(www)
    fw = b"\0" * 3000 + b"CALCIDE-FW-ID:v=9.1;b=pc;" + b"\0" * 2000
    open(os.path.join(www, "calcide-9.1-pc.bin"), "wb").write(fw)
    import hashlib
    open(os.path.join(www, "latest.txt"), "w").write(
        "version 9.1\nnotes one line for older firmware\nnote - first new thing\nnote - second new thing\nnote\nnote Settings stay.\n"
        "file pc calcide-9.1-pc.bin %d %s\n" % (len(fw), hashlib.sha256(fw).hexdigest()))
    port = free_port()
    serve(www, port)
    base = "net set update_url http://127.0.0.1:%d\n" % port
    out = run(sd, base + "update check\nupdate notes\nupdate\nn\n")
    check("update check: says there are notes", "CalcIDE 9.1 is available" in out and "update notes" in out, out[-1200:])
    check("update notes: every note line", out.count("- first new thing") == 2 and "- second new thing" in out
          and "Settings stay." in out and "What's new in CalcIDE 9.1" in out, out[-1200:])
    check("update: the notes come before the question", out.rfind("Settings stay.") < out.rfind("Download it?"), out[-800:])

    open(os.path.join(sd, "old.bin"), "wb").write(b"\0" * 5000 + b"CALCIDE-FW-ID:v=0.60;b=pc;" + b"\0" * 9000)
    open(os.path.join(sd, "plain.bin"), "wb").write(b"\0" * 3000)
    open(os.path.join(sd, "same.bin"), "wb").write(b"\0" * 4090 + b"CALCIDE-FW-ID:v=1.1;b=pc;" + b"\0" * 100)
    fwout = os.path.join(work, "fw-out.bin")
    out = env_run(sd, "update file old.bin -y\nn\nupdate file plain.bin\nn\nupdate file same.bin\nn\n", {})
    check("update file: an older version asks first, even with -y", "0.60 is OLDER than this firmware (1.1)" in out
          and "Go back to the older version?" in out and out.count("Not installed.") >= 2, out[-1500:])
    check("update file: no version tag asks first", "does not say its version" in out, out[-1500:])
    check("update file: the same version asks first", "That is the version you have." in out and "Install it again?" in out, out[-1500:])
    out = env_run(sd, "update file old.bin\nyyy", {"CALCIDE_FW_OUT": fwout})
    check("update file: going back after saying yes", "firmware installed to" in out and open(fwout, "rb").read()[5000:5014] == b"CALCIDE-FW-ID:", out[-800:])
    os.remove(fwout)
    out = env_run(sd, "update file old.bin --older -y\n", {"CALCIDE_FW_OUT": fwout})
    check("update file --older -y: no questions", "firmware installed to" in out and "?" not in out.split("old.bin")[-1].split("[firmware")[0], out[-800:])
    out = run(sd, "version\n")
    check("version: 1.1", "CalcIDE 1.1" in out, out[-300:])


def test_packages(work):
    www = os.path.join(work, "www-066")
    shutil.copytree(os.path.join(ROOT, "pkg"), os.path.join(www, "pkg"))
    port = free_port()
    serve(www, port)
    sd = os.path.join(work, "sd-066")
    os.makedirs(sd)
    out = run(sd, "net set pkg_repo http://127.0.0.1:%d/pkg\npkg install game\npkg install wifitool\n" % port, timeout=120)
    check("pkg: game and wifitool install", os.path.exists(os.path.join(sd, "include", "game.h"))
          and os.path.exists(os.path.join(sd, "bin", "pkg", "game", "game.cbc")) and os.path.exists(os.path.join(sd, "bin", "pkg", "wifitool", "wifitool.cbc")), out[-800:])
    fbp = os.path.join(work, "fb-game.raw")
    out = env_run(sd, "game --demo 45\n", {"CALCIDE_FB": fbp, "CALCIDE_EOF_WAIT": "6000"}, timeout=60)
    check("game: Starfall runs (demo)", "demo: 45 frames" in out, out[-500:])
    fb = open(fbp, "rb").read()
    lit = sum(1 for i in range(0, len(fb), 2) if fb[i] | fb[i + 1])
    check("game: something was drawn", lit > 300, str(lit))
    open(os.path.join(sd, "g.c"), "w").write(
        "#include <game.h>\nchar *a[] = {\"F.\", \".F\"};\nint main(void) {\n    Sprite s;\n    Tilemap m;\n"
        "    Sprite t[2];\n    g_init(40, 40, 4);\n    s = g_sprite_make(a, 2);\n    t[1] = s;\n    m = g_map_make(4, 4, t, 2, 2);\n"
        "    g_map_set(&m, 1, 1, 1);\n    g_clear(G_BLUE);\n    g_map_draw(&m, 0, 0);\n    g_sprite(&s, 10, 10, G_FLIPX);\n"
        "    g_text(20, 30, \"HI\", G_YELLOW);\n    g_show();\n"
        "    printf(\"%d %d %d %d %d %d %d\\n\", g_get(2, 2), g_get(3, 2), g_get(11, 10), g_get(10, 10), g_map_at(&m, 3, 3),"
        " g_hit(0, 0, 4, 4, 3, 3, 4, 4), g_get(20, 30));\n    return 0;\n}\n")
    out = run(sd, "cc g.c\nrun g.cbc\n")
    check("game.h: sprites, flips, tile maps, text, hits", "15 0 15 1 1 1 14" in out, out[-600:])

    out = run(sd, "wifitool status\nwifitool scan\nwifitool dns localhost\nwifitool nonsense\n")
    check("wifitool: status", "network   (PC network)" in out and "signal    -40 dBm, excellent" in out
          and "address   127.0.0.1" in out, out[-1500:])
    check("wifitool: scan with channels", "3 networks" in out and "<- joined" in out and "CoffeeShop" in out
          and "least crowded of 1/6/11:" in out, out[-1500:])
    check("wifitool: dns", "localhost = 127.0.0.1" in out and "usage: wifitool" in out, out[-1500:])
    out = env_run(sd, "wifitool log /sig.txt 2 1\n", {"CALCIDE_EOF_WAIT": "4000"})
    log = open(os.path.join(sd, "sig.txt")).read() if os.path.exists(os.path.join(sd, "sig.txt")) else ""
    check("wifitool: signal log", log.count("-40 dBm") >= 2 and "readings: min -40" in out, log + out[-400:])
    out = run(sd, "wifi off\nwifitool status\n")
    check("wifitool: not joined", "Wi-Fi: not joined" in out, out[-400:])


def main():
    work = tempfile.mkdtemp(prefix="calcide-066-")
    try:
        test_memory(work)
        test_update(work)
        test_packages(work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    if fails:
        print("FAILED:", ", ".join(fails))
        sys.exit(1)


if __name__ == "__main__":
    main()

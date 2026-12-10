#!/usr/bin/env python3
"""1.1 on the PC build: wifi status clocks, the new pkg commands, sysinfo(),
and the gfx, gfx3d and calcfetch packages."""
import os
import shutil
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from net_test import ROOT, check, fails  # noqa: E402

IDE = os.path.join(ROOT, "build-host", "calcide")


def env_run(sd, script, extra=None, timeout=120):
    env = dict(os.environ, CALCIDE_ROOT=sd, CALCIDE_BATCH="1", **(extra or {}))
    p = subprocess.run([IDE], input=script.encode(), env=env, capture_output=True, timeout=timeout)
    return p.stdout.decode("utf-8", "replace").replace("\r", "")


def card(work, name, pkgs):
    sd = os.path.join(work, name)
    for p in pkgs:
        shutil.copytree(os.path.join(ROOT, "pkg", p), os.path.join(sd, "packages", p))
    return sd


GFX_C = r"""
#include <gfx.h>
int main(void) {
    int xs[4] = {10, 50, 50, 10}, ys[4] = {10, 10, 50, 50};
    g_init(160, 160, 2);
    g_disc(80, 80, 10, 4);
    g_fill_poly(xs, ys, 4, 9);
    g_box(140, 0, 20, 20, 1); g_flood(150, 10, 13);
    g_clip(0, 0, 5, 5); g_disc(5, 5, 20, 12); g_noclip();
    g_fill_tri(100, 100, 150, 110, 120, 150, 8);
    g_fill_round_rect(60, 5, 40, 20, 5, 10);
    g_thick_line(0, 159, 159, 100, 4, 11);
    g_fill_ellipse(30, 120, 20, 10, 6);
    g_big_text(70, 60, "OK", 15, 3);
    g_printf(2, 150, 15, "N %d", 42);
    printf("disc %d poly %d flood %d clip %d %d tri %d rgb %d\n", g_get(80, 80), g_get(30, 30), g_get(150, 10),
           g_get(4, 4), g_get(6, 6), g_get(125, 115), g_rgb(255, 0, 0));
    g_show();
    return 0;
}
"""

D3_C = r"""
#include <gfx3d.h>
int main(void) {
    Mesh *fl, *cube, *ball, *obj;
    FILE *f = fopen("/tri.obj", "w");
    fprintf(f, "v -1 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nf 1 2 3\nf 1/1 3/1 4/1\n");
    fclose(f);
    d3_init(160, 160, 2);
    fl = d3_plane(8, 8, D3_WHITE, D3_BLUE);
    cube = d3_cube(1, D3_RED);
    ball = d3_sphere(0.7f, 8, 12, D3_YELLOW);
    obj = d3_load_obj("/tri.obj", D3_GREEN);
    d3_look_at(0, 1.5f, -5, 0, 0, 0);
    d3_clear(0);
    d3_draw(fl, 0, -1, 0, 0, 0, 0, 1);
    d3_draw(ball, 0, 0, 0, 0, 0, 0, 1);
    d3_draw(cube, 0, 0, 3, 0, 0, 0, 1);       /* behind the ball */
    printf("obj %d %d\n", obj->nv, obj->nf);
    printf("tris %d centre %d\n", d3_tris, g_get(80, 80) >= 128 + 3 * 16 && g_get(80, 80) < 128 + 4 * 16);
    printf("floor %d\n", g_get(80, 150) >= 128 + 2 * 16);
    d3_show();
    return 0;
}
"""

SYSINFO_C = r"""
#include <stdio.h>
int main(void) {
    char b[40];
    sysinfo("version", b, 40); printf("version=%s\n", b);
    sysinfo("chip", b, 40); printf("chip=%s\n", b);
    printf("ram=%d\n", sysinfo("ram_total", b, 40) > 0);
    printf("bad=%d\n", sysinfo("nope", b, 40));
    return 0;
}
"""


def main():
    work = tempfile.mkdtemp(prefix="calcide-v11-")
    try:
        sd = card(work, "sd-pkg", ["snake", "game"])
        out = env_run(sd, "wifi status\nsnake\npkg install snak\npkg install snake\npkg files snake\npkg outdated\n"
                          "pkg info game\npkg new hello\npkg check hello\npkg install /hello\nhello\npkg\n")
        check("wifi status: shows the CPU clock", "clocks:   CPU 150 MHz" in out, out[-800:])
        check("unknown command: the package that brings it", "pkg install snake" in out.split("snak\n")[0], out[-1500:])
        check("pkg install: did you mean", "did you mean: snake?" in out, out[-1500:])
        check("pkg files", "/bin/pkg/snake/snake.cbc" in out, out[-1500:])
        check("pkg outdated", "everything is up to date" in out, out[-1500:])
        check("pkg new / check / install a folder", "made /hello" in out and "ready: pkg install /hello" in out
              and "Hello from hello!" in out, out[-1500:])
        check("pkg: a summary", "packages, 2 installed" in out, out[-600:])

        sd = card(work, "sd-gfx", ["game", "gfx", "gfx3d", "calcfetch"])
        open(os.path.join(sd, "g.c"), "w").write(GFX_C)
        open(os.path.join(sd, "d.c"), "w").write(D3_C)
        open(os.path.join(sd, "s.c"), "w").write(SYSINFO_C)
        out = env_run(sd, "pkg install gfx3d calcfetch\ncc /g.c\nrun /g.cbc\ncc /s.c\nrun /s.cbc\ncalcfetch\ncalcfetch -n\n")
        check("gfx3d brings gfx and game", "installing game" in out and "installing gfx " in out
              and "type 'gfx3d' to run it" in out, out[-1500:])
        check("gfx: shapes, fill, flood, clip", "disc 4 poly 9 flood 13 clip 12 0 tri 8 rgb 224" in out, out[-800:])
        check("sysinfo", "version=1.1" in out and "chip=host" in out and "ram=1" in out and "bad=-1" in out, out[-800:])
        check("calcfetch", "calc@picocalc" in out and "OS: CalcIDE 1.1" in out and "Memory:" in out, out[-1500:])
        fb = os.path.join(work, "fb.raw")
        out = env_run(sd, "cc /d.c\nrun /d.cbc\n", {"CALCIDE_FB": fb})
        check("gfx3d: an .obj file", "obj 4 2" in out, out[-800:])
        check("gfx3d: depth (the ball hides the cube), lit floor", "centre 1" in out and "floor 1" in out
              and "tris " in out and "tris 0" not in out, out[-800:])
        if os.path.exists(fb):
            px = struct.unpack("<%dH" % (320 * 320), open(fb, "rb").read())
            check("gfx3d: drew on the screen", len(set(px)) > 8, "%d colours" % len(set(px)))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("v11: %d failed" % len(fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())

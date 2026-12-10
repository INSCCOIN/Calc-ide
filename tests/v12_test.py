#!/usr/bin/env python3
"""1.2 on the PC build: prompt codes, packages that run at power-on,
pkg autoremove / publish / needs-fw, the fill_tri8 / hline8 / show8
built-ins and gfx3d's smooth shading."""
import os
import shutil
import struct
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from net_test import check, fails  # noqa: E402
from v11_test import env_run, card  # noqa: E402

DRAW_C = r"""
#include <stdio.h>
unsigned char buf[64 * 64], last[64 * 64];
unsigned short z[64 * 64], pal[256];
int main(void) {
    int dim[6] = {64, 64, 0, 0, 63, 63};
    int v[12] = {8 * 16, 8 * 16, 100, 56 * 16, 8 * 16, 100, 8 * 16, 56 * 16, 100, 0, 0, 0};
    int far_[9] = {0, 0, 50, 63 * 16, 0, 50, 0, 63 * 16, 50};
    int r, i, n1, n2, n3;
    r = fill_tri8(buf, z, dim, v, 7, 0);
    printf("tri %d %d in %d out %d\n", r >> 16, r & 65535, buf[20 * 64 + 20], buf[50 * 64 + 50]);
    fill_tri8(buf, z, dim, far_, 9, 0);          /* behind: only fills where nothing is */
    printf("depth %d %d\n", buf[20 * 64 + 20], buf[2 * 64 + 40]);
    v[9] = 0; v[10] = 15 * 256; v[11] = 0; v[2] = v[5] = v[8] = 200;
    fill_tri8(buf, z, dim, v, 128, 1);
    printf("smooth %d %d\n", buf[9 * 64 + 9] < 132, buf[9 * 64 + 50] > 136);
    dim[2] = 10; dim[4] = 20;                    /* a clip box */
    printf("hline %d", hline8(buf, dim, 0, 60, 64, 5));
    printf(" %d %d %d\n", buf[60 * 64 + 9], buf[60 * 64 + 10], buf[60 * 64 + 21]);
    printf("off %d\n", hline8(buf, dim, 30, 60, 5, 5));
    for (i = 0; i < 256; i++) pal[i] = i * 257;
    n1 = show8(0, 0, 64, 64, buf, last, pal, 1);
    n2 = show8(0, 0, 64, 64, buf, last, pal, 1);
    buf[33 * 64 + 40] = 1;
    n3 = show8(0, 0, 64, 64, buf, last, pal, 1);
    printf("show %d %d %d\n", n1 > 0, n2, n3);
    return 0;
}
"""

SMOOTH_C = r"""
#include <gfx3d.h>
int main(void) {
    Mesh *b;
    int i, flat = 0, smooth = 0, seen[256];
    d3_init(120, 120, 2);
    b = d3_sphere(1, 10, 14, D3_RED);
    d3_look_at(0, 0, -4, 0, 0, 0);
    d3_clear(0); d3_draw(b, 0, 0, 0, 0, 0, 0, 1);
    memset(seen, 0, sizeof seen);
    for (i = 0; i < 120 * 120; i++) seen[g_buf[i]] = 1;
    for (i = 128; i < 144; i++) flat += seen[i];
    d3_smooth(1);
    d3_clear(0); d3_draw(b, 0, 0, 0, 0, 0, 0, 1);
    memset(seen, 0, sizeof seen);
    for (i = 0; i < 120 * 120; i++) seen[g_buf[i]] = 1;
    for (i = 128; i < 144; i++) smooth += seen[i];
    printf("normals %d shades flat %d smooth %d\n", b->vn != 0, flat, smooth);
    d3_show();
    return 0;
}
"""


def held(sd, script, extra=None):
    """like env_run, but stdin stays open a while: programs that poll keys stop at its end"""
    import subprocess
    import time
    env = dict(os.environ, CALCIDE_ROOT=sd, CALCIDE_BATCH="1", **(extra or {}))
    p = subprocess.Popen([os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "build-host", "calcide")],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
    p.stdin.write(script.encode())
    p.stdin.flush()
    time.sleep(8)
    p.stdin.close()
    return p.communicate(timeout=60)[0].decode("utf-8", "replace").replace("\r", "")


def main():
    work = tempfile.mkdtemp(prefix="calcide-v12-")
    try:
        # the prompt, and calcfetch at power-on
        sd = card(work, "sd-boot", ["calcfetch"])
        out = env_run(sd, "pkg install calcfetch\nset prompt \"[$d $b $$]$p$g\"\necho one\n")
        check("prompt: $d $b $$", "100% $]/>echo one" in out and "[20" in out, out[-600:])
        open(os.path.join(sd, "bin", "settings", "calcfetch.cfg"), "w").write("boot 1\n")
        out = env_run(sd, "echo two\n")
        check("calcfetch at power-on", "calc@picocalc" in out.split("echo two")[0], out[-1500:])
        open(os.path.join(sd, "bin", "settings", "calcfetch.cfg"), "w").write("boot 0\n")
        out = env_run(sd, "echo three\n")
        check("calcfetch off at power-on", "calc@picocalc" not in out, out[-800:])

        # autoremove, publish, needs-fw
        sd = card(work, "sd-pkg", ["game", "gfx", "gfx3d"])
        newer = os.path.join(sd, "packages", "future")
        os.makedirs(newer)
        open(os.path.join(newer, "pkg.txt"), "w").write("version: 1.0\ndesc: from the future\nneeds-fw: 9.9\n")
        open(os.path.join(newer, "future.c"), "w").write("int main(void) { return 0; }\n")
        out = env_run(sd, "pkg install gfx3d\ncat /bin/pkg/installed.txt\npkg autoremove -y\n"
                          "pkg publish /packages/gfx3d\npkg remove -y gfx3d\npkg autoremove -y\npkg installed\n"
                          "pkg install /packages/future\n")
        check("pkg: packages brought in are marked auto", "game 1.1 auto" in out and "gfx 1.1 auto" in out
              and "gfx3d 1.1\n" in out, out[-1500:])
        check("pkg autoremove: keeps what is needed", "nothing to remove" in out, out[-1500:])
        check("pkg autoremove: removes what nothing needs", "no longer needed: game gfx" in out
              and "removed game" in out and "no packages installed" in out, out[-1500:])
        check("pkg publish: the index entry", "name: gfx3d\nversion: 1.1" in out and "needs-fw: 1.2" in out
              and "raise the version" in out and os.path.exists(os.path.join(sd, "packages", "gfx3d", "index-entry.txt")),
              out[-1500:])
        check("needs-fw: a clear message", "needs CalcIDE 9.9 or newer; this is 1.2" in out, out[-600:])

        # the drawing built-ins and smooth shading
        sd = card(work, "sd-gfx", ["game", "gfx", "gfx3d"])
        open(os.path.join(sd, "t.c"), "w").write(DRAW_C)
        open(os.path.join(sd, "s.c"), "w").write(SMOOTH_C)
        fb = os.path.join(work, "fb.raw")
        out = env_run(sd, "cc /t.c\nrun /t.cbc\npkg install gfx3d\ncc /s.c\nrun /s.cbc\n")
        out += held(sd, "gfx3d -b\n", {"CALCIDE_FB": fb})
        check("fill_tri8: rows and inside", "tri 8 54 in 7 out 0" in out, out[-1200:])
        check("fill_tri8: depth test", "depth 7 9" in out, out[-1200:])
        check("fill_tri8: smooth shades", "smooth 1 1" in out, out[-1200:])
        check("hline8: clipped", "hline 1 0 5 0" in out and "off 0" in out, out[-1200:])
        check("show8: only what changed", "show 1 0 1" in out, out[-1200:])
        check("d3_smooth: more shades than flat", "normals 1" in out and
              int(out.split("smooth ")[-1].split()[0]) > int(out.split("flat ")[1].split()[0]), out[-1200:])
        check("gfx3d demo runs on the built-ins", "gfx3d: 100 frames" in out, out[-1200:])
        if os.path.exists(fb):
            px = struct.unpack("<%dH" % (320 * 320), open(fb, "rb").read())
            check("gfx3d: drew on the screen", len(set(px)) > 8, "%d colours" % len(set(px)))
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("v12: %d failed" % len(fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())

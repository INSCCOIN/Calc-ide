"""Image drives and --image: mkimg, mount as a letter, nested images,
cross-drive mv, a program compiled and run from an image, and fsck."""
import os, subprocess, sys, tempfile, shutil
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IDE = os.path.join(ROOT, "build-host", "calcide")

def run(script, *args, root=None):
    env = dict(os.environ, CALCIDE_BATCH="1")
    if root: env["CALCIDE_ROOT"] = root
    r = subprocess.run([IDE, *args], input=script.encode(), capture_output=True, env=env, timeout=60)
    return r.stdout.decode(errors="replace")

def need(out, *words):
    for w in words:
        if w not in out:
            print("missing %r\n%s" % (w, out)); sys.exit(1)

def fsck(path):
    if not shutil.which("fsck.vfat"): return
    r = subprocess.run(["fsck.vfat", "-n", path], capture_output=True)
    if r.returncode: print(r.stdout.decode()); sys.exit(1)

d = tempfile.mkdtemp()
out = run("""install
mkimg card.img 32 CARD
mkimg g.img 2 GAMES
mount g.img G:
mkdir G:/a
cp /calcide/examples/fib.c G:/a/fib.c
cd G:/a
run fib.c
mkimg inner.img 1
mount inner.img
mv fib.c D:/fib.c
ls D:
ls
cp /bin/settings/settings.conf E:/x.c
cd /
rm g.img
unmount G:
unmount D:
unmount G:
mount g.img X: ro
mkdir X:/nope
drives
unmount X:
calcfetch
""", root=d)
need(out, "g.img mounted as G:", "fib(20) = 6765", "inner.img mounted as D:",
     "fib.c", "inner.img", "drive E: is not mounted", "it is mounted as G:",
     "G: holds the image of D:", "D: unmounted", "G: unmounted",
     "(read-only)", "drive is read-only", "X:ro", "(GAMES)", "OS: CalcIDE")
fsck(os.path.join(d, "g.img")); fsck(os.path.join(d, "card.img"))

# the card image as the SD card itself
out = run("""install
run /calcide/examples/hello.c
drives
""", "--image", os.path.join(d, "card.img"))
need(out, "Hello", "card image (CARD)", "FAT16")
fsck(os.path.join(d, "card.img"))
print("ok")

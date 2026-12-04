#!/usr/bin/env python3
"""Take the screenshots in docs/ from the PC build (build-host/calcide).

Each scene is a scripted run: the keys are fed through stdin, and when they
run out CalcIDE exits and writes its screen (CALCIDE_GRID), which
tools/screenshot.py renders with the firmware's fonts and palette. pkg and
update are served from this repository (pkg/, dist/) by a local web server;
the web IDE is captured with Playwright (tools/web_shots.js, Node).

usage: python3 tools/make_screenshots.py [SCENE...]"""
import http.server
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IDE = os.path.join(ROOT, "build-host", "calcide")
DOCS = os.path.join(ROOT, "docs")

ESC = "\x1b"
F1, F5, F9 = ESC + "OP", ESC + "[15~", ESC + "[20~"
DOWN, UP, PGDN = ESC + "[B", ESC + "[A", ESC + "[6~"


def ctrl(c):
    return chr(ord(c) & 31)


class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *a):
        pass


def web_server():
    """serves the repository root (pkg/, dist/) on 127.0.0.1"""
    h = lambda *a, **k: Quiet(*a, directory=ROOT, **k)  # noqa: E731
    s = http.server.ThreadingHTTPServer(("127.0.0.1", 0), h)
    threading.Thread(target=s.serve_forever, daemon=True).start()
    return "http://127.0.0.1:%d" % s.server_address[1]


def calcide(sd, keys, env=None, timeout=60):
    """runs a script; a "CALCIDE_STOP_AFTER" of S seconds stops a server
    command (httpd) with SIGTERM, which still writes the screen"""
    e = dict(os.environ, CALCIDE_ROOT=sd, CALCIDE_BATCH="1", CALCIDE_PF=os.path.join(sd, "pagefile.bin"))
    e.update(env or {})
    stop = float(e.pop("CALCIDE_STOP_AFTER", 0))
    if stop:
        p = subprocess.Popen([IDE], stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, env=e)
        p.stdin.write(keys.encode("latin-1"))
        p.stdin.flush()                        # stdin stays open
        time.sleep(stop)
        p.terminate()
        p.wait(10)
        return ""
    p = subprocess.run([IDE], input=keys.encode("latin-1"), env=e, capture_output=True, timeout=timeout)
    return p.stdout.decode("latin-1")


def shot(sd, name, keys, env=None):
    grid = os.path.join(sd, "grid.txt")
    calcide(sd, keys, dict(env or {}, CALCIDE_GRID=grid))
    subprocess.run([sys.executable, os.path.join(ROOT, "tools", "screenshot.py"), grid,
                    os.path.join(DOCS, name + ".png")], check=True)
    print("docs/%s.png" % name)


ERR_C = """int divide(int a, int b) { return a / b; }
int main(void) {
    int i;
    for (i = 3; i >= 0; i--)
        printf("100 / %d = %d\\n", i, divide(100, i));
    return 0;
}
"""

BAD_C = """int main(void) {
    int total = 0
    for (int i = 0; i < 10; i++) total += i;
    printf("%d\\n", total);
    return 0;
}
"""


def scenes(base):
    """(name, keys, env); every scene starts from the same prepared SD card"""
    ex = "cd /calcide/examples\n"
    repo = "net set pkg_repo %s/pkg\n" % base
    return [
        ("splash", "", {"CALCIDE_SPLASH": "1"}),
        ("shell", "cls\nversion\n" + ex + "ls\nrun primes.c\nbattery\nmem\n", {}),
        ("help", "cls\nhelp\n", {}),
        ("calcfetch", "cls\ncalcfetch\n", {}),
        ("editor", ex + "edit mandel.c\n" + DOWN * 12, {}),
        ("editor64", "width 64\n" + ex + "edit life.c\n" + DOWN * 20, {}),
        ("editor-help", ex + "edit hello.c\n" + F1, {}),
        ("editor-error", "edit /bad.c\n" + F9, {}),
        ("errors", "cls\nrun /err.c\n", {}),
        ("mandel", ex + "run mandel.c\n", {}),
        ("life", ex + "run life.c\n", {"CALCIDE_EOF_WAIT": "1500"}),
        ("httpd", "cls\nhttpd 8080\n", {"CALCIDE_STOP_AFTER": "1.5"}),
        ("guess", "cls\n" + ex + "run guess.c\n50\n25\n37\n43\n", {}),
        ("sysinfo", "cls\n" + ex + "run sysinfo.c\n", {}),
        ("files", "cd /calcide\ncls\ntree cc\ndf\nls -l examples\n", {}),
        ("pf", "cls\npf set notes/todo finish the README\npf set notes/ideas web IDE\npf tree\npf free\n", {}),
        ("themes", "theme turbo\ncls\ncolor list\nhelp theme\n", {}),
        ("tracker", "tracker /calcide/songs/sunrise.song\n", {}),
        ("date", "cls\nnet set timezone -5\nnet set dst us\ndate\ndate utc\nhelp date\n", {}),
        ("pkg", "cls\n" + repo + "pkg update\npkg list\n", {}),
        ("pkg-install", "cls\n" + repo + "pkg install bigclock\npkg installed\n", {}),
        ("bigclock", repo + "pkg install bigclock\ncls\nbigclock\n", {"CALCIDE_EOF_WAIT": "2500"}),
        ("pkg-installed", "cls\n" + repo + "pkg install units notes timer\ncls\npkg installed\npkg remove timer\nn\n", {}),
        ("blocks", repo + "pkg install blocks\ncls\nblocks\n" + '\\x1b[D\\x1b[D\\x1b[D\\x1b[D \\x1b[C\\x1b[C\\x1b[C\\x1b[C \\x1b[A \\x1b[D\\x1b[D\\x1b[A \\x1b[C\\x1b[C \\x1b[D\\x1b[D\\x1b[D\\x1b[D\\x1b[A \\x1b[C\\x1b[C\\x1b[C\\x1b[A  \\x1b[D ', {"CALCIDE_EOF_WAIT": "1200"}),
        ("units", repo + "pkg install units\ncls\nunits\n2+3*4\n2^10\nx = 2*pi\nsqrt(x)\n5 km in mi\n72 f to c\n3 cup in ml\n(3+4)*2 ft in cm\n", {}),
        ("timer", repo + "pkg install timer\ncls\ntimer 5m\n", {"CALCIDE_EOF_WAIT": "2300"}),
        ("hexedit", repo + "pkg install hexedit\ncls\nhexedit /calcide/examples/hello.c\n/printf\n", {}),
        ("notes", repo + "pkg install notes\nnotes add Buy batteries for the PicoCalc\nnotes add Try the blocks package\n"
         "notes add Ideas for 0.6: debugger, sprites\nnotes add Back up /pkg before upgrading\ncls\nnotes\n" + DOWN, {}),
        ("mines", repo + "pkg install mines\ncls\nmines\n" + " " + "\x1b[C" * 3 + "f" + "\x1b[B" * 2, {"CALCIDE_EOF_WAIT": "300"}),
        ("settings", "settings\n", {}),
        ("settings-page", "settings\n" + DOWN * 2 + "\r", {}),
        ("top", "cron add every 30m mqtt pub home/calc alive\ncron add at 07:30 date sync\ncron add every 2h backup.sh\ntop\n",
         {"CALCIDE_EOF_WAIT": "2300"}),
        ("cron", "cls\ncron add every 10s echo tick from cron\ncron add at 07:30 date sync\ncron\n", {"CALCIDE_EOF_WAIT": "10800"}),
        ("make", "cls\nmake new /game\ncd /game\ncat project.txt\nmake run\n", {}),
        ("settings-pkg", repo + "pkg install mqtt\nsettings\n" + DOWN * 9 + "\r", {}),
        ("theme-pkg", repo + "pkg install theme-ocean\ntheme ocean\ncls\ntheme list\n" + ex + "edit hello.c\n", {}),
        ("settings-keys", "settings\n" + DOWN * 3 + "\r" + DOWN * 4, {}),
        ("lock", "set lock_pin 2468\nlock\n1111\n24", {}),
        ("scripts", "cd /calcide/examples\ncls\nls | grep -c .c\nls | sort -r | head -3\nwc -l primes.c fib.c\ncat /bin/count.sh\ncount 4\n", {}),
        ("worldclock", repo + "pkg install worldclock\ncls\nworldclock\n", {"CALCIDE_EOF_WAIT": "1500"}),
        ("mqtt", repo + "pkg install mqtt\nmqtt set host 127.0.0.1\nmqtt set port %d\ncls\nmqtt\n"
         "mqtt pub home/temp 21.5 -r\nmqtt pub home/door open -r\nmqtt sub home/#\n" % MQTT_PORT, {"CALCIDE_EOF_WAIT": "1500"}),
        ("maze", repo + "pkg install maze\ncls\nmaze\n" + "\x1b[C" * 3 + "\x1b[B" * 2 + "\x1b[C" * 2, {"CALCIDE_EOF_WAIT": "400"}),
        ("update", "cls\nnet set update_url %s/dist\nupdate check\nhelp update\n" % base, {}),
        ("net", "cls\nnet\n", {}),
        ("wifi", "cls\nwifi\nhelp wifi\n", {}),
        ("selftest", "cls\nselftest quick\n", {}),
        ("cron-edit", "cron add every 30m mqtt pub home/calc alive\ncron add at 07:30 date sync\ncron add every 1h notify backup done\n"
         "cron edit\n" + DOWN + "\r", {"CALCIDE_EOF_WAIT": "400"}),
        ("fm", "fm /calcide/examples /calcide\n" + DOWN * 4 + "\t" + DOWN * 2, {"CALCIDE_EOF_WAIT": "400"}),
        ("encrypt", "cls\necho my bank PIN is 2468 > /secret.txt\nencrypt /secret.txt -b 512\nhunter22\nhunter22\n"
         "ls -l /secret*\ndecrypt /secret.txt.enc -c\nhunter22\n", {}),
        ("notify", repo + "pkg install notify\ncls\nnotify\nhelp cron\n", {}),
        ("ha", repo + "pkg install ha\nsetting ha host 127.0.0.1\nsetting ha port %d\nha\n" % MQTT_PORT + DOWN + "\r",
         {"CALCIDE_EOF_WAIT": "1200"}),
        ("rss", repo + "pkg install rss\nrss\n\r", {"CALCIDE_EOF_WAIT": "1500"}),
        ("rss-item", repo + "pkg install rss\nrss\n\r\r", {"CALCIDE_EOF_WAIT": "1500"}),
        ("debug", "cls\n" + ex + "debug fib.c\nn\nn\ns\np n\nw\nf\nl\nb 16\n", {}),
        ("c-prompt", "cls\nc\nint x = 6 * 7;\nx / 2\nint sq(int n) { return n * n; }\nsq(x)\nsqrt(2) * 10\n"
         "for (int i = 1; i <= 5; i++) {\nprintf(\"%d \", i * i);\n}\n\"hello\"\n.list\n", {}),
        ("learn", "cls\nlearn 4\n", {}),
        ("fmt", "cls\n" + ex + "fmt -c hello.c fib.c life.c mandel.c primes.c guess.c\nhelp fmt\n", {}),
        ("basic", repo + "pkg install basic\ncls\nbasic\n10 FOR I = 1 TO 5\n20 PRINT I, I * I\n30 NEXT I\nLIST\nRUN\n", {}),
        ("db", repo + "pkg install db\ncls\ndb new scores name,score,city\ndb add scores ann,120,Oslo\n"
         "db add scores bob,95,Rome\ndb add scores cy,300,Lima\ndb query scores\ndb query scores name,score where score gt 100 sort score desc\n", {}),
        ("calendar", repo + "pkg install calendar\ncalendar\n", {"CALCIDE_EOF_WAIT": "600"}),
        ("vault", repo + "pkg install vault\ncls\nvault add github me@example.com\nhunter22\nhunter22\ns3cret-pass\nvault add bank\n\nvault list\nvault get github\n", {}),
        ("zip", repo + "pkg install unzip\ncls\n" + ex + "zip /files/examples.zip hello.c fib.c life.c mandel.c\nzip -l /files/examples.zip\n", {}),
    ]


COUNT_SH = """# count.sh: count to $1, skipping 3
n=0
while $n < $1
  let n = $n + 1
  if $n == 3
    continue
  end
  echo step $n of $1
end
"""

MQTT_PORT = 0


def prepare(sd):
    calcide(sd, "install\n")
    os.makedirs(os.path.join(sd, "bin"), exist_ok=True)
    open(os.path.join(sd, "bin", "count.sh"), "w").write(COUNT_SH)
    songs = os.path.join(sd, "calcide", "songs")
    os.makedirs(songs, exist_ok=True)
    for f in os.listdir(os.path.join(ROOT, "songs")):
        shutil.copy(os.path.join(ROOT, "songs", f), songs)
    open(os.path.join(sd, "err.c"), "w").write(ERR_C)
    open(os.path.join(sd, "bad.c"), "w").write(BAD_C)


WEB_C = """// edited in the browser, running on the PicoCalc
int main(void) {
    char name[32];
    int i;
    printf("What is your name? ");
    gets(name);
    for (i = 1; i <= 3; i++)
        printf("%d: hello, %s!\\n", i, name);
    return 0;
}
"""


def web_ide(sd):
    """the web IDE in a browser, with a program that has run"""
    open(os.path.join(sd, "web.c"), "w").write(WEB_C)
    port = 18000 + os.getpid() % 1000
    e = dict(os.environ, CALCIDE_ROOT=sd, CALCIDE_BATCH="1", CALCIDE_PF=os.path.join(sd, "pagefile.bin"))
    p = subprocess.Popen([IDE], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=e)
    p.stdin.write(b"httpd %d\n" % port)
    p.stdin.flush()
    out, pin, end = b"", None, time.time() + 10
    while time.time() < end and b"PIN" not in out:
        out += os.read(p.stdout.fileno(), 4096)
    for line in out.decode().splitlines():
        if "PIN" in line:
            pin = line.split()[-1]
    time.sleep(0.3)
    try:
        subprocess.run(["node", os.path.join(ROOT, "tools", "web_shots.js"), str(port), pin or "-", DOCS], check=True)
    finally:
        p.kill()


def mcmd_shot(sd):
    """MCMD draws pixels, not console text: its framebuffer (CALCIDE_FB) is the picture"""
    from PIL import Image
    shutil.copytree(os.path.join(ROOT, "pkg", "mcmd"), os.path.join(sd, "pkg", "mcmd"))
    os.makedirs(os.path.join(sd, "dos"), exist_ok=True)
    fb = os.path.join(sd, "fb.raw")
    calcide(sd, "mcmd\nver\rmcmd\rdir /w\r", {"CALCIDE_EOF_WAIT": "60000", "CALCIDE_FB": fb}, timeout=120)
    d = open(fb, "rb").read()
    im = Image.new("RGB", (320, 320))
    im.putdata([((v >> 11) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31)
                for v in (d[i] | d[i + 1] << 8 for i in range(0, len(d), 2))])
    im.save(os.path.join(DOCS, "mcmd.png"))
    print("docs/mcmd.png")


def main():
    want = set(sys.argv[1:])
    os.makedirs(DOCS, exist_ok=True)
    base = web_server()
    global MQTT_PORT
    sys.path.insert(0, os.path.join(ROOT, "tests"))
    from mqtt_broker import Broker
    import socket
    k = socket.socket()
    k.bind(("127.0.0.1", 0))
    MQTT_PORT = k.getsockname()[1]
    k.close()
    broker = Broker(MQTT_PORT)
    for t, v in (("home/desk_lamp/state", b"ON"), ("home/kitchen/state", b"OFF"), ("home/porch/state", b"OFF"),
                 ("zigbee2mqtt/bedroom", b'{"state":"ON","brightness":120}')):
        broker.retained[t] = v
    work = tempfile.mkdtemp(prefix="calcide-shots-")
    try:
        master = os.path.join(work, "master")
        os.makedirs(master)
        prepare(master)
        st = os.path.join(master, "bin", "settings")
        os.makedirs(st, exist_ok=True)
        open(os.path.join(st, "rss.txt"), "w").write("PicoCalc News | %s/tests/sample-feed.xml\nBBC News | https://feeds.bbci.co.uk/news/rss.xml\n"
                                                    "Hacker News | https://hnrss.org/frontpage\n" % base)
        open(os.path.join(st, "ha-devices.txt"), "w").write(
            "Desk lamp | home/desk_lamp/set | home/desk_lamp/state\nKitchen | home/kitchen/set | home/kitchen/state\n"
            "Porch light | home/porch/set | home/porch/state\nBedroom | zigbee2mqtt/bedroom/set | zigbee2mqtt/bedroom\n"
            "Fan | home/fan/set\n")
        for name, keys, env in scenes(base):
            if want and name not in want:
                continue
            sd = os.path.join(work, name)
            shutil.copytree(master, sd)
            shot(sd, name, keys, env)
        if not want or "mcmd" in want:
            sd = os.path.join(work, "mcmd")
            shutil.copytree(master, sd)
            mcmd_shot(sd)
        if not want or "web" in want:
            sd = os.path.join(work, "web")
            shutil.copytree(master, sd)
            web_ide(sd)
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == "__main__":
    main()

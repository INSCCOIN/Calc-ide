#!/usr/bin/env python3
"""0.6 to 0.65 on the PC build: shell pipes, redirection and scripts, the settings
move to /bin/settings, update rollback (trial starts), and the mqtt
package against a tiny local broker."""
import http.server
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from net_test import ROOT, check, fails, free_port, run, serve, start_server  # noqa: E402
from mqtt_broker import Broker  # noqa: E402

IDE = os.path.join(ROOT, "build-host", "calcide")


def env_run(sd, script, extra, timeout=60):
    env = dict(os.environ, CALCIDE_ROOT=sd, CALCIDE_BATCH="1", **extra)
    p = subprocess.run([IDE], input=script.encode(), env=env, capture_output=True, timeout=timeout)
    return p.returncode, p.stdout.decode("utf-8", "replace")


def test_pipes(work):
    sd = os.path.join(work, "sd-pipes")
    os.makedirs(sd)
    open(os.path.join(sd, "fruit.txt"), "w").write("pear\napple\nBanana\ncherry\napple\n")
    out = run(sd, "cat /fruit.txt | grep -c apple\n"
                  "sort -f /fruit.txt | head -2\n"
                  "cat /fruit.txt | sort -u | wc -l\n"
                  "grep -i banana /fruit.txt > /b.txt\n"
                  "grep -v e /fruit.txt >> /b.txt\n"
                  "cat /b.txt\n"
                  "tail -1 < /fruit.txt\n")
    check("pipe: grep -c", "\n2\n" in out.replace("\r", ""), out)
    check("pipe: sort -f | head", "head -2\napple\napple\n/>" in out.replace("\r", ""), out)
    check("pipe: sort -u | wc -l", "\n4\n" in out.replace("\r", ""), out)
    b = open(os.path.join(sd, "b.txt")).read()
    check("redirect > and >>", b == "Banana\nBanana\n", repr(b))

    open(os.path.join(sd, "count.sh"), "w").write(
        "# counts to $1\n"
        "n=0\n"
        "while $n < $1\n"
        "  let n = $n + 1\n"
        "  if $n == 2\n"
        "    continue\n"
        "  end\n"
        "  echo step $n\n"
        "end\n"
        "for f in a b\n"
        "  echo item $f\n"
        "end\n"
        "if exists /fruit.txt\n"
        "  echo lines $(cat /fruit.txt | wc -l)\n"
        "else\n"
        "  echo missing\n"
        "end\n"
        "if grep -q cherry /fruit.txt\n"
        "  echo has cherry\n"
        "end\n"
        "exit 4\n")
    open(os.path.join(sd, "rc.sh"), "w").write("count 3 > /dev.txt\necho rc $?\n")
    out = run(sd, "sh /count.sh 3\nrc\ncount 3 > /c.txt\ncat /c.txt\n").replace("\r", "")
    check("script: while/let/continue", "step 1\nstep 3\n" in out and "step 2" not in out, out)
    check("script: for", "item a\nitem b\n" in out, out)
    check("script: if exists, $(...)", "lines 5" in out, out)
    check("script: command as condition", "has cherry" in out, out)
    check("script: exit code", "rc 4" in out, out)
    c = open(os.path.join(sd, "c.txt")).read()
    check("script by name, redirected", "step 3" in c and "has cherry" in c, repr(c))


def test_settings(work):
    sd = os.path.join(work, "sd-settings")
    os.makedirs(sd)
    open(os.path.join(sd, "CalcIDE.conf"), "w").write("prompt = OLD> \nbeep = 0\n")
    out = run(sd, "set prompt\n")
    new = os.path.join(sd, "bin", "settings", "settings.conf")
    check("settings: old file moved", os.path.exists(new) and not os.path.exists(os.path.join(sd, "CalcIDE.conf")), out)
    check("settings: values kept", "OLD>" in open(new).read() if os.path.exists(new) else False, out)
    out = run(sd, "set width 64\nsettings\n\x1b").replace("\r", "")
    check("settings: set saves to /bin/settings", "width = 64" in open(new).read(), out)
    check("settings app opens", "Display" in out or "display" in out, out[-600:])


def test_rollback(work):
    sd = os.path.join(work, "sd-rollback")
    os.makedirs(sd)
    cur = os.path.join(work, "running.bin")
    flashed = os.path.join(work, "flashed.bin")
    open(cur, "wb").write(b"OLD FIRMWARE" * 100)
    open(os.path.join(sd, "new.bin"), "wb").write(b"NEW FIRMWARE" * 100)
    env = {"CALCIDE_FW_CURRENT": cur, "CALCIDE_FW_OUT": flashed, "CALCIDE_PF": os.path.join(sd, "pf.bin")}
    rc, out = env_run(sd, "update file /new.bin\ny\n", env)
    prev = os.path.join(sd, "bin", "update", "previous.bin")
    check("rollback: old firmware kept", os.path.exists(prev) and open(prev, "rb").read() == open(cur, "rb").read(), out)
    check("rollback: new firmware flashed", os.path.exists(flashed) and open(flashed, "rb").read().startswith(b"NEW"), out)
    check("rollback: trial armed", os.path.exists(os.path.join(sd, "pf.bin.trial")), out)

    # a new firmware that starts fine ends its trial
    shutil.copy(os.path.join(sd, "pf.bin.trial"), os.path.join(work, "trial.bak"))
    rc, out = env_run(sd, "version\n", env)
    check("trial: good start", "start 1 of 3" in out and "started fine" in out
          and not os.path.exists(os.path.join(sd, "pf.bin.trial")), out)

    # one that never gets to the prompt is replaced after 3 tries
    shutil.copy(os.path.join(work, "trial.bak"), os.path.join(sd, "pf.bin.trial"))
    os.remove(flashed)
    bad = dict(env, CALCIDE_FAIL_BOOT="1")
    for i in range(1, 4):
        rc, out = env_run(sd, "version\n", bad)
        check("trial: failed start %d" % i, rc == 3 and ("start %d of 3" % i) in out, out)
    rc, out = env_run(sd, "version\n", bad)
    check("trial: automatic rollback", "did not start 3 times" in out and os.path.exists(flashed)
          and open(flashed, "rb").read().startswith(b"OLD"), out)

    # by hand
    os.remove(flashed)
    rc, out = env_run(sd, "update rollback\ny\n", env)
    check("update rollback", os.path.exists(flashed) and open(flashed, "rb").read().startswith(b"OLD"), out)
    rc, out = env_run(os.path.join(work, "sd-pipes"), "update rollback\n", {})
    check("update rollback: nothing kept", "no earlier firmware" in out, out)


def test_packages(work):
    www = os.path.join(work, "www")
    shutil.copytree(os.path.join(ROOT, "pkg"), os.path.join(www, "pkg"))
    port = free_port()
    serve(www, port)
    bport = free_port()
    broker = Broker(bport)
    sd = os.path.join(work, "sd-pkg")
    os.makedirs(sd)
    out = run(sd, f"net set pkg_repo http://127.0.0.1:{port}/pkg\npkg install mqtt worldclock maze\n"
                  f"mqtt set host 127.0.0.1\nmqtt set port {bport}\nmqtt set id calc1\n"
                  "mqtt pub home/temp 21.5\nworldclock list\n", timeout=120)
    for _ in range(20):
        if broker.log:
            break
        time.sleep(0.1)
    check("mqtt pub", any(t == "home/temp" and p == "21.5" for _, _, t, p in broker.log), (broker.log, out[-800:]))
    check("worldclock list", "Sydney" in out and "Tokyo" in out, out[-800:])
    check("maze installed", os.path.exists(os.path.join(sd, "pkg", "maze", "maze.c")), out[-800:])


def test_061(work):
    """0.61: script folders, lock PIN, web IDE PIN, update check at boot"""
    sd = os.path.join(work, "sd-061")
    os.makedirs(os.path.join(sd, "scripts"))
    open(os.path.join(sd, "scripts", "hi.sh"), "w").write("echo hi from $1\n")
    out = run(sd, "hi a\nset script_path /bin:/scripts\nhi b\n")
    check("script_path", "unknown command: hi" in out and "hi from b" in out, out[-500:])

    out = run(sd, "set lock_pin 12\nset lock_pin 4321\n")
    conf = open(os.path.join(sd, "bin", "settings", "settings.conf")).read()
    check("lock PIN: too short refused, kept as a hash", "lock_hash = " in conf and "4321" not in conf, conf[-300:])
    out = run(sd, "0000\n1111\n4321\nversion\n")
    check("lock PIN: wrong ones refused, right one opens", "Wrong PIN (2)" in out and "on-device C IDE" in out, out[-500:])
    out = run(sd, "9999\n")
    check("lock PIN: no shell without it", "on-device C IDE" not in out and "/>" not in out, out[-300:])
    run(sd, "4321\nset lock_pin off\n")
    out = run(sd, "version\n")
    check("lock PIN: off", "locked" not in out and "on-device C IDE" in out, out[-300:])

    out = run(sd, "net set httpd_pin 12ab\nnet set httpd_pin 2468\n")
    check("httpd_pin: digits only", "bad value" in out, out[-300:])
    p, pin = start_server(sd, "httpd %d" % free_port())
    p.kill()
    check("httpd_pin: fixed PIN", pin == "2468", pin)

    www = os.path.join(work, "www-061")
    os.makedirs(os.path.join(www, "dist"))
    open(os.path.join(www, "dist", "latest.txt"), "w").write(
        "version 9.9\nnotes test\nfile pc calcide-9.9-pc.bin 10 " + "0" * 64 + "\n")
    port = free_port()
    serve(www, port)
    out = run(sd, "net set update_url http://127.0.0.1:%d/dist\nnet set boot_update 1\n" % port)
    out = run(sd, "version\n")
    check("boot_update: says a new version is out", "CalcIDE 9.9 is available" in out, out[-500:])
    run(sd, "net set boot_update 0\n")
    out = run(sd, "version\n")
    check("boot_update: off", "9.9" not in out, out[-300:])


def grid_run(sd, keys, extra=None):
    """runs a script and returns the final screen as text"""
    g = os.path.join(sd, "grid.txt")
    env = dict(os.environ, CALCIDE_ROOT=sd, CALCIDE_BATCH="1", CALCIDE_GRID=g, **(extra or {}))
    subprocess.run([IDE], input=keys.encode(), env=env, capture_output=True, timeout=60)
    if not os.path.exists(g):
        return ""
    rows = []
    for line in open(g).read().splitlines():
        cells = [t for t in line.split() if len(t) == 4]
        rows.append("".join(chr(int(t[2:], 16)) for t in cells if all(c in "0123456789abcdefABCDEF" for c in t)))
    return "\n".join(rows)


def test_062(work):
    """0.62: screenshot key, cron, top, make, share, theme and script packages"""
    sd = os.path.join(work, "sd-062")
    os.makedirs(sd)
    out = run(sd, "cls\necho shot\n\x1b[1;5Qscreenshot\n")
    shots = os.path.join(sd, "files", "screenshots")
    files = sorted(os.listdir(shots)) if os.path.isdir(shots) else []
    check("screenshot: Ctrl+F2 and the command", files == ["shot-0001.bmp", "shot-0002.bmp"] and
          "saved /files/screenshots/shot-0002.bmp" in out, (files, out[-300:]))
    if files:
        b = open(os.path.join(shots, files[0]), "rb").read()
        check("screenshot: a 320x320 24-bit bmp", b[:2] == b"BM" and len(b) == 54 + 320 * 320 * 3, len(b))

    out = env_run(sd, "cron add every 10s echo tick\ncron add at 7:61 x\ncron\n", {"CALCIDE_EOF_WAIT": "11500"})[1]
    check("cron: add, refuse a bad time, list", "added 1: echo tick" in out and "usage: cron add" in out
          and "every 10s" in out, out[-600:])
    check("cron: runs at the prompt", "[cron] echo tick\ntick" in out.replace("\r", ""), out[-300:])
    check("cron: saved", "every 10s echo tick" in open(os.path.join(sd, "bin", "settings", "cron.txt")).read())

    g = grid_run(sd, "top\n", {"CALCIDE_EOF_WAIT": "1200"})
    check("top: meters and tasks", "CPU" in g and "RAM" in g and "TASK" in g and "shell" in g and "cron #1" in g, g[-800:])
    run(sd, "cron remove 1\n")

    out = run(sd, "make\nmake new /game\ncd /game\nmake run\n")
    check("make: new project, build, run", "no project.txt here" in out and "built /game/game.cbc" in out
          and "twice 21 is 42" in out, out[-500:])
    open(os.path.join(sd, "game", "util.c"), "w").write('#include "util.h"\n\nint twice(int x)\n{\n    return x * 2\n}\n')
    out = run(sd, "cd /game\nmake\n")
    check("make: errors name the file", "/game/util.c:5:" in out, out[-500:])
    g = grid_run(sd, "edit /game/main.c\n\x1b[20~", {"CALCIDE_EOF_WAIT": "300"})
    check("make: F9 in the editor builds the project", "make game: 2 files" in g or "util.c" in g, g[-800:])

    a, b = os.path.join(work, "share-a"), os.path.join(work, "share-b")
    os.makedirs(a)
    os.makedirs(b)
    open(os.path.join(a, "note.txt"), "w").write("from A\n" * 300)
    port = free_port()
    env = dict(os.environ, CALCIDE_ROOT=b, CALCIDE_BATCH="1")
    rx = subprocess.Popen([IDE], stdin=subprocess.PIPE, stdout=subprocess.PIPE, env=env)
    rx.stdin.write(("net set share_port %d\nshare receive 1\n" % port).encode())
    rx.stdin.flush()
    time.sleep(1.5)
    tx = subprocess.Popen([IDE], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          env=dict(os.environ, CALCIDE_ROOT=a, CALCIDE_BATCH="1"))
    tx.stdin.write(("net set share_port %d\nshare /note.txt\n" % port).encode())
    tx.stdin.close()
    time.sleep(2)
    rx.stdin.write(b"y\n")
    rx.stdin.close()
    txo = tx.communicate(timeout=30)[0].decode()
    rxo = rx.communicate(timeout=30)[0].decode()
    got = os.path.join(b, "files", "shared", "note.txt")
    check("share: found by broadcast, accepted, sent", "sent note.txt" in txo and "saved /files/shared/note.txt" in rxo
          and os.path.exists(got) and open(got).read() == "from A\n" * 300, (txo[-300:], rxo[-300:]))

    www = os.path.join(work, "www-062")
    shutil.copytree(os.path.join(ROOT, "pkg"), os.path.join(www, "pkg"))
    port = free_port()
    serve(www, port)
    sd = os.path.join(work, "sd-062pkg")
    os.makedirs(sd)
    out = run(sd, "net set pkg_repo http://127.0.0.1:%d/pkg\npkg install theme-ocean toolbox mqtt\ntheme list\ntheme ocean\n"
                  "setting toolbox dest\nsetting toolbox dest /bk\nsetting toolbox dest\ninstall\ncd /calcide/examples\n"
                  "backup\nsysreport\n" % port, timeout=120)
    conf = open(os.path.join(sd, "bin", "settings", "settings.conf")).read()
    check("theme package: listed and applied", " ocean" in out and "fg = lightcyan" in conf and "bg = blue" in conf, out[-400:])
    check("script package: scripts in /bin, setting defaults", os.path.exists(os.path.join(sd, "bin", "backup.sh"))
          and "\n/backup\n" in out.replace("\r", "") and "\n/bk\n" in out.replace("\r", ""), out[-600:])
    check("script package: backup.sh and sysreport.sh run", "backed up 20 files to /bk" in out
          and os.path.exists(os.path.join(sd, "files", "report.txt")), out[-400:])
    g = grid_run(sd, "settings\n" + "\x1b[B" * 9 + "\r")
    check("settings: a package page", "Package: mqtt" in g and "Broker" in g and "1883" in g, g[-900:])
    run(sd, "pkg remove toolbox -y\npkg remove theme-ocean -y\n")
    check("pkg remove: takes its scripts and themes", not os.path.exists(os.path.join(sd, "bin", "backup.sh"))
          and not os.path.exists(os.path.join(sd, "bin", "themes", "ocean.theme")))


class Hook(http.server.BaseHTTPRequestHandler):
    got = []

    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0))
        Hook.got.append((self.path, dict(self.headers), self.rfile.read(n).decode()))
        self.send_response(200)
        self.send_header("Content-Length", "2")
        self.end_headers()
        self.wfile.write(b"ok")

    def log_message(self, *a):
        pass


RSS = """<?xml version="1.0"?><rss version="2.0"><channel><title>Test</title>
<item><title>First &amp; best headline</title><description><![CDATA[<p>The <b>first</b> story.</p>]]></description></item>
<item><title>Second headline</title><description>Plain &lt;i&gt;text&lt;/i&gt; summary</description></item>
</channel></rss>
"""


def test_063(work):
    """0.63: cron edit, fm, encrypt/decrypt, notify, ha and rss packages"""
    sd = os.path.join(work, "sd-063")
    os.makedirs(sd)
    run(sd, "cron add every 1h echo old\n")
    g = grid_run(sd, "cron edit\n\r\x15every 2h\r\x15echo new\r\x1b", {"CALCIDE_EOF_WAIT": "400"})
    cron = open(os.path.join(sd, "bin", "settings", "cron.txt")).read()
    check("cron edit: change a job from the list", "every 2h echo new" in cron, (cron, g[-600:]))

    os.makedirs(os.path.join(sd, "a", "sub"))
    os.makedirs(os.path.join(sd, "b"))
    open(os.path.join(sd, "a", "sub", "x.txt"), "w").write("hello fm\n")
    g = grid_run(sd, "fm /a /b\n" + "\x1b[B" * 3 + "c", {"CALCIDE_EOF_WAIT": "400"})
    check("fm: two panes, copy a folder", os.path.exists(os.path.join(sd, "b", "sub", "x.txt")) and "/a" in g and "/b" in g,
          (os.listdir(os.path.join(sd, "b")), g[-900:]))

    open(os.path.join(sd, "secret.txt"), "w").write("top secret 12345\n" * 20)
    out = run(sd, "encrypt secret.txt -b 512\npw1234\npw1234\ndecrypt secret.txt.enc -o back.txt\nbadpass\n"
                  "decrypt secret.txt.enc -o back.txt\npw1234\n")
    back = os.path.join(sd, "back.txt")
    check("encrypt/decrypt: 512-bit round trip, wrong password refused",
          os.path.exists(back) and open(back).read() == "top secret 12345\n" * 20 and "wrong password" in out.lower(), out[-600:])
    import calcide_decrypt
    try:
        dec = calcide_decrypt.decrypt(open(os.path.join(sd, "secret.txt.enc"), "rb").read(), "pw1234")
    except Exception as e:  # noqa: BLE001
        dec = repr(e).encode()
    check("encrypt: tools/calcide_decrypt.py reads it", dec == b"top secret 12345\n" * 20, dec[:100])

    www = os.path.join(work, "www-063")
    shutil.copytree(os.path.join(ROOT, "pkg"), os.path.join(www, "pkg"))
    open(os.path.join(www, "feed.xml"), "w").write(RSS)
    port = free_port()
    serve(www, port)
    hport = free_port()
    hs = http.server.ThreadingHTTPServer(("127.0.0.1", hport), Hook)
    threading.Thread(target=hs.serve_forever, daemon=True).start()
    bport = free_port()
    broker = Broker(bport)
    broker.retained["home/lamp/state"] = b"ON"
    sd = os.path.join(work, "sd-063pkg")
    os.makedirs(sd)
    out = run(sd, f"net set pkg_repo http://127.0.0.1:{port}/pkg\npkg install notify ha rss\n"
                  f"setting notify server http://127.0.0.1:{hport}\nsetting notify topic calc\n"
                  "notify -t Backup backup done\n"
                  f"setting notify service webhook\nsetting notify webhook http://127.0.0.1:{hport}/hook\nnotify test\n"
                  f"setting ha host 127.0.0.1\nsetting ha port {bport}\n", timeout=120)
    open(os.path.join(sd, "bin", "settings", "ha-devices.txt"), "w").write(
        "Lamp | home/lamp/set | home/lamp/state\nFan | home/fan/set\n")
    out += run(sd, f"ha list\nha toggle lamp\nha on fan\nrss http://127.0.0.1:{port}/feed.xml\n", timeout=60)
    check("notify: ntfy POST with a title", any(p == "/calc" and h.get("Title") == "Backup" and b == "backup done"
                                                for p, h, b in Hook.got), (Hook.got, out[-900:]))
    check("notify: webhook JSON", any(p == "/hook" and '"text":"Test message' in b for p, h, b in Hook.got), Hook.got)
    for _ in range(20):
        if len(broker.log) >= 2:
            break
        time.sleep(0.1)
    pubs = [(t, p) for _, _, t, p in broker.log]
    check("ha: list shows the state, toggle and on publish", "Lamp" in out and " on" in out
          and ("home/lamp/set", "OFF") in pubs and ("home/fan/set", "ON") in pubs, (pubs, out[-900:]))
    check("rss: headlines, entities decoded", "- First & best headline" in out and "- Second headline" in out, out[-600:])
    g = grid_run(sd, "rss\n", {"CALCIDE_EOF_WAIT": "300"})
    check("rss: the feed list", "RSS feeds" in g and "BBC News" in g, g[-600:])
    hs.shutdown()


class SMTP:
    """a one-message SMTP server: the lines it got"""
    def __init__(self, port):
        import socket
        self.got = []
        self.s = socket.socket()
        self.s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.s.bind(("127.0.0.1", port))
        self.s.listen(1)
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        c, _ = self.s.accept()
        f = c.makefile("rwb")

        def w(x):
            f.write(x.encode() + b"\r\n")
            f.flush()
        w("220 hi")
        data = False
        for line in f:
            line = line.decode().rstrip("\r\n")
            self.got.append(line)
            if data:
                if line == ".":
                    data = False
                    w("250 queued")
                continue
            u = line.upper()
            if u.startswith("EHLO"):
                w("250 AUTH LOGIN")
            elif u == "AUTH LOGIN":
                w("334 VXNlcm5hbWU6")
            elif len(self.got) == 3:
                w("334 UGFzc3dvcmQ6")
            elif len(self.got) == 4:
                w("235 ok")
            elif u == "DATA":
                w("354 go")
                data = True
            elif u == "QUIT":
                w("221 bye")
                break
            else:
                w("250 ok")
        c.close()


def test_064(work):
    """0.64: cron days/events/log, fmt, debug, the c prompt, learn and the new packages"""
    import zipfile
    sd = os.path.join(work, "sd-064")
    os.makedirs(sd)
    out = run(sd, "cron add at 7:30 mon-fri echo weekday\ncron add every 1h weekends echo weekend\n"
                  "cron add on fail cat echo caught it\ncron add every 5m cat /nope\ncron add on boot\ncron\n")
    check("cron: day lists and on fail", "added 2: echo weekend" in out and "added 3: echo caught it" in out
          and "usage: cron add" in out and "mon-fri" in out and "sat,sun" in out and "on fail cat" in out, out[-900:])
    out = env_run(sd, "cron run 4\n", {"CALCIDE_EOF_WAIT": "1500"})[1]
    check("cron: a failing job wakes its on fail job", "[cron] echo caught it" in out.replace("\r", ""), out[-600:])
    out = run(sd, "cron log\n")
    check("cron: the log", "FAILED cat /nope" in out and "ok echo caught it" in out, out[-600:])
    run(sd, "cron remove 4\ncron remove 3\ncron remove 2\ncron remove 1\n")

    open(os.path.join(sd, "messy.c"), "w").write("int f(int a,int b){\nif(a>b)\nreturn a;\n  return b;\n}\n")
    out = run(sd, "fmt -c messy.c\nfmt messy.c\nfmt -c messy.c\n")
    check("fmt: checks and formats", "would change" in out and "formatted" in out and "already tidy" in out
          and open(os.path.join(sd, "messy.c")).read() == "int f(int a, int b) {\n    if (a>b)\n        return a;\n    return b;\n}\n",
          open(os.path.join(sd, "messy.c")).read())

    open(os.path.join(sd, "p.c"), "w").write(
        "#include <stdio.h>\nint total;\nint sq(int x)\n{\n    int r = x * x;\n    return r;\n}\n\nint main(void)\n{\n"
        "    int i, a[4];\n    for (i = 0; i < 4; i++) {\n        a[i] = sq(i);\n        total += a[i];\n    }\n"
        "    printf(\"total %d\\n\", total);\n    return 0;\n}\n")
    out = run(sd, "debug p.c\nn\ns\np x\nf\nb 16\nc\np a\np a[3]\np total\nv\nc\n")
    check("debug: step, breakpoint, variables", "->  12" in out and "x = 0" in out and "breakpoint, line 16" in out
          and "a = {0, 1, 4, 9}" in out and "a[3] = 9" in out and "total = 14" in out and "total 14" in out, out[-1500:])

    out = run(sd, "c\nint x = 6 * 7;\nx / 2\nint sq(int n) { return n * n; }\nsq(x + 1)\n\"str\"\nfor (int i = 0; i < 3; i++) {\nprintf(\"%d.\", i);\n}\nnope + 1\n.quit\n")
    check("c: variables, functions, expressions", "\n21\n" in out and "\n1849\n" in out and '"str"' in out
          and "0.1.2." in out and "undeclared identifier 'nope'" in out, out[-900:])

    os.makedirs(os.path.join(sd, "files", "learn"), exist_ok=True)
    run(sd, "learn 2\n")
    open(os.path.join(sd, "files", "learn", "lesson2.c"), "w").write(
        '#include <stdio.h>\nint main(void)\n{\n    int a = 7, b = 5;\n    printf("%d %d\\n", a + b, a * b);\n    return 0;\n}\n')
    out = run(sd, "learn check\nlearn\n")
    check("learn: a lesson checked", "Right! Lesson 2 done" in out and "1 of 12 done" in out, out[-800:])

    www = os.path.join(work, "www-064")
    shutil.copytree(os.path.join(ROOT, "pkg"), os.path.join(www, "pkg"))
    os.makedirs(os.path.join(www, "site"))
    open(os.path.join(www, "site", "index.html"), "w").write(
        "<html><head><title>Test Page</title><script>no()</script></head><body><h1>Hi &amp; welcome</h1>"
        "<p>A <a href='two.html'>link</a> here.</p><ul><li>one<li>two</ul></body></html>")
    port = free_port()
    serve(www, port)
    sport = free_port()
    smtp = SMTP(sport)
    sd = os.path.join(work, "sd-064pkg")
    os.makedirs(os.path.join(sd, "files"))
    open(os.path.join(sd, "files", "a.txt"), "w").write("hello zip " * 300)
    with zipfile.ZipFile(os.path.join(sd, "pc.zip"), "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("dir/b.txt", "from the pc " * 200)
    open(os.path.join(sd, "t.bas"), "w").write('10 FOR I = 1 TO 3: S = S + I * I: NEXT\n20 N$ = "pi" + "co"\n'
                                               '30 IF S > 10 THEN PRINT N$; S ELSE PRINT "small"\n')
    out = run(sd, f"net set pkg_repo http://127.0.0.1:{port}/pkg\npkg install units db unzip basic browse mail\n"
                  "units 5 km in mi\nunits 2^10\nunits 72 f to c\n"
                  "db set prefs color blue\ndb get prefs color\ndb new t name,score\ndb add t ann,120\ndb add t bob,95\n"
                  "db query t name where score gt 100\n"
                  "zip /out.zip /files/a.txt\nunzip /pc.zip -d /x\nbasic t.bas\n"
                  f"browse -d -l http://127.0.0.1:{port}/site/index.html\n"
                  f"setting mail server 127.0.0.1\nsetting mail port {sport}\nsetting mail security none\n"
                  "setting mail user me\nsetting mail pass pw\nsetting mail from a@b.c\nsetting mail to me@x.y\n"
                  "mail -s Report -f /files/a.txt see attached\n", timeout=180)
    check("units: conversions and sums", "3.10686" in out and "1024" in out and "22.2" in out, out[-2500:])
    check("db: key/value and a query", "\nblue\n" in out and "ann" in out and "(1 row)" in out, out[-2500:])
    z = zipfile.ZipFile(os.path.join(sd, "out.zip"))
    check("zip: readable on a PC", z.read("files/a.txt") == b"hello zip " * 300 and z.infolist()[0].compress_type == 8)
    check("unzip: a PC zip", open(os.path.join(sd, "x", "dir", "b.txt")).read() == "from the pc " * 200, out[-2500:])
    check("basic: runs a program", "pico 14" in out, out[-2500:])
    check("browse: text and links", "Test Page" in out and "Hi & welcome" in out and "link[1]" in out
          and "* one" in out and "no()" not in out and f"[1] http://127.0.0.1:{port}/site/two.html" in out, out[-2500:])
    for _ in range(20):
        if "QUIT" in smtp.got:
            break
        time.sleep(0.1)
    check("mail: SMTP with an attachment", "sent to me@x.y" in out and "Subject: Report" in smtp.got
          and 'Content-Disposition: attachment; filename="a.txt"' in smtp.got, (smtp.got[:12], out[-600:]))


def dos_run(sd, keys, extra=None, timeout=120):
    """`mcmd` with DOS keys typed ahead; returns (Calc-IDE output, last DOS screen)"""
    scr = os.path.join(sd, "screen.txt")
    if os.path.exists(scr):
        os.remove(scr)
    env = dict(os.environ, CALCIDE_ROOT=sd, CALCIDE_BATCH="1", CALCIDE_EOF_WAIT="60000", MCMD_SCREEN=scr, **(extra or {}))
    p = subprocess.run([IDE], input=keys.encode(), env=env, capture_output=True, timeout=timeout)
    return p.stdout.decode("utf-8", "replace"), open(scr).read() if os.path.exists(scr) else ""


def rd(path):
    return open(path, "rb").read().decode("latin-1") if os.path.exists(path) else ""


def test_065(work):
    """0.65: MCMD, the DOS environment: pkg install, FreeDOS boot, COMMAND, the C: folder, test .COMs"""
    www = os.path.join(work, "www-065")
    shutil.copytree(os.path.join(ROOT, "pkg"), os.path.join(www, "pkg"))
    port = free_port()
    serve(www, port)
    sd = os.path.join(work, "sd-065")
    os.makedirs(sd)
    out = run(sd, "mcmd\n")
    check("mcmd: says the package is missing", "pkg install mcmd" in out, out[-400:])
    out = env_run(sd, f"net set pkg_repo http://127.0.0.1:{port}/pkg\npkg install mcmd\n", {"CALCIDE_CHIP": "RP2040"})[1]
    check("pkg: mcmd refused on an RP2040", "only runs on an rp2350" in out and not os.path.exists(os.path.join(sd, "pkg", "mcmd")), out[-600:])
    out = run(sd, f"net set pkg_repo http://127.0.0.1:{port}/pkg\npkg install mcmd\npkg info mcmd\n", timeout=120)
    check("pkg: mcmd installs with the FreeDOS files", os.path.exists(os.path.join(sd, "pkg", "mcmd", "dos", "KERNL86.SYS"))
          and open(os.path.join(sd, "pkg", "mcmd", "dos", "COMMAND.COM"), "rb").read() == open(os.path.join(ROOT, "pkg", "mcmd", "dos", "COMMAND.COM"), "rb").read()
          and "needs an rp2350" in out and os.path.exists(os.path.join(sd, "bin", "command.sh")), out[-800:])
    out = env_run(sd, "mcmd\n", {"CALCIDE_CHIP": "RP2040"})[1]
    check("mcmd: refuses on an RP2040", "needs an RP2350" in out, out[-300:])
    out = env_run(sd, "mcmd status\n", {"MCMD_NO_PSRAM": "1"})[1]
    check("mcmd status: no PSRAM found", "not found" in out, out[-500:])
    out = run(sd, "mcmd status\nsetting mcmd psram_kb 384\nmcmd status\n")
    check("mcmd status: PSRAM and the claim", "8192 KB found" in out and "256 KB of PSRAM claimed" in out
          and "384 KB of PSRAM claimed" in out and "C:         /dos" in out, out[-1500:])
    run(sd, "setting mcmd psram_kb 256\n")

    # the C: folder, with files already in it
    dos = os.path.join(sd, "dos")
    os.makedirs(os.path.join(dos, "sub"))
    open(os.path.join(dos, "HELLO.TXT"), "w").write("hello from the sd card\r\n")
    open(os.path.join(dos, "OLD.TXT"), "w").write("old\r\n")
    open(os.path.join(dos, "GONE.TXT"), "w").write("gone\r\n")
    open(os.path.join(dos, "sub", "inner.txt"), "w").write("inside sub\r\n")
    open(os.path.join(dos, "A Long Name.txt"), "w").write("long\r\n" * 400)
    open(os.path.join(dos, "AUTOEXEC.BAT"), "w").write("@ECHO OFF\r\nPATH C:\\MCMD;C:\\\r\nECHO AUTOEXEC RAN\r\n")
    for f in os.listdir(os.path.join(ROOT, "tests", "mcmd")):
        if f.endswith(".COM"):
            shutil.copy(os.path.join(ROOT, "tests", "mcmd", f), dos)
    out, scr = dos_run(sd, "mcmd\ndir > dir.lst\rtype hello.txt\rtype sub\\inner.txt\rmcmd\r")
    check("mcmd: FreeDOS boots, AUTOEXEC.BAT runs", "AUTOEXEC RAN" in scr or "C:\\>" in scr, scr)
    d = rd(os.path.join(dos, "DIR.LST"))
    check("mcmd: DIR shows the folder", "HELLO    TXT" in d and "ALONGN~1 TXT" in d and "<DIR>" in d, d)
    check("mcmd: TYPE reads SD files", "hello from the sd card" in scr and "inside sub" in scr, scr)
    check("mcmd: MCMD.COM status in DOS", "Guest RAM  256 KB" in scr and "DOS free" in scr and "KB conventional" in scr, scr)
    check("mcmd: back to Calc-IDE", "back in Calc-IDE" in out, out[-400:])
    out = run(sd, "mcmd status\n")
    check("mcmd status: DOS free memory remembered", "(last seen)" not in out or "DOS free" in out, out[-600:])

    out, scr = dos_run(sd, "mcmd\ncopy hello.txt copy.txt\recho made in dos> new.txt\rmkdir newdir\r"
                           "copy hello.txt newdir\\h2.txt\rdel gone.txt\rren old.txt renamed.txt\r"
                           "echo appended>> alongn~1.txt\r"
                           "echo @echo off> t.bat\recho for %%%%f in (a b c) do echo item %%%%f>> t.bat\r"
                           "echo if exist copy.txt echo copy is there>> t.bat\rt\rmcmd exit\r")
    check("mcmd: a batch file with FOR and IF", "item a" in scr and "item c" in scr and "copy is there" in scr, scr)
    names = set(os.listdir(dos))
    check("mcmd: new and copied files reach the SD folder", rd(os.path.join(dos, "COPY.TXT")) == "hello from the sd card\r\n"
          and rd(os.path.join(dos, "NEW.TXT")) == "made in dos\r\n"
          and rd(os.path.join(dos, "NEWDIR", "H2.TXT")) == "hello from the sd card\r\n", sorted(names))
    check("mcmd: DEL and REN reach the SD folder", "GONE.TXT" not in names and "OLD.TXT" not in names
          and rd(os.path.join(dos, "RENAMED.TXT")) == "old\r\n", sorted(names))
    check("mcmd: a long name keeps its name when DOS changes it", rd(os.path.join(dos, "A Long Name.txt")) == "long\r\n" * 400 + "appended\r\n"
          and not any(n.endswith(".~mc") for n in names), sorted(names))
    check("mcmd: the scratch file is gone", not os.path.exists(os.path.join(sd, "pkg", "mcmd", "cdrive.tmp")))

    out, scr = dos_run(sd, "mcmd\ncputest > r.txt\rbiostest >> r.txt\rdosfile >> r.txt\rgfxtest >> r.txt\rb800\rmcmd exit\r")
    r = rd(os.path.join(dos, "R.TXT"))
    check("mcmd: 8086/80186 instructions", "CPU OK" in r, r)
    check("mcmd: BIOS calls (INT 10h, 11h, 12h, 16h, 1Ah)", " col=8" in r and "INT12=256" in r and "VIDEO=32" in r
          and "YEAR=20" in r and "KBD FLAGS OK" in r, r)
    check("mcmd: DOS file calls", "DOS FILE OK" in r and os.path.exists(os.path.join(dos, "DOSTEST.DAT")), r)
    check("mcmd: CGA graphics pixels", "GFX OK" in r, r)
    check("mcmd: direct B800 writes", "B800 READBACK OK" in scr and "DIRECT-B800" in scr, scr)

    open(os.path.join(sd, "bin", "settings", "mcmd.keys"), "a").write("F10 exit\n")
    out, scr = dos_run(sd, "mcmd\necho before f10\r\x1b[21~echo never\r")
    check("mcmd: the key map (F10 exit)", "back in Calc-IDE" in out and "before f10" in scr and "never" not in scr, scr)
    out = grid_run(sd, "settings mcmd\n")
    check("settings: MCMD page with live rows and buttons", "PSRAM" in out and "8192 KB, using 256" in out
          and "Guest RAM KB" in out and "C: folder" in out and "Test PSRAM" in out and "[ Enter ]" in out, out)
    out = run(sd, "mcmd test\n")
    check("mcmd test: the PSRAM", "PSRAM test passed" in out, out[-300:])


def main():
    work = tempfile.mkdtemp(prefix="calcide-v06-")
    try:
        test_pipes(work)
        test_settings(work)
        test_rollback(work)
        test_packages(work)
        test_061(work)
        test_062(work)
        test_063(work)
        test_064(work)
        test_065(work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("%d failed" % len(fails) if fails else "all passed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""0.6, 0.61, 0.62 and 0.63 on the PC build: shell pipes, redirection and scripts, the settings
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
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("%d failed" % len(fails) if fails else "all passed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())

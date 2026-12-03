#!/usr/bin/env python3
"""0.6 on the PC build: shell pipes, redirection and scripts, the settings
move to /bin/settings, update rollback (trial starts), and the mqtt
package against a tiny local broker."""
import os
import shutil
import subprocess
import sys
import tempfile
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


def main():
    work = tempfile.mkdtemp(prefix="calcide-v06-")
    try:
        test_pipes(work)
        test_settings(work)
        test_rollback(work)
        test_packages(work)
        test_061(work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("%d failed" % len(fails) if fails else "all passed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())

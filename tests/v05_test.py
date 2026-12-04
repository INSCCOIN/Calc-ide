#!/usr/bin/env python3
"""0.5 on the PC build: the network clock (date, NTP), the package manager
(pkg), firmware update (update) and the web IDE (httpd /api/compile, run,
out, key, stop). Everything runs against local servers on 127.0.0.1."""
import hashlib
import json
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from net_test import ROOT, check, fails, free_port, run, serve, start_server  # noqa: E402


def env_run(sd, script, extra, timeout=60):
    env = dict(os.environ, CALCIDE_ROOT=sd, CALCIDE_BATCH="1", **extra)
    p = subprocess.run([os.path.join(ROOT, "build-host", "calcide")], input=script.encode(), env=env,
                       capture_output=True, timeout=timeout)
    return p.stdout.decode("utf-8", "replace")


# ---- a tiny NTP server --------------------------------------------------

NTP_TIME = 1893553445          # 2030-01-02 03:04:05 UTC


def ntp_server(port):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", port))

    def loop():
        while True:
            data, addr = s.recvfrom(512)
            if len(data) < 48:
                continue
            secs = NTP_TIME + 2208988800
            reply = bytearray(48)
            reply[0] = 0x24          # version 4, server
            reply[1] = 2             # stratum
            reply[40:44] = struct.pack(">I", secs)
            s.sendto(bytes(reply), addr)
    threading.Thread(target=loop, daemon=True).start()


def test_clock(work):
    sd = os.path.join(work, "sd-clock")
    os.makedirs(sd)
    port = free_port()
    ntp_server(port)
    out = env_run(sd, "date\n", {"CALCIDE_NOCLOCK": "1"})
    check("date: not set", "The time is not set" in out, out)
    out = env_run(sd, f"net set ntp_server 127.0.0.1:{port}\ndate sync\ndate utc\n", {"CALCIDE_NOCLOCK": "1"})
    check("date sync (NTP)", "2030-01-02 03:04:0" in out and "UTC" in out, out)
    out = env_run(sd, f"net set timezone -5\nnet set dst us\ndate sync\n", {"CALCIDE_NOCLOCK": "1"})
    check("date: time zone", "2030-01-01 22:04:0" in out and "UTC-5" in out, out)
    out = env_run(sd, "date set 2026-07-04 12:30\ndate utc\n", {"CALCIDE_NOCLOCK": "1"})
    check("date set + US summer time", "2026-07-04 16:30:0" in out and "summer time" in out, out)
    out = env_run(sd, "date set 2026-12-24 08:00:00\ndate utc\n", {"CALCIDE_NOCLOCK": "1"})
    check("date set, winter", "2026-12-24 13:00:00" in out, out)
    out = env_run(sd, "net set timezone +25\n", {})
    check("bad time zone refused", "bad value" in out, out)
    # C programs see the clock
    src = ('#include <stdio.h>\nint main(void){int v[8];char s[20];\n'
           'if(!date_now(v)){printf("no clock\\n");return 1;}\ndate_str(s);\n'
           'printf("year %d mon %d day %d wday %d [%s] t=%d\\n",v[0],v[1],v[2],v[6],s,time(0));return 0;}\n')
    open(os.path.join(sd, "clk.c"), "w").write(src)
    out = env_run(sd, f"net set timezone 0\nnet set dst none\nnet set ntp_server 127.0.0.1:{port}\ndate sync\nrun clk.c\n",
                  {"CALCIDE_NOCLOCK": "1"})
    check("C: date_now/date_str/time", "year 2030 mon 1 day 2 wday 3 [2030-01-02 03:04:0" in out and "t=18935534" in out, out)
    out = env_run(sd, "run clk.c\n", {"CALCIDE_NOCLOCK": "1"})
    check("C: no clock", "no clock" in out, out)


# ---- pkg ----------------------------------------------------------------

def write_pkg(repo, name, version, desc, files, run=None, needs=None):
    d = os.path.join(repo, name)
    os.makedirs(d, exist_ok=True)
    for f, text in files.items():
        os.makedirs(os.path.dirname(os.path.join(d, f)), exist_ok=True)
        open(os.path.join(d, f), "w").write(text)
    block = [f"name: {name}", f"version: {version}", f"desc: {desc}", "files: " + " ".join(files)]
    if run:
        block.append(f"run: {run}")
    if needs:
        block.append(f"needs: {needs}")
    return "\n".join(block) + "\n\n"


def test_pkg(work):
    www = os.path.join(work, "www")
    repo = os.path.join(www, "pkg")
    os.makedirs(repo)
    hello1 = '#include <stdio.h>\nint main(void){printf("hello pkg v1\\n");return 0;}\n'
    hello2 = '#include <stdio.h>\nint main(void){printf("hello pkg v2\\n");return 0;}\n'

    def index(hello_ver):
        return ("# test index\n\n" +
                write_pkg(repo, "libdata", "1.0", "data files", {"words.txt": "apple\nbanana\n", "sub/more.txt": "x\n"}) +
                write_pkg(repo, "hello", hello_ver, "says hello", {"hello.c": hello1 if hello_ver == "1.0" else hello2},
                          run="hello.c", needs="libdata") +
                "name: ../evil\nversion: 1\nfiles: x\n\n" +
                "name: sneaky\nversion: 1\ndesc: bad file names are dropped\nfiles: ../../x /etc/passwd ok.txt\n\n")
    open(os.path.join(repo, "sneaky_ok"), "w").write("")
    os.makedirs(os.path.join(repo, "sneaky"), exist_ok=True)
    open(os.path.join(repo, "sneaky", "ok.txt"), "w").write("fine\n")
    open(os.path.join(repo, "index.txt"), "w").write(index("1.0"))
    port = free_port()
    serve(www, port)
    sd = os.path.join(work, "sd-pkg")
    os.makedirs(sd)
    base = f"http://127.0.0.1:{port}/pkg"
    out = run(sd, f"net set pkg_repo {base}\npkg update\npkg list\npkg info hello\n")
    check("pkg update", "3 packages" in out, out)
    check("pkg list", "hello" in out and "libdata" in out and "evil" not in out, out)
    check("pkg info", "needs: libdata" in out and "not installed" in out, out)
    out = run(sd, "pkg install hello\nhello\npkg installed\n")
    check("pkg install (with needs)", "hello needs libdata" in out and "type 'hello' to run it" in out, out)
    check("pkg: runs by name", "hello pkg v1" in out, out)
    check("pkg: files in place", open(os.path.join(sd, "pkg", "libdata", "sub", "more.txt")).read() == "x\n")
    check("pkg installed list", "* hello" in out and "* libdata" in out and "2 packages," in out and (" KB" in out or " B " in out), out)
    out = run(sd, "pkg install sneaky\n")
    check("pkg: unsafe names dropped", os.path.exists(os.path.join(sd, "pkg", "sneaky", "ok.txt")) and
          not os.path.exists(os.path.join(sd, "x")), out)
    open(os.path.join(repo, "index.txt"), "w").write(index("1.1"))
    out = run(sd, "pkg update\npkg upgrade\nhello\n")
    check("pkg update shows upgrades", "hello 1.0 -> 1.1" in out, out)
    check("pkg upgrade", "installing hello 1.1" in out and "hello pkg v2" in out, out)
    out = run(sd, "pkg remove hello\nn\npkg installed\n")
    check("pkg remove asks, n keeps it", "Remove hello 1.1 (" in out and "[y/N]" in out and "kept hello" in out and
          os.path.exists(os.path.join(sd, "pkg", "hello")), out)
    out = run(sd, "pkg remove libdata\nn\n")
    check("pkg remove: notes what needs it", "note: hello needs libdata" in out, out)
    out = run(sd, "pkg remove hello\ny\nhello\npkg installed\n")
    check("pkg remove asks, y removes", "removed hello" in out and "unknown command: hello" in out, out)
    out = run(sd, "pkg install hello\npkg remove -y hello\nhello\npkg installed\n")
    check("pkg remove", "removed hello" in out and "unknown command: hello" in out and
          not os.path.exists(os.path.join(sd, "pkg", "hello")), out)
    out = run(sd, "pkg install nosuch\n")
    check("pkg: unknown package", "no package called nosuch" in out, out)
    out = run(sd, "pkg search bana\npkg search data\n")
    check("pkg search", "libdata" in out, out)
    # the real repository's packages compile
    real = os.path.join(ROOT, "pkg")
    r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "make_pkg_index.py"), "--check"], capture_output=True, text=True)
    check("pkg/index.txt up to date", r.returncode == 0, r.stderr)
    sd2 = os.path.join(work, "sd-pkg2")
    shutil.copytree(real, os.path.join(sd2, "pkg"))
    os.makedirs(os.path.join(sd2, "include"), exist_ok=True)
    for name in os.listdir(real):       # headers of packages others need, as pkg install puts them
        d = os.path.join(real, name)
        if os.path.isdir(d):
            for f in os.listdir(d):
                if f.endswith(".h"):
                    shutil.copy(os.path.join(d, f), os.path.join(sd2, "include", f))
    for name in sorted(os.listdir(real)):
        d = os.path.join(real, name)
        if not os.path.isdir(d):
            continue
        for f in os.listdir(d):
            if f.endswith(".c"):
                out = run(sd2, f"cc /pkg/{name}/{f}\n")
                check(f"repo package {name}/{f} compiles", "ok, " in out and "error" not in out, out)


# ---- update ---------------------------------------------------------------

def test_update(work):
    www = os.path.join(work, "www-upd")
    os.makedirs(www)
    image = os.urandom(5000) + b"CALCIDE TEST IMAGE"
    open(os.path.join(www, "calcide-9.9-pc.bin"), "wb").write(image)
    sha = hashlib.sha256(image).hexdigest()
    port = free_port()
    serve(www, port)
    sd = os.path.join(work, "sd-upd")
    os.makedirs(sd)
    url = f"http://127.0.0.1:{port}"

    def latest(version, size, digest):
        open(os.path.join(www, "latest.txt"), "w").write(
            f"# test\nversion {version}\nnotes A test release\n"
            f"file rp2350w calcide-{version}-rp2350w.bin 1 00\n"
            f"file pc calcide-9.9-pc.bin {size} {digest}\n")
    latest("9.9", len(image), sha)
    out = run(sd, f"net set update_url {url}\nupdate check\n")
    check("update check", "CalcIDE 9.9 is available" in out and "A test release" in out, out)
    fw = os.path.join(work, "fw.bin")
    out = env_run(sd, "update -y\n", {"CALCIDE_FW_OUT": fw})
    check("update downloads and installs", os.path.exists(fw) and open(fw, "rb").read() == image, out)
    check("update keeps the file", os.path.exists(os.path.join(sd, "bin", "update", "calcide-9.9-pc.bin")), out)
    latest("9.9", len(image), "0" * 64)
    out = env_run(sd, "update -y\n", {"CALCIDE_FW_OUT": fw + "2"})
    check("update: bad checksum refused", "checksum does not match" in out and not os.path.exists(fw + "2"), out)
    latest("9.9", len(image) + 1, sha)
    out = run(sd, "update -y\n")
    check("update: bad size refused", "wrong size" in out, out)
    latest("0.1", len(image), sha)
    out = run(sd, "update\n")
    check("update: up to date", "You have the newest version" in out, out)
    out = run(sd, "net set update_url http://127.0.0.1:1\nupdate check\n")
    check("update: server down", "update:" in out, out)


# ---- web IDE ----------------------------------------------------------------

def test_web_ide(work):
    sd = os.path.join(work, "sd-ide")
    os.makedirs(sd)
    port = free_port()
    p, pin = start_server(sd, f"httpd {port}")
    base = f"http://127.0.0.1:{port}"

    def call(method, path, body=None):
        req = urllib.request.Request(base + path, data=body, method=method, headers={"X-PIN": pin or ""})
        try:
            with urllib.request.urlopen(req, timeout=10) as r:
                return r.status, r.read().decode()
        except urllib.error.HTTPError as e:
            return e.code, e.read().decode()

    def q(path):
        return "?p=" + urllib.parse.quote(path)

    def wait_run(n, limit=20):
        since, text, last = 0, "", None
        end = time.time() + limit
        while time.time() < end:
            st, body = call("GET", f"/api/out?since={since}")
            last = json.loads(body)
            if last["run"] >= n:
                text += last["text"]
                since = last["next"]
                if not last["running"] and not last["more"]:
                    return text, last
            time.sleep(0.1)
        return text, last

    try:
        check("web IDE: page", "runProg" in call("GET", "/")[1])
        good = '#include <stdio.h>\nint main(void){char s[40];printf("name? ");fgets(s,40,stdin);printf("hi %s",s);return 3;}\n'
        call("PUT", "/api/put" + q("/hi.c"), good.encode())
        st, body = call("POST", "/api/compile" + q("/hi.c"))
        r = json.loads(body)
        check("web IDE: compile ok", st == 200 and r["ok"] == 1 and "ok, " in r["out"], body)
        bad = '#include <stdio.h>\nint main(void)\n{\n    int x = ;\n    return 0;\n}\n'
        call("PUT", "/api/put" + q("/bad.c"), bad.encode())
        r = json.loads(call("POST", "/api/compile" + q("/bad.c"))[1])
        check("web IDE: compile error and line", r["ok"] == 0 and r["line"] == 4 and "error" in r["out"], r)
        st, n = call("POST", "/api/run" + q("/hi.c"))
        check("web IDE: run started", st == 200 and n.strip().isdigit(), n)
        time.sleep(0.5)
        st, body = call("GET", "/api/ls" + q("/"))
        check("web IDE: busy while running", st == 503, (st, body))
        call("POST", "/api/key?t=" + urllib.parse.quote("Ada\n"))
        text, last = wait_run(int(n))
        check("web IDE: output and input", "name? " in text and "hi Ada" in text and last["rc"] == 3, (text, last))
        loop = '#include <stdio.h>\nint main(void){int i=0;for(;;){if(i++%100000==0)printf(".");}return 0;}\n'
        call("PUT", "/api/put" + q("/loop.c"), loop.encode())
        st, n = call("POST", "/api/run" + q("/loop.c"))
        time.sleep(1.0)
        st, body = call("GET", "/api/out?since=0")
        check("web IDE: running", json.loads(body)["running"] == 1, body)
        call("POST", "/api/stop")
        text, last = wait_run(int(n))
        check("web IDE: stop", last and last["running"] == 0 and "break" in text, (text[-200:], last))
        st, n = call("POST", "/api/run" + q("/bad.c"))
        text, last = wait_run(int(n))
        check("web IDE: run with a compile error", last["rc"] == -1 and "error" in text, (text, last))
        st, body = call("GET", "/api/ls" + q("/"))
        check("web IDE: idle again", st == 200, (st, body))
    finally:
        p.kill()
        p.wait()


def main():
    work = tempfile.mkdtemp(prefix="calcide-05-")
    try:
        test_clock(work)
        test_pkg(work)
        test_update(work)
        test_web_ide(work)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print(f"{len(fails)} failed")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())

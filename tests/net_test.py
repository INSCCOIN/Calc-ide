#!/usr/bin/env python3
"""Networking on the PC build: wget (HTTP, chunked, redirects, speed limit,
HTTPS with certificate checks), the web file manager and wireless xfer.

The PC build uses the PC's own network, so this runs a local web server and
talks to CalcIDE over 127.0.0.1. HTTPS needs openssl; it is skipped without.
"""
import http.server
import json
import os
import shutil
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IDE = os.path.join(ROOT, "build-host", "calcide")
sys.path.insert(0, os.path.join(ROOT, "tools"))
import calcxfer  # noqa: E402

fails = []


def check(name, ok, detail=""):
    print(("PASS " if ok else "FAIL ") + name + ("" if ok else "  " + str(detail)[:400]))
    if not ok:
        fails.append(name)


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


class Handler(http.server.SimpleHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        if self.path == "/chunked":
            self.send_response(200)
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            for part in [b"hello ", b"chunked ", b"world\n"]:
                self.wfile.write(b"%x\r\n%s\r\n" % (len(part), part))
            self.wfile.write(b"0\r\n\r\n")
            return
        if self.path == "/redir":
            self.send_response(302)
            self.send_header("Location", "/dir/hello.c")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if self.path.startswith("/user/repo/"):          # stands in for raw.githubusercontent.com
            self.path = "/dir/" + self.path.split("/")[-1]
        return super().do_GET()

    def translate_path(self, path):
        return os.path.join(self.server.www, path.lstrip("/").split("?")[0])

    def log_message(self, *a):
        pass


def serve(www, port, tls=None):
    s = http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler)
    s.www = www
    if tls:
        c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        c.load_cert_chain(*tls)
        s.socket = c.wrap_socket(s.socket, server_side=True)
    threading.Thread(target=s.serve_forever, daemon=True).start()
    return s


def run(sd, script, timeout=60):
    env = dict(os.environ, CALCIDE_ROOT=sd, CALCIDE_BATCH="1")
    p = subprocess.run([IDE], input=script.encode(), env=env, capture_output=True, timeout=timeout)
    return p.stdout.decode("utf-8", "replace")


def start_server(sd, cmd):
    """a long-running command (httpd, xfer wifi); returns (proc, pin)"""
    env = dict(os.environ, CALCIDE_ROOT=sd, CALCIDE_BATCH="1")
    p = subprocess.Popen([IDE], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
    p.stdin.write((cmd + "\n").encode())
    p.stdin.flush()                                   # stdin stays open: the server keeps running
    out = b""
    end = time.time() + 10
    while time.time() < end and b"PIN" not in out:
        out += os.read(p.stdout.fileno(), 4096)
    pin = None
    for line in out.decode().splitlines():
        if "PIN" in line:
            pin = line.split()[-1]
    time.sleep(0.3)
    return p, pin


def make_pki(d):
    def sh(*a):
        subprocess.run(a, cwd=d, check=True, capture_output=True)
    sh("openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:P-256", "-nodes",
       "-keyout", "ca.key", "-out", "ca.pem", "-days", "30", "-subj", "/CN=CalcIDE Test CA")
    sh("openssl", "req", "-newkey", "rsa:2048", "-nodes", "-keyout", "srv.key", "-out", "srv.csr", "-subj", "/CN=localhost")
    open(os.path.join(d, "ext"), "w").write("subjectAltName=DNS:localhost\nbasicConstraints=CA:FALSE\n")
    sh("openssl", "x509", "-req", "-in", "srv.csr", "-CA", "ca.pem", "-CAkey", "ca.key", "-CAcreateserial",
       "-out", "srv.pem", "-days", "30", "-extfile", "ext")


def main():
    work = tempfile.mkdtemp(prefix="calcide-net-")
    www, sd = os.path.join(work, "www"), os.path.join(work, "sd")
    os.makedirs(os.path.join(www, "dir"))
    os.makedirs(sd)
    big = os.urandom(300000)
    open(os.path.join(www, "big.bin"), "wb").write(big)
    open(os.path.join(www, "dir", "hello.c"), "w").write('int main(){puts("from the web");}\n')
    port = free_port()
    serve(www, port)
    base = "http://127.0.0.1:%d" % port

    # --- settings, wifi, ping -------------------------------------------
    out = run(sd, "wifi\nwifi join HomeNet secret\nwifi saved\nwifi join Bad wrong\nnet set download_limit 0\nnet\nping 127.0.0.1 -c 2\n")
    check("wifi status", "address:  127.0.0.1" in out, out)
    check("wifi join saves", 'saved in /bin/wireless/networks.cfg' in out and " 1 HomeNet" in out, out)
    nets = open(os.path.join(sd, "bin", "wireless", "networks.cfg")).read()
    check("networks.cfg", '"HomeNet" "secret"' in nets and "Bad" not in nets, nets)
    check("wrong password", "wrong Wi-Fi password" in out, out)
    cfg = open(os.path.join(sd, "bin", "wireless", "net.cfg")).read()
    check("net.cfg written", "download_limit = 0" in cfg, cfg)
    check("certs installed", os.path.exists(os.path.join(sd, "bin", "wireless", "certs.pem")))
    check("ping", "2 received" in out or "ICMP is not allowed" in out, out)

    # --- wget -----------------------------------------------------------
    out = run(sd, "wget %s/big.bin\nwget %s/chunked c.txt\nwget %s/redir r.c\nwget %s/nope.txt\nwget 127.0.0.1:%d/dir/hello.c -\n"
              % (base, base, base, base, port))
    check("wget file", open(os.path.join(sd, "big.bin"), "rb").read() == big, out)
    check("wget chunked", open(os.path.join(sd, "c.txt")).read() == "hello chunked world\n", out)
    check("wget redirect", "from the web" in open(os.path.join(sd, "r.c")).read(), out)
    check("wget 404", "server answered 404" in out and not os.path.exists(os.path.join(sd, "nope.txt")), out)
    check("wget to screen", 'puts("from the web")' in out, out)
    check("no .part left", not any(f.endswith(".part") for f in os.listdir(sd)), os.listdir(sd))

    t0 = time.time()
    run(sd, "net set download_limit 100\nwget -q %s/big.bin slow.bin\nnet set download_limit 2048\n" % base)
    dt = time.time() - t0
    check("speed limit (300 KB at 100 KB/s)", 2.5 < dt < 8 and open(os.path.join(sd, "slow.bin"), "rb").read() == big, dt)

    out = run(sd, "net set github_branch dev\nwget gh:user/repo/hello.c\nnet set github_branch HEAD\n")
    check("gh: shortcut", "https://raw.githubusercontent.com/user/repo/dev/hello.c" in out, out)

    # --- HTTPS ----------------------------------------------------------
    if shutil.which("openssl") and "HTTPS is not in this build" not in run(sd, "wget https://localhost:1/x\n"):
        pki = os.path.join(work, "pki")
        os.makedirs(pki)
        make_pki(pki)
        tport = free_port()
        serve(www, tport, (os.path.join(pki, "srv.pem"), os.path.join(pki, "srv.key")))
        out = run(sd, "wget https://localhost:%d/dir/hello.c t1.c\n" % tport)
        check("https untrusted refused", "unknown issuer" in out and not os.path.exists(os.path.join(sd, "t1.c")), out)
        with open(os.path.join(sd, "bin", "wireless", "certs.pem"), "a") as f:
            f.write(open(os.path.join(pki, "ca.pem")).read())
        out = run(sd, "net reload\nwget https://localhost:%d/big.bin t2.bin\nwget https://127.0.0.1:%d/dir/hello.c t3.c\n" % (tport, tport))
        check("https trusted", os.path.exists(os.path.join(sd, "t2.bin")) and open(os.path.join(sd, "t2.bin"), "rb").read() == big, out)
        check("https wrong host refused", "different host name" in out and not os.path.exists(os.path.join(sd, "t3.c")), out)
    else:
        print("SKIP https (no openssl, or no TLS in this build)")

    # --- C programs -----------------------------------------------------
    eport, uport = free_port(), free_port()

    def tcp_echo():
        srv = socket.socket()
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        srv.bind(("127.0.0.1", eport))
        srv.listen(1)
        c, _ = srv.accept()
        f = c.makefile("rwb")
        for line in f:
            f.write(b"echo: " + line)
            f.flush()
        c.close()

    def udp_echo():
        u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        u.bind(("127.0.0.1", uport))
        d, a = u.recvfrom(100)
        u.sendto(d.upper(), a)

    threading.Thread(target=tcp_echo, daemon=True).start()
    threading.Thread(target=udp_echo, daemon=True).start()
    time.sleep(0.2)
    prog = r"""
#include <stdio.h>
char buf[400], from[24], err[100];
int main() {
    int h, n, u;
    printf("up=%%d\n", wifi_up());
    n = http_get_str("http://127.0.0.1:%(port)d/dir/hello.c", buf, sizeof(buf));
    printf("str=%%d [%%s]\n", n, buf);
    printf("get=%%d\n", http_get("http://127.0.0.1:%(port)d/big.bin", "/fromc.bin"));
    printf("404=%%d\n", http_get_str("http://127.0.0.1:%(port)d/missing", buf, sizeof(buf)));
    h = net_connect("127.0.0.1", %(eport)d);
    net_puts(h, "hi there\n");
    n = net_gets(h, buf, sizeof(buf), 3000);
    printf("tcp=%%d [%%s]\n", n, buf);
    net_close(h);
    u = udp_open(0);
    udp_send(u, "127.0.0.1", %(uport)d, "quiet", 5);
    n = udp_recv(u, buf, sizeof(buf) - 1, 3000, from);
    buf[n > 0 ? n : 0] = 0;
    printf("udp=%%d [%%s] from 127.0.0.1:%%d\n", n, buf, strstr(from, "127.0.0.1:") == from);
    h = net_connect("no.such.host.invalid", 80);
    net_error(err, sizeof(err));
    printf("bad=%%d [%%s]\n", h < 0, err);
    return 0;
}
""" % {"port": port, "eport": eport, "uport": uport}
    open(os.path.join(sd, "nett.c"), "w").write(prog)
    out = run(sd, "run nett.c\n")
    check("C: wifi_up", "up=1" in out, out)
    check("C: http_get_str", 'str=34 [int main(){puts("from the web");}' in out, out)
    check("C: http_get to file", "get=200" in out and open(os.path.join(sd, "fromc.bin"), "rb").read() == big, out)
    check("C: http status", "404=-404" in out, out)
    check("C: tcp net_puts/net_gets", "tcp=14 [echo: hi there]" in out, out)
    check("C: udp", "udp=5 [QUIET] from 127.0.0.1:1" in out, out)
    check("C: net_error", "bad=1 [host not found]" in out, out)

    # --- web file manager -----------------------------------------------
    hport = free_port()
    p, pin = start_server(sd, "httpd %d" % hport)
    try:
        check("httpd PIN shown", pin is not None and len(pin) == 6, pin)
        u = "http://127.0.0.1:%d" % hport

        def req(path, method="GET", data=None, key=pin):
            r = urllib.request.Request(u + path, data=data, method=method)
            if key:
                r.add_header("X-PIN", key)
            try:
                with urllib.request.urlopen(r, timeout=10) as resp:
                    return resp.status, resp.read(), resp.headers
            except urllib.error.HTTPError as e:
                return e.code, e.read(), e.headers

        q = urllib.parse.quote
        st, body, _ = req("/", key=None)
        check("httpd page", st == 200 and b"PicoCalc" in body, st)
        check("httpd no PIN", req("/api/ls?p=/", key=None)[0] == 401)
        check("httpd wrong PIN", req("/api/ls?p=/", key="000000")[0] == 401)
        st, body, _ = req("/api/ls?p=/")
        names = [i["n"] for i in json.loads(body)["items"]] if st == 200 else []
        check("httpd ls", "big.bin" in names, body)
        check("httpd mkdir", req("/api/mkdir?p=" + q("/web dir"), "POST")[0] == 200)
        check("httpd upload", req("/api/put?p=" + q("/web dir/up.bin"), "PUT", big)[0] == 200)
        check("httpd upload landed", open(os.path.join(sd, "web dir", "up.bin"), "rb").read() == big)
        st, body, hdr = req("/api/get?p=%s&k=%s&dl=1" % (q("/web dir/up.bin"), pin), key=None)
        check("httpd download", st == 200 and body == big and "attachment" in (hdr.get("Content-Disposition") or ""), st)
        check("httpd rename", req("/api/mv?p=%s&to=%s" % (q("/web dir/up.bin"), q("/web dir/m.bin")), "POST")[0] == 200
              and os.path.exists(os.path.join(sd, "web dir", "m.bin")))
        check("httpd no escape", req("/api/get?p=" + q("/../../etc/passwd"))[0] in (400, 404))
        check("httpd root kept", req("/api/rm?p=" + q("/"), "POST")[0] == 400 and os.path.exists(os.path.join(sd, "big.bin")))
        check("httpd delete folder", req("/api/rm?p=" + q("/web dir"), "POST")[0] == 200 and not os.path.exists(os.path.join(sd, "web dir")))
    finally:
        p.kill()

    # --- wireless xfer --------------------------------------------------
    run(sd, "net set xfer_port %d\n" % free_port())
    xport = int([l for l in open(os.path.join(sd, "bin", "wireless", "net.cfg")) if l.startswith("xfer_port")][0].split("=")[1])
    p, pin = start_server(sd, "xfer wifi")
    try:
        try:
            calcxfer.Calc(calcxfer.Port("wifi:127.0.0.1:%d" % xport, pin="111111")).hello()
            check("xfer wrong PIN refused", False, "accepted")
        except (IOError, OSError) as e:
            check("xfer wrong PIN refused", "PIN" in str(e), e)
        c = calcxfer.Calc(calcxfer.Port("wifi:127.0.0.1:%d" % xport, pin=pin))
        check("xfer hello", c.hello().startswith("OK CalcIDE"))
        c.put("/x.bin", big)
        check("xfer put", open(os.path.join(sd, "x.bin"), "rb").read() == big)
        check("xfer get", c.get("/x.bin") == big)
        check("xfer ls", any(n == "x.bin" for _, _, n in c.ls("/")))
        c.bye()
    finally:
        p.kill()

    shutil.rmtree(work, ignore_errors=True)
    print("%d failed" % len(fails))
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()

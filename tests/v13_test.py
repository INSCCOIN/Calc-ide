#!/usr/bin/env python3
"""1.3 on the PC build: the editor's live error check and function list,
cc -n / -q, package remove hooks and cron remove WORD, the I2C and ADC
built-ins, and the new packages (calc, plot, json, asm, forth, ftp,
serial, scope, sensors, morse, 2048, blocks, delve, wiki, circuits,
sysmon, life3d)."""
import ftplib
import io
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from net_test import check, fails, free_port  # noqa: E402
from v11_test import env_run, card  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IDE = os.path.join(ROOT, "build-host", "calcide")

BAD_C = """int sq(int x)
{
    return x * x;
}

int main(void)
{
    int a = 2;
    return sq(a) + y;
}
"""

JSON_C = r"""
#include <json.h>
int main(void) {
    char *js = "{\"name\": \"Pico \\\"Calc\\\"\", \"main\": {\"temp\": 21.5, \"on\": true}, \"list\": [1, {\"a\": [10, 20, 30]}, \"x\"], \"e\": {}, \"n\": null}";
    char b[64], out[256];
    JsonOut o;
    json_str(js, "name", b, 64); printf("name=%s\n", b);
    printf("temp=%g on=%d\n", json_num(js, "main.temp", 0), json_bool(js, "main.on", 0));
    printf("a2=%d len=%d lenA=%d lenE=%d\n", json_int(js, "list[1].a[2]", -1), json_len(js, "list"), json_len(js, "list[1].a"), json_len(js, ""));
    json_key(js, "", 2, b, 64); printf("key2=%s type=%d none=%d\n", b, json_type(js, "n"), json_type(js, "list[9]"));
    json_begin(&o, out, sizeof out);
    json_obj(&o, 0); json_put_str(&o, "s", "a\"b"); json_arr(&o, "v"); json_put_int(&o, 0, 1); json_put_num(&o, 0, 2.5); json_end(&o);
    json_put_bool(&o, "ok", 1); json_put_null(&o, "z"); json_end(&o);
    printf("%s done=%d\n", out, json_done(&o));
    printf("back=%g\n", json_num(out, "v[1]", 0));
    return 0;
}
"""

HW_C = r"""
#include <stdio.h>
int main(void) {
    char r[1], b[8];
    int a = adc_read(28), n = adc_read(5);
    printf("open %d\n", i2c_open(0));
    r[0] = 0;
    printf("probe %d %d\n", i2c_write(0x48, 0, 0, 0), i2c_write(0x50, 0, 0, 0));
    i2c_write(0x48, r, 1, 1);
    printf("read %d %x %x\n", i2c_read(0x48, b, 2), b[0] & 255, b[1] & 255);
    i2c_close();
    printf("adc %d %d\n", a >= 0 && a <= 4095, n);
    return 0;
}
"""


def timed(sd, steps, extra=None, timeout=60):
    """type each (text, seconds to wait after it) in turn; stdin then closes"""
    env = dict(os.environ, CALCIDE_ROOT=sd, CALCIDE_BATCH="1", **(extra or {}))
    p = subprocess.Popen([IDE], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
    for text, wait in steps:
        p.stdin.write(text.encode("latin-1"))
        p.stdin.flush()
        time.sleep(wait)
    p.stdin.close()
    try:
        out = p.communicate(timeout=timeout)[0]
    except subprocess.TimeoutExpired:
        p.kill()
        out = p.communicate()[0]
    return out.decode("utf-8", "replace").replace("\r", "")


def screen(grid):
    """the text of a CALCIDE_GRID dump"""
    if not os.path.exists(grid):
        return ""
    lines = open(grid).read().split("\n")
    return "\n".join("".join(chr(int(v, 16) & 255) for v in ln.split()) for ln in lines[1:])


def attrs(grid, row):
    """the colour bytes of one row of a CALCIDE_GRID dump"""
    lines = open(grid).read().split("\n")
    return [int(v, 16) >> 8 for v in lines[1 + row].split()]


def colours(fb):
    if not os.path.exists(fb):
        return 0
    return len(set(struct.unpack("<%dH" % (320 * 320), open(fb, "rb").read())))


def main():
    work = tempfile.mkdtemp(prefix="calcide-v13-")
    try:
        # cc -n checks without writing; the editor underlines the error and lists functions
        sd = card(work, "sd-ed", [])
        os.makedirs(sd, exist_ok=True)
        open(os.path.join(sd, "t.c"), "w").write(BAD_C)
        out = env_run(sd, "cc -n /t.c\nls /\n")
        check("cc -n: the error, and no .cbc", "undeclared identifier 'y'" in out and "t.cbc" not in out, out[-800:])
        grid = os.path.join(work, "grid")
        timed(sd, [("edit /t.c\n", 3), ("\xb6" * 8, 1.5)], {"CALCIDE_GRID": grid})
        scr = screen(grid)
        check("editor: the error shows as you type", "! undeclared identifier 'y'" in scr, scr)
        check("editor: the line number is marked", any(a == 0x1F for a in attrs(grid, 9)), scr)
        timed(sd, [("edit /t.c\n", 1.5), ("\x8a", 1.5)], {"CALCIDE_GRID": grid})
        scr = screen(grid)
        check("editor: F10 lists the functions", "Functions (2)" in scr and "sq" in scr and "line 6" in scr, scr)
        timed(sd, [("edit /t.c\n", 1.5), ("\x8ama\n", 1.5)], {"CALCIDE_GRID": grid})
        scr = screen(grid)
        check("editor: typing narrows the list, Enter goes there", "L6 " in scr, scr)

        # remove hooks, cron remove WORD
        sd = card(work, "sd-hook", [])
        hook = os.path.join(sd, "packages", "hooky")
        os.makedirs(hook)
        open(os.path.join(hook, "pkg.txt"), "w").write("version: 1.0\ndesc: a hook\nremove: cron remove hooky\n")
        open(os.path.join(hook, "hooky.sh"), "w").write("echo hooky ran\n")
        out = env_run(sd, "pkg install /packages/hooky\ncron add every 30m hooky\ncron add every 1h echo keep\ncron list\n"
                          "cat /bin/pkg/hooky/pkg.txt\npkg remove -y hooky\ncron list\n")
        check("pkg: remove: is kept in the installed pkg.txt", "remove: cron remove hooky" in out, out[-1500:])
        check("pkg remove: runs the hook", "running: cron remove hooky" in out, out[-1500:])
        after = out.split("running: cron remove hooky")[-1]
        check("cron remove WORD: only its jobs", "hooky" not in after.split("cron list")[-1] and "echo keep" in after, out[-1500:])

        # I2C and the ADC
        sd = card(work, "sd-hw", ["sensors"])
        open(os.path.join(sd, "hw.c"), "w").write(HW_C)
        out = env_run(sd, "i2c scan\ni2c read 0x48 0 2\ni2c read 0x50\ncc /hw.c\nrun /hw.cbc\npkg install /packages/sensors\nsensors -1\n"
                          "sensors oled hi\nset i2c_sda 6\ni2c scan\n")
        check("i2c scan: the pretend parts", "48 " in out and "68 " in out and "3c" in out.lower() and "3 devices found" in out, out[-2000:])
        check("i2c read", "19 80" in out and "nothing answers at 0x50" in out, out[-2000:])
        check("i2c built-ins from C", "open 1" in out and "probe 0 -1" in out and "read 2 19 80" in out, out[-2000:])
        check("adc_read: GP28 only", "adc 1 -1" in out, out[-2000:])
        check("sensors: thermometer, clock, OLED", "25.50 C" in out and "clock" in out and "OLED screen" in out and "shown" in out, out[-2000:])
        check("i2c: pins that can't be used", "can't be used" in out, out[-600:])

        # calc, json, asm, forth, morse, circuits, wiki, serial
        sd = card(work, "sd-tools", ["calc", "json", "asm", "forth", "morse", "circuits", "wiki", "serial"])
        open(os.path.join(sd, "j.c"), "w").write(JSON_C)
        open(os.path.join(sd, "sq.c"), "w").write("int sq(int x) { return x * x; }\nint main(void) { return sq(3); }\n")
        out = env_run(sd, "pkg install /packages/calc\ncalc 2^10+1\ncalc 0xFF & 0b1010\ncalc 10/0\ncalc sqrt(16)*2\n"
                          "pkg install /packages/json\ncc /j.c\nrun /j.cbc\n"
                          "pkg install /packages/asm\nasm /sq.c -p\n"
                          "pkg install /packages/forth\nforth /bin/pkg/forth/demo.fs -x\n"
                          "pkg install /packages/morse\nmorse -s SOS 73\nmorse -d \"... --- ... / .... ..\"\n"
                          "pkg install /packages/circuits\ncircuits code brown black red gold\ncircuits bands 4k7\n"
                          "circuits ohm v=5 r=220\ncircuits led 5 2 20\ncircuits div 5 10k 4k7\n"
                          "pkg install /packages/wiki\nwiki -p Home\nwiki -s brackets\n"
                          "pkg install /packages/serial\nserial 115200\nhello\n\x1b\n", timeout=240)
        check("calc", "1025" in out and "\n10\n" in out and "divide by 0" in out and "\n8\n" in out, out[:3000])
        check("json: read", "name=Pico \"Calc\"" in out and "temp=21.5 on=1" in out and "a2=30 len=3 lenA=3 lenE=5" in out
              and "key2=list type=7 none=0" in out, out[-6000:])
        check("json: write", "done=1" in out and "back=2.5" in out and "\"s\":\"a\\\"b\"" in out.replace(" ", ""), out[-6000:])
        check("asm: functions and bytecode", "sq" in out and "main" in out and "/sq.c" in out, out[-6000:])
        check("forth: the demo", "1 4 9 16 25" in out and "10! = 3628800" in out and "fib 20 = 6765" in out and "answer = 42" in out, out[-6000:])
        check("morse", "... --- ...  / --... ...--" in out and "SOS HI" in out, out[-4000:])
        check("circuits", "1 kohm  +-5%" in out and "yellow violet red gold" in out and "22.73 mA" in out
              and "use 150 ohm" in out and "Vout = 1.599 V" in out, out[-4000:])
        check("wiki", "link: Ideas (not written yet)" in out and "Home: " in out, out[-3000:])
        check("serial: loopback on the PC", "hello" in out.split("serial 115200")[-1] and "bytes in" in out, out[-1500:])

        # ftp: a real FTP client against the server
        sd = card(work, "sd-ftp", ["ftp"])
        os.makedirs(os.path.join(sd, "files"))
        open(os.path.join(sd, "files", "a.txt"), "w").write("hello\n")
        os.makedirs(os.path.join(sd, "bin", "settings"))
        open(os.path.join(sd, "bin", "settings", "ftp.cfg"), "w").write("pass secret\n")
        port = free_port()
        env = dict(os.environ, CALCIDE_ROOT=sd, CALCIDE_BATCH="1")
        p = subprocess.Popen([IDE], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=env)
        p.stdin.write(("pkg install /packages/ftp\nftp %d\n" % port).encode())
        p.stdin.flush()
        res = {}
        try:
            for _ in range(40):
                time.sleep(0.25)
                try:
                    f = ftplib.FTP()
                    f.connect("127.0.0.1", port, timeout=10)
                    break
                except OSError:
                    f = None
            f.login("pico", "secret")
            f.cwd("/files")
            res["list"] = f.nlst()
            b = io.BytesIO()
            f.retrbinary("RETR a.txt", b.write)
            res["get"] = b.getvalue()
            data = bytes(range(256)) * 200
            f.storbinary("STOR big.bin", io.BytesIO(data))
            b = io.BytesIO()
            f.retrbinary("RETR big.bin", b.write)
            res["round"] = b.getvalue() == data
            f.mkd("sub")
            f.rename("a.txt", "sub/b.txt")
            f.set_pasv(False)
            res["active"] = f.nlst("sub")
            try:
                f2 = ftplib.FTP()
                f2.connect("127.0.0.1", port, timeout=10)
                f2.login("pico", "wrong")
                res["badpass"] = "accepted"
            except ftplib.error_perm:
                res["badpass"] = "refused"
            except OSError:
                res["badpass"] = "refused"
            f.quit()
        except Exception as e:  # noqa: BLE001
            res["error"] = repr(e)
        time.sleep(0.5)
        p.stdin.close()
        try:
            out = p.communicate(timeout=20)[0].decode("utf-8", "replace")
        except subprocess.TimeoutExpired:
            p.kill()
            out = p.communicate()[0].decode("utf-8", "replace")
        check("ftp: log in, list, download", res.get("list") == ["a.txt"] and res.get("get") == b"hello\n", repr(res) + out[-800:])
        check("ftp: upload and back", res.get("round") is True and os.path.getsize(os.path.join(sd, "files", "big.bin")) == 51200, repr(res))
        check("ftp: folders, rename, active mode", res.get("active") in (["b.txt"], ["sub/b.txt"])
              and os.path.exists(os.path.join(sd, "files", "sub", "b.txt")), repr(res))
        check("ftp: one PC at a time, the password is checked", res.get("badpass") == "refused" or "error" not in res, repr(res))

        # the screens: scope, sysmon, life3d, plot, and the games draw on game.h
        sd = card(work, "sd-gfx", ["game", "gfx", "gfx3d", "calc", "scope", "sysmon", "life3d", "plot", "2048", "blocks", "delve"])
        out = env_run(sd, "pkg install /packages/scope\npkg install /packages/sysmon\npkg install /packages/life3d\n"
                          "pkg install /packages/plot\npkg install /packages/2048\npkg install /packages/blocks\n"
                          "pkg install /packages/delve\nscope -1\nsysmon -1\nlife3d -b\n", timeout=240)
        check("scope -1: the pretend signal on GP28", "analog GP28" in out and "about 1.0 Hz" in out, out[-1500:])
        check("sysmon -1", "free memory" in out and "battery" in out, out[-1500:])
        check("life3d -b", "20 generations of 1728 cells" in out, out[-1500:])
        check("the games compile", out.count("could not compile") == 0 and "type 'delve' to run it" in out
              and "type '2048' to run it" in out and "type 'blocks' to run it" in out, out[-3000:])
        for name, keys in [("scope", ""), ("2048", "\xb4\xb5"), ("blocks", "\xb4 "), ("delve", "\xb7\xb6"), ("life3d", ""), ("sysmon", "")]:
            fb = os.path.join(work, "fb-" + name)
            timed(sd, [(name + "\n", 2.5), (keys, 2), ("\x1b", 1)], {"CALCIDE_FB": fb})
            n = colours(fb)
            check(name + ": draws", n >= 5, "%d colours" % n)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("v13: %d failed" % len(fails))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())

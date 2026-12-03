# Wireless on the PicoCalc (CalcIDE 0.4)

CalcIDE 0.4 can use Wi-Fi when the PicoCalc has a **Raspberry Pi Pico 2 W** in it. The 2W's RP2350 chip has a CYW43439 radio. With it you can:

- join Wi-Fi networks, and save them on the SD card;
- `ping` hosts;
- download files with `wget`, over HTTP or HTTPS, including straight from GitHub;
- open a **web file manager** (`httpd`) and manage the SD card from any browser;
- copy files with **wireless `xfer`**, using the same tool as USB transfer;
- use the network from **your own C programs**: TCP, HTTPS, UDP, ping and HTTP downloads.

Only the RP2350 (Pico 2 W) has networking. The RP2040 builds, and the plain Pico 2 build, include the same commands, but they only say that the board has no Wi-Fi.

## Contents

- [Getting started](#getting-started)
- [The files in /bin/wireless](#the-files-in-binwireless)
- [wifi: networks](#wifi-networks)
- [ping](#ping)
- [wget: downloads](#wget-downloads)
- [httpd: the web file manager](#httpd-the-web-file-manager)
- [xfer wifi: wireless file transfer](#xfer-wifi-wireless-file-transfer)
- [Networking from C](#networking-from-c)
- [Security notes](#security-notes)
- [Limits](#limits)
- [Testing on a real Pico 2 W: checklist](#testing-on-a-real-pico-2-w-checklist)

## Getting started

1. Flash **`dist/calcide-0.4-rp2350w.uf2`**: hold BOOTSEL, plug in USB, and copy the file onto the drive that appears. From a running CalcIDE, the `bootsel` command does the same. If you use the SD boot launcher, copy `calcide-0.4-rp2350w-sdboot.bin` instead.
2. On first boot CalcIDE creates `/bin/wireless/` on the SD card, with the settings file and the trusted certificates.
3. Look for networks, then join one:

```
/> wifi scan
####  -48  6 * HomeNet
##..  -74 11   CoffeeShop
2 networks (* = password)
/> wifi join HomeNet
password (Enter if none): ********
joining HomeNet...
saved in /bin/wireless/networks.cfg
Wi-Fi:    HomeNet
address:  192.168.1.40
gateway:  192.168.1.1
signal:   -48 dBm ####
```

That's it. From now on, any command that needs the network joins a saved network by itself if Wi-Fi isn't up yet.

## The files in /bin/wireless

Everything wireless is kept on the SD card in `/bin/wireless/`. These are plain text files, and you can edit them with `edit`.

| File | What it holds |
|---|---|
| `net.cfg` | Settings, as `key = value` lines. Change them with `net set KEY VALUE`, or edit the file. |
| `networks.cfg` | Saved Wi-Fi networks, one per line: `"name" "password"`. They are tried in this order, newest first. |
| `certs.pem` | The root certificates HTTPS trusts. To trust another site, add its root certificate here as a PEM block. |
| `httpd.html` | Optional. If this file exists, the web file manager serves it in place of the built-in page. |

The settings in `net.cfg`:

| Key | Default | Meaning |
|---|---|---|
| `autojoin` | `1` | Join a saved network automatically when a command needs the network. |
| `download_limit` | `2048` | Speed limit for `wget`, `http_get` and `http_get_str`, in **KB per second**. `2048` is 2 MB/s; `0` means no limit. `wget --limit N` overrides it for one download. |
| `timeout` | `15` | Seconds to wait for a server. |
| `join_timeout` | `20` | Seconds to wait when joining Wi-Fi. |
| `httpd_port` | `80` | Port for the web file manager. |
| `xfer_port` | `7878` | Port for wireless `xfer`. |
| `tls_verify` | `1` | Check HTTPS certificates against `certs.pem`. `0` turns checking off; only do that for your own servers. |
| `ping_count` | `4` | Pings sent by `ping HOST`. |
| `hostname` | `picocalc` | The name the PicoCalc gives the router. |
| `github_branch` | `HEAD` | The branch `gh:` URLs use. `HEAD` means the repository's default branch. |

`net` on its own shows the settings. `net reload` re-reads the files after you've edited them, and `net defaults` puts every setting back to its default.

## wifi: networks

| Command | What it does |
|---|---|
| `wifi` | Shows the network name, address, gateway and signal strength. |
| `wifi scan` | Lists networks in range, strongest first. `*` means the network needs a password. |
| `wifi join NAME [PASSWORD]` | Joins a network and saves it. Without a password, a saved one is used; if there's none, you're asked for it, and it shows as `*`. Put quotes around names with spaces: `wifi join "My Network"`. Add `--nosave` to join without saving. |
| `wifi auto` | Joins the first saved network that's in range. |
| `wifi saved` | Lists the saved networks. |
| `wifi forget NAME` | Deletes a saved network. |
| `wifi off` | Disconnects. |

`calcfetch` also shows a Wi-Fi line with your address.

## ping

```
/> ping github.com
PING github.com (140.82.121.3)
reply from 140.82.121.3: seq=1 time=24 ms
...
4 sent, 4 received, 0% lost, 22/24/27 ms min/avg/max
```

`ping HOST -c N` sends N pings, and `-c 0` keeps going until you press a key. HOST can be a name or an address.

## wget: downloads

```
wget URL [FILE] [-q] [--limit KB/s]
```

- `URL` can be `http://…`, `https://…`, or just `host/path` (which means `http://`).
- `FILE` is where the download goes. Without it, the last part of the URL is used. If `FILE` is a folder, the file goes inside it. A FILE of `-` prints the download on the screen and saves nothing.
- `-q` downloads without the progress bar.
- `--limit 500` caps this download at 500 KB/s. The usual cap is `download_limit` in `net.cfg`.

The file is first written as `FILE.part` and renamed when it's complete, so a failed download never leaves half a file behind. Redirects are followed, up to 5 of them. A reply other than 2xx, such as 404, is reported as an error.

### Downloading from GitHub

`gh:USER/REPO/PATH` fetches a file from a GitHub repository's default branch:

```
wget gh:INSCCOIN/Calc-ide/examples/life.c
wget gh:INSCCOIN/Calc-ide@main/songs/sunrise.song
wget gh:someone/picocalc-games/snake.c -
```

`gh:USER/REPO@BRANCH/PATH` picks a branch, tag or commit. These are shortcuts for `https://raw.githubusercontent.com/USER/REPO/BRANCH/PATH`. Any public repository works.

### HTTPS

HTTPS uses TLS 1.2 (mbedTLS). The server's certificate chain and its host name are checked against the roots in `/bin/wireless/certs.pem`. That file covers the big certificate authorities:
- Let's Encrypt
- DigiCert
- Sectigo/USERTrust (GitHub)
- Google
- Amazon
- GlobalSign
- Microsoft

If a site says `certificate not trusted: unknown issuer`, add its root certificate to `certs.pem`.

The PicoCalc has no clock that keeps time while it's off, so certificate **dates** are not checked. The chain and the host name are.

## httpd: the web file manager

```
/> httpd
Web file manager is on. In a browser open
  http://192.168.1.40/
PIN: 482915
Press any key here to stop.
```

Open that address in a browser on any phone, tablet or computer on the same network, then type the PIN. The page lets you:

- browse folders;
- **upload** files, either with the Upload button or by dragging files onto the page;
- **download** a file by clicking its name;
- **edit** text files (`.c`, `.h`, `.song`, `.txt`, `.md`, `.cfg`, …) in the browser, then Save (Ctrl+S works too);
- make **new files** and **new folders**;
- **rename** and **delete** files and folders (a folder is deleted with everything in it).

The PicoCalc's screen shows each upload and change. Press any key on the PicoCalc to stop the server. `httpd 8080` uses another port; the usual one is `httpd_port`.

## xfer wifi: wireless file transfer

`xfer wifi` runs the same file server as USB `xfer`, but over Wi-Fi:

```
/> xfer wifi
Wireless file transfer is on.
  address  192.168.1.40:7878
  PIN      731002
```

On the PC, use `tools/calcxfer.py` exactly as for USB, but give it `wifi:ADDRESS` as the port:

```
python3 tools/calcxfer.py wifi:192.168.1.40 ls /
python3 tools/calcxfer.py --pin 731002 wifi:192.168.1.40 put game.c /code/ get /notes.txt
```

It asks for the PIN, unless you give it with `--pin` or the `CALCXFER_PIN` environment variable. Over Wi-Fi it needs nothing extra on the PC; pyserial is only needed for USB on Windows. One PC is served at a time; when it disconnects, another can connect. Press any key on the PicoCalc to stop.

## Networking from C

These are built in; no `#include` is needed. Handles are small numbers, a negative result is an error, and timeouts are in milliseconds. The break key stops any wait, and it stops the program. Everything a program opens is closed when it ends.

| Function | What it does |
|---|---|
| `int wifi_up(void)` | 1 if Wi-Fi is up (joining a saved network if needed). |
| `int net_ip(char *buf)` | Your address as text (`buf` needs 16 bytes); returns 0 when offline. |
| `int net_connect(char *host, int port)` | A TCP connection. `host` is a name or an address. |
| `int tls_connect(char *host, int port)` | The same, but over HTTPS/TLS, with the certificate checked. |
| `int net_send(int h, void *buf, int n)` | Sends `n` bytes. |
| `int net_puts(int h, char *s)` | Sends a string. |
| `int net_recv(int h, void *buf, int max, int timeout)` | Receives up to `max` bytes. Returns `NET_TIMEOUT` (-1) if nothing came, and `NET_CLOSED` (-2) when the other side has closed. |
| `int net_gets(int h, char *buf, int max, int timeout)` | Receives one line, without the `\r\n`. |
| `void net_close(int h)` | Closes a connection. |
| `int net_listen(int port)` | Listens for TCP connections. |
| `int net_accept(int h, int timeout)` | Waits for a connection; returns a new handle, or `NET_TIMEOUT`. |
| `int udp_open(int port)` | A UDP socket; port 0 means any port. |
| `int udp_send(int h, char *host, int port, void *buf, int n)` | Sends one datagram. Broadcast addresses work. |
| `int udp_recv(int h, void *buf, int max, int timeout, char *from)` | Receives one datagram. `from` (22 bytes, or 0) gets `"a.b.c.d:port"`. |
| `int ping(char *host)` | The round trip in ms, or negative. |
| `int http_get(char *url, char *path)` | Downloads a URL to a file. Returns the HTTP status (200 …) or a negative error. `gh:` URLs work. |
| `int http_get_str(char *url, char *buf, int max)` | Downloads a URL into a string (cut to fit). Returns the length, or minus the HTTP status (for example -404), or a negative error. |
| `int net_error(char *buf, int max)` | The text of the last network error. |

A small example, which needs nothing but Wi-Fi:

```c
#include <stdio.h>
char buf[1024];
int main() {
    int n = http_get_str("gh:INSCCOIN/Calc-ide/songs/sunrise.song", buf, sizeof(buf));
    if (n < 0) { net_error(buf, 100); printf("failed: %s\n", buf); return 1; }
    printf("%s\n", buf);      // a song file, straight from GitHub
    return 0;
}
```

Two examples are included; `install` copies them:

- **`examples/netfetch.c`** fetches a page with `http_get_str`, sends a request by hand with `tls_connect` and `net_puts`/`net_gets`, and pings.
- **`examples/chatserver.c`** is a chat server. Connect with `telnet ADDRESS 2323` (or `nc`) from a PC and type to each other.

On the Pico 2 W a program's memory leaves 96 KB free for the network: HTTPS needs about 60 KB while it connects. If you set `vm_mem_kb` yourself, leave room.

## Security notes

- **Wi-Fi passwords are stored as plain text** in `/bin/wireless/networks.cfg`. Anyone with your SD card can read them. Use `wifi join NAME PASS --nosave` on networks you don't want stored.
- **`httpd` and `xfer wifi` are off unless you start them**, and they stop when you press a key.
- **Every session gets a new random 6-digit PIN**, shown only on the PicoCalc's screen. Wrong PINs slow down further guesses.
- **Their traffic is plain HTTP and TCP**: the PIN and your files are not encrypted on the network. Use them on networks you trust, such as your home network, not public Wi-Fi.
- **`tls_verify 0`** turns off HTTPS certificate checks for every download. Leave it on unless you're testing your own server.

## Limits

- **Networks and addresses:**
  - 2.4 GHz Wi-Fi only; that's what the CYW43439 radio supports.
  - WPA2 and WPA2/WPA3 mixed networks work. Networks that are WPA3-only, or that need a captive-portal login page (hotels, cafés), don't.
  - IPv4 only.
- **Connections:** at most 8 open at once, shared by everything.
- **Transfers:**
  - The web file manager and `xfer wifi` serve one connection at a time.
  - `wget` handles plain and chunked replies, but not compressed ones (it asks servers not to compress).
- **Speed:** downloads are capped at 2 MB/s by default (`download_limit`). In practice the radio and SD card manage less than that, usually 300 KB/s–1 MB/s.

## Testing on a real Pico 2 W: checklist

CalcIDE's networking is tested on the PC build, against real sockets and local web servers. The radio layer (`platform/picocalc/net_cyw43.c`) only runs on real hardware. When you test on your 2W, please go through this list and report anything that fails, with what the screen said:

1. Flash `calcide-0.4-rp2350w.uf2`. `calcfetch` should show `Wi-Fi: off`, and `/bin/wireless/` should contain `net.cfg` and `certs.pem`.
2. `wifi scan`: your network should be listed.
3. `wifi join NAME`: type the password. You should see your address. Check that `cat /bin/wireless/networks.cfg` shows the network.
4. `wifi join NAME wrongpassword --nosave`: this should say "wrong Wi-Fi password".
5. `ping 1.1.1.1` and `ping github.com`: replies should come back.
6. `wget gh:INSCCOIN/Calc-ide/README.md`, then `more README.md`. This checks HTTPS and certificates.
7. `wget http://example.com/ -`: the page should be printed on the screen.
8. Something bigger: `wget gh:INSCCOIN/Calc-ide/cc/cc.c big.c` (135 KB). Watch the speed. Then run it again and press Ctrl+C partway through: it should stop and leave no `.part` file.
9. `httpd`: open the address on your phone, type the PIN, then upload a file, edit a `.c` file, rename one, delete one, and make a folder.
10. `xfer wifi`, and from the PC: `python3 tools/calcxfer.py wifi:ADDRESS put somefile.c /`, then `get`.
11. `run /calcide/examples/netfetch.c` (after `install`).
12. `run /calcide/examples/chatserver.c`, then `telnet ADDRESS 2323` from a PC.
13. `wifi off`, then `wget gh:INSCCOIN/Calc-ide/README.md` again: it should join a saved network by itself.
14. Reboot, and repeat 5: the saved network should be joined automatically.

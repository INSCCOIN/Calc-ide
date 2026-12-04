# Wireless on the PicoCalc (CalcIDE 0.5)

CalcIDE can use Wi-Fi when the PicoCalc has a **Raspberry Pi Pico 2 W** in it. The 2W's RP2350 chip has a CYW43439 radio. With it you can:

- join Wi-Fi networks, and save them on the SD card;
- `ping` hosts;
- download files with `wget`, over HTTP or HTTPS, including straight from GitHub;
- open a **web file manager and IDE** (`httpd`): manage the SD card, and write, compile and run programs from any browser;
- install programs with the **package manager** (`pkg`);
- **update CalcIDE itself** over Wi-Fi (`update`);
- keep the **date and time** from the network (`date`);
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
- [The web IDE](#the-web-ide)
- [pkg: packages](#pkg-packages)
- [update: new firmware over Wi-Fi](#update-new-firmware-over-wi-fi)
- [date: the network clock](#date-the-network-clock)
- [xfer wifi: wireless file transfer](#xfer-wifi-wireless-file-transfer)
- [Network packages](#network-packages)
- [Networking from C](#networking-from-c)
- [Security notes](#security-notes)
- [Limits](#limits)
- [Testing on a real Pico 2 W: checklist](#testing-on-a-real-pico-2-w-checklist)

## Getting started

1. Flash **`dist/calcide-0.62-rp2350w.uf2`**: hold BOOTSEL, plug in USB, and copy the file onto the drive that appears. From a running CalcIDE, the `bootsel` command does the same. If you use the SD boot launcher, copy `calcide-0.62-rp2350w-sdboot.bin` instead. After this first time, `update` installs new versions over Wi-Fi.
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
| `ntp` | `1` | Set the clock from the network after joining Wi-Fi. |
| `ntp_server` | `pool.ntp.org` | The time server (`host` or `host:port`). |
| `timezone` | `0` | Hours from UTC: `-5`, `+1`, `+5:30`. `date zone` sets it too. |
| `dst` | `none` | Daylight saving: `us`, `eu` or `none`. |
| `pkg_repo` | `gh:INSCCOIN/Calc-ide/pkg` | Where `pkg` finds packages: `gh:USER/REPO/FOLDER`, or any `http://` / `https://` address. |
| `update_url` | `gh:INSCCOIN/Calc-ide/dist` | Where `update` finds `latest.txt` and the firmware. |
| `boot_join` | `0` | Join a saved network at power-on. |
| `boot_clock` | `0` | Join Wi-Fi and set the clock at power-on. |
| `boot_update` | `0` | At power-on, say when a newer CalcIDE is out (it never installs by itself). |
| `share_port` | `7879` | The port `share` uses (UDP to find PicoCalcs, TCP to send). |
| `httpd_pin` | | A fixed PIN for `httpd`, 4–7 digits. Empty means a new random PIN each time. |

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

Certificate **dates** are checked once the clock has been set (from the network, or with `date set`). Until then they're skipped, because the PicoCalc has no clock that keeps time while it's off. The chain and the host name are always checked. If a site says `certificate has expired` or `is not valid yet`, check the time with `date`.

## httpd: the web file manager

```
/> httpd
Web file manager and IDE are on. In a browser open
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

**The status page** (0.64): `http://ADDRESS/status` shows the battery, uptime, clock, memory, SD card, Wi-Fi, the cron jobs (with when each runs next), the last notifications sent by `notify` and the end of the cron log. It refreshes itself every 10 seconds and asks for the same PIN. `/api/status` gives the same as JSON, for a script on a computer.

## The web IDE

In the file list, **Code** opens a `.c` file in the IDE, and **New file** starts a new program from a small template. The editor has line numbers. Tab inserts four spaces, and Enter keeps the indentation (one more level after `{`).

| Button | Key | What it does |
|---|---|---|
| Save | Ctrl+S | Saves the file to the SD card. |
| Compile | Ctrl+B | Saves, then compiles. The compiler's output appears in the panel below. On an error, the editor jumps to the line and marks its number in red. |
| Run | Ctrl+Enter | Saves, compiles if needed, and runs the program **on the PicoCalc**. Graphics and colours show on the PicoCalc's screen. The text output also appears in the browser. |
| Stop | | Stops the running program, the same as the break key. |

While a program runs, type into the box under the output and press Enter to send a line to it, as if typed on the PicoCalc. The PicoCalc's own keyboard works too. The output panel follows the program until it ends and shows its exit code. `.cbc` files have a **Run** button in the file list.

While a program runs, only the IDE's output, input and Stop requests work; file changes wait until it ends. The browser keeps at most the last 16 KB of output.

## pkg: packages

Packages are programs, with any data files they need, that CalcIDE downloads and installs for you.

```
/> pkg list
  bigclock     1.0    A big digital clock (uses the network clock)
  rpn          1.0    A reverse Polish notation calculator
  snake        1.0    Snake: steer with the arrow keys, eat to grow
  weather      1.0    Weather from wttr.in: weather [PLACE]
(* installed, ^ newer version available)
/> pkg install snake
installing snake 1.0
  snake.c
  compiling snake.c: ok, 210 ms, 31 KB
  type 'snake' to run it
/> snake
```

| Command | What it does |
|---|---|
| `pkg list` | All packages. `*` = installed, `^` = a newer version is available. |
| `pkg installed` | The installed packages with their sizes (works offline). |
| `pkg search WORD`, `pkg info NAME` | Search names and descriptions; show one package. |
| `pkg install NAME...` | Install (and anything it needs). Files go to `/pkg/NAME/`. The main program is compiled to `/bin/NAME.cbc`, so its name works as a command. |
| `pkg remove [-y] NAME...` | Uninstall. Asks `[y/N]` first unless `-y`. |
| `pkg update` | Download the package list again, and show which installed packages have new versions. |
| `pkg upgrade [NAME]` | Install the new versions. |

The list is kept in `/bin/pkg/index.txt`, and what's installed in `/bin/pkg/installed.txt`. Packages come from the [`pkg/` folder of the CalcIDE repository](pkg/). To use another repository, `net set pkg_repo gh:USER/REPO/FOLDER` (or an `https://` address). [pkg/README.md](pkg/README.md) explains how to make a package.

## update: new firmware over Wi-Fi

```
/> update
This is CalcIDE 0.5 (rp2350w). Checking gh:INSCCOIN/Calc-ide/dist...
CalcIDE 0.6 is available.
What's new in CalcIDE 0.6:
- ...
Download it? (y/n) y
[##############################] 950 KB 410 KB/s
Downloaded and checked /bin/update/calcide-0.66-rp2350w.bin.
Install it now? CalcIDE restarts when it is done. (y/n) y
writing 950 KB to spare flash...............
Installing. Do not switch off; it restarts in about 20 s.
```

`update` reads `latest.txt` from `update_url` (by default, `dist/` in the CalcIDE repository on GitHub). It picks the firmware file for your board and build, downloads it to `/bin/update/`, and checks its size and SHA-256. Then:

- **Stand-alone (`.uf2`) build:** the new firmware is first written to spare flash and checked there. Only then is it copied over the running firmware, and CalcIDE restarts. The page file and the SD card are not touched. **Don't switch off during the last ~20 seconds.** If that happens, flash the `.uf2` by hand with BOOTSEL, as on the first install.
- **SD boot launcher build:** the new `-sdboot.bin` replaces CalcIDE's `.bin` in the launcher's apps folder (it looks in `/pico2-apps`, `/pico1-apps`, `/apps` and `/`). Type `exit` and pick it in the menu.

**Rollback.** Before installing, `update` keeps the running firmware in `/bin/update/previous.bin` (on the SD launcher build: the old `.bin`). The new firmware then starts on trial: CalcIDE shows `New firmware: start 1 of 3 on trial`, and once it reaches the prompt the trial is over. If it hangs or crashes 3 starts in a row (a watchdog restarts it after 8 s without progress), the previous firmware is put back by itself. `update rollback` goes back by hand at any time; the version you leave is kept, so a second `update rollback` returns to it. The SD launcher build has no automatic rollback: pick another `.bin` in the launcher menu.

`update check` only reports. `update -y` doesn't ask. `update file NAME.bin` installs a firmware file that's already on the SD card, for example one copied there from a PC. That works on every board, without Wi-Fi.

## date: the network clock

When the Pico 2 W joins Wi-Fi, CalcIDE asks a time server (`pool.ntp.org`) for the time, then again every 6 hours. The clock keeps running until the power goes off.

```
/> date zone -5 us
Wed 2026-12-02 20:30:17 UTC-5
(from pool.ntp.org, 12 s ago)
/> date
Wed 2026-12-02 20:30:21 UTC-5
(from pool.ntp.org, 16 s ago)
```

`date sync` asks again now. `date set 2026-12-03 14:05` sets the time by hand, and works offline and on boards without Wi-Fi. `date utc` shows UTC and Unix seconds. Time zones are `-12` to `+14` hours, with `:30` or `:45` where needed. The daylight saving rules are `us` (second Sunday of March to first Sunday of November) and `eu` (last Sunday of March to last Sunday of October).

Once the time is known, files on the SD card get real dates, and HTTPS checks certificate dates. In C, `time(0)` gives Unix time, `date_now(v)` gives the local date and time, and `date_str(buf)` gives it as text. `pkg install bigclock` shows a big clock.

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

## share: files between PicoCalcs

```
/> share receive                    (on the PicoCalc that gets the file)
Waiting as picocalc (192.168.1.7). On the other PicoCalc:
  share FILE
Esc stops.

/> share game.c                     (on the one that sends it)
looking for PicoCalcs waiting with 'share receive'...
waiting for picocalc to accept game.c...
[####################] 2210/2210
sent game.c to picocalc
```

The sender finds receivers with a broadcast on the local network; if there are several, it asks which. `share FILE HOST` sends to a given name or address. The receiver always asks `Accept? (y/n)` first, and saves the file in `/files/shared` (never over an existing file). The transfer is not encrypted, so use it on networks you trust.

## Network packages

These packages use Wi-Fi (`pkg install NAME`); their settings are in `settings` -> *Package: NAME*.

| Package | What it does |
|---|---|
| `notify` | phone notifications through [ntfy](https://ntfy.sh) or a webhook; `notify.h` lets programs send them |
| `mail` | sends email over SMTP with TLS (port 465): `mail -s SUBJECT -f FILE MESSAGE`. Gmail needs an *app password*. Port 587 (STARTTLS) is not supported. |
| `browse` | a text web browser: `browse example.com`. HTTPS works; pictures, scripts and forms do not. |
| `rss` | feeds; `rss check` notifies you about headlines with your keywords |
| `weather` | a dashboard from wttr.in; `weather summary` sends the forecast through `notify` |
| `ha`, `mqtt` | Home Assistant and MQTT |

With cron: `cron add at 07:00 mon-fri weather summary`, `cron add every 30m rss check`, `cron add on fail backup.sh mail -s "backup failed" -f /bin/settings/cron.log see the log`.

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
| `int wifi_scan(char *buf, int max)` | Scans for networks. Each line of `buf` is `RSSI CHANNEL SECURE NAME`. Returns how many, or a negative error. |
| `int wifi_info(char *ssid, int *v)` | The joined network (`ssid`, 33 bytes) and `v[0]` signal in dBm, `v[1]` address, `v[2]` gateway (as 32-bit numbers). Returns 1 if joined. It never joins by itself. |
| `int dns_lookup(char *host, char *ip)` | Looks a name up; `ip` (16 bytes) gets `"a.b.c.d"`. Returns the time it took in ms, or a negative error. |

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
- **The web IDE runs programs on the PicoCalc**, so anyone with the PIN can run code there. It is the same PIN as the file manager, which can already change every file.
- **Packages are programs from the internet.** `pkg` installs from `pkg_repo` only (by default, this project's repository, over HTTPS). Only point `pkg_repo` at repositories you trust.
- **`update` checks** that the firmware matches the size and SHA-256 in `latest.txt`, which comes over HTTPS from `update_url`. It also refuses files built for another chip, and SD-launcher images on the `.uf2` build.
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

1. Flash `calcide-0.66-rp2350w.uf2`. `calcfetch` should show `Wi-Fi: off`, and `/bin/wireless/` should contain `net.cfg` and `certs.pem`.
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

New in 0.5:

15. After `wifi join`: `date` should show the right time in UTC. Then `date zone -5 us` (or your zone): the local time should be right.
16. `pkg list`, then `pkg install snake`, then `snake`. Then `pkg installed` (sizes), and `pkg remove snake` (answer `y`).
17. `pkg install weather`, then `weather` and `weather London`.
18. `httpd`, then in the browser: **New file** `test.c`, **Run**. You should see "Hello from the PicoCalc!" in the browser. Then put an error in it and **Compile**: the line should be marked. After `pkg install rpn`, open `/pkg/rpn/rpn.c` in the browser, press **Run**, and type `3 4 +` into the input box.
19. `update check`: it should say you have the newest version. Once 0.5 is on GitHub's default branch, this reads `dist/latest.txt` there.

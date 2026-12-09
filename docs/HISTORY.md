# CalcIDE history: 0.2 to 0.66

What each version before 1.0 added, as the README described it at the time. Many of these features are packages since 1.0 (`pkg install classic`), and a few were dropped: see the README.

##  0.66: safer updates, more memory for programs, a game library, Wi-Fi tools

- **`update` shows what's new** before it downloads anything (`update notes` shows it any time). Going back is now deliberate: `update file OLD.bin` reads the version inside the file and asks before installing an older one, even with `-y`; `--older` skips the question. It also asks before reinstalling the same version or one for another board. Every firmware now carries its version and board, so 0.66 and later can always tell. (0.65 was a test build; this is the next version after it, so `update` on a PicoCalc that says 0.65 offers it.)
- **More memory with Wi-Fi off.** The Pico 2 W build kept 96 KB back from every program for Wi-Fi and HTTPS. It now keeps 16 KB while Wi-Fi is off and the program has no network calls, so programs get about 80 KB more. Both sizes are settings (`wifi_reserve_kb`, `wifi_off_reserve_kb`, in *System*).
- **Programs run from flash.** `run` copied the whole `.cbc` into RAM. Now it is copied once into a code cache in flash (256 KB by default, `code_cache_kb`, takes effect after a restart; 0 turns it off) and runs from there, like `pf run`; only the data, heap and stack use RAM. An unchanged program is found again by its content, a changed one is stored again, and each copy is checked before it is used. `mem` shows the cache; `mem cache clear` empties it.
- **A faster `malloc`.** Free blocks are kept in 56 lists by size and merged with both neighbours at once, so `malloc` and `free` no longer walk the heap. A benchmark of 300,000 mixed calls takes 66 ms instead of 147 ms on the PC build. `realloc` grows a block in place when it can.
- **`pkg install game`**: `game.h` for games, with a 160×160 (or any size) double-buffered screen shown at 2× or more, sprites drawn from strings of colour digits, scrolling tile maps, box collisions, a 3×5 font, held keys (`g_key`, `g_pressed`) and sound effects that play while the game runs. `game` plays the example, **Starfall**. New built-ins behind it: `blit`, `blit8` and `keydown`.
- **`pkg install wifitool`**: Wi-Fi debugging. `wifitool doctor` checks each step from the radio to HTTPS and says what to try; `status`, `scan` (with how crowded each channel is), `signal` (a live meter), `log FILE` (signal readings while you walk around), `ping` (loss and jitter, the gateway by default), `dns`, `port HOST PORT` and `speed URL`. New built-ins: `wifi_scan`, `wifi_info` and `dns_lookup`.
- `show_stats` also shows the program's memory, the reserve and whether its code ran from flash.

##  0.64: a debugger, a C prompt, a C course, and twelve new packages

- **`debug PROG.c`**: run a program a line at a time. It stops at `main`; then `s` steps (into calls), `n` goes to the next line, `f` finishes the function, `c` continues, `b 20` sets a breakpoint and `d 20` removes it. `p total` prints a variable, `p a[3]` one element, and `v` prints all the variables in sight (numbers, strings, arrays, structs). `l` lists the lines around, `w` says where you are, `q` stops. The break key stops a running program into the debugger.
- **`c`**: a C prompt. Type `int x = 6 * 7;`, then `x / 2` and see `21`. Functions, `#include` lines and global variables are kept; statements run at once (`for (...) { ...` continues over lines). `.list` shows what is kept, `.save FILE.c` saves it as a program, `.clear` starts again.
- **`learn`**: a C course in 12 lessons, from `printf` to pointers, structs, recursion and files. `learn 3` shows a lesson and puts its exercise in `/files/learn/lesson3.c`; `learn check` compiles and runs your answer and tells you if it is right. `learn hint` helps.
- **`fmt FILE.c`** tidies the indentation and spacing of C code (`fmt -c` only checks). In the editor, **F8** or **Ctrl+L** formats; **Format on save** is in `settings` -> Editor.
- **`fm`**: Space marks files (`*` marks all), and `C`, `M` and `D` work on all the marked ones. The info line shows the size and date. `K` encrypts (or decrypts a `.enc`). Mounted image drives show up at `/` as `D:`, `E:`...
- **`cron`**: day lists (`cron add at 07:30 mon-fri ...`, `weekends`, `mon,wed,fri`), `cron add on boot CMD`, `cron add on wifi CMD`, and `cron add on fail backup.sh notify backup failed`, which runs when a job starting with `backup.sh` fails. Every run goes to a log: `cron log`, or `L` in `cron edit`.
- **`selftest`** checks more (files, the C library, the clock, settings, and with Wi-Fi the network: DNS, TCP, TLS and NTP), times itself, and saves its report to `/files/selftest.txt`. `selftest net` runs only the network checks; `selftest list` lists them.
- **`httpd`** has a status page, `/status`: battery, uptime, memory, SD, Wi-Fi, the cron jobs and the recent notifications, refreshing itself. It asks for the same PIN as the web IDE.
- **Packages** can depend on each other (`needs:`), install header files to `/include` for your own programs, and keep data files over upgrades and removal (`data:`).
- **New packages** (`pkg install NAME`):
  - **`units`** replaces `calc` and `convert`: `units 5 km in mi`, `units 72 f to c`, `units 2^10`, `units (3+4)*2 ft in cm`.
  - **`hexedit`** replaces `hexview`: the same view, and now you can change bytes (hex or text), undo and save.
  - **`ui`**: a library for programs (`#include <ui.h>`): title bars, lists, menus, input boxes, password boxes, yes/no questions and messages.
  - **`vault`**: a password vault, encrypted like `encrypt`. Unlock it once and it locks itself after a few minutes. `vault get NAME` shows one; `vault gen` makes a password.
  - **`calendar`**: a month view; events are lines in `/pkg/calendar/events.txt` (`2026-12-24 Party`, `*-07-14 Birthday` for every year). `calendar remind` sends today's events through `notify` (from cron).
  - **`mail`**: send email (SMTP with TLS): `mail -s "Backup" -f /files/log.txt the log`.
  - **`basic`**: a line-numbered BASIC: `basic`, or `basic GAME.bas`. There is a `guess.bas` to try.
  - **`db`**: a tiny database: `db set prefs color blue`, `db get prefs color`, CSV tables with `db new`, `db add` and `db query scores name where score gt 100 sort score desc`. Programs use `db.h`.
  - **`zip`** and **`unzip`**: real `.zip` files (deflate), readable on any computer, and zips made on a computer open here.
  - **`browse`**: a text web browser. Links get numbers: type the number and Enter. `G` opens a URL, `B` goes back, `/` finds, `L` lists the links, `S` saves the page. `browse -d URL` prints a page as text.
  - **`rss check`** (rss 1.1) sends a notification when a new headline matches your keywords, and **`weather summary`** (weather 2.0, with a dashboard) sends the morning forecast: both for `cron`.
  - **`notify`** 1.1 has `notify.h`, so any program can send a notification, and `notify log`.

| | | |
|:-:|:-:|:-:|
| ![debug](docs/debug.png)<br>`debug fib.c` | ![c](docs/c-prompt.png)<br>`c` | ![learn](docs/learn.png)<br>`learn 4` |
| ![calendar](docs/calendar.png)<br>`calendar` | ![vault](docs/vault.png)<br>`vault` | ![basic](docs/basic.png)<br>`basic` |

##  0.63: cron editor, file manager, encryption, notify, Home Assistant, RSS

- **`cron edit`**: a full-screen editor for scheduled commands, in the style of `top`. Up/Down picks a job, `A` adds one, `Enter` edits its schedule and command, `D` deletes it, `R` runs it now, Esc quits. In `top`, press `C` to open it.
- **`fm [DIR] [DIR]`**: a two-pane file manager. Tab or Left/Right switch panes. Enter opens a folder or shows a file, `E` edits, `X` runs. `C`/F5 copies and `M`/F6 moves to the other pane (folders too). `N`/F7 makes a folder, `R` renames, `D`/F8/Del deletes (after asking). When you quit, the shell moves to the folder you were in.
- **`encrypt FILE [-b 128|256|512]`** and **`decrypt FILE.enc`**: password-protected files. The key is made from the password with PBKDF2-SHA256 (20000 rounds, random salt), the cipher is ChaCha20, and an HMAC-SHA256 tag detects a wrong password or a changed file before anything is written. 512-bit mode uses two independent 256-bit ChaCha20 layers; think of it as at least 256-bit strength, not "twice as strong". `tools/calcide_decrypt.py` opens the same files on a PC (and makes them with `--encrypt`).
- **New packages** (`pkg install NAME`):
  - **`notify`**: a phone notification from the shell, a script or cron: `notify backup done`, `notify -t Title message`, `notify test`. It uses [ntfy](https://ntfy.sh) (a free phone app; pick a topic in `settings`) or any webhook URL (Slack, Discord, Home Assistant; it sends JSON with `text` and `content`).
  - **`ha`**: Home Assistant (or any MQTT setup) from the PicoCalc. `ha` lists your lights and plugs with their state, and Enter toggles one. You can also type `ha on desk lamp`, `ha toggle kitchen` or `ha list`. The broker is set in `settings`, and devices are listed in `/bin/settings/ha-devices.txt` as `name | command topic | state topic`. It works with zigbee2mqtt, Tasmota, ESPHome and HA MQTT switches.
  - **`rss`**: headlines from a few RSS or Atom feeds. Pick a feed, then pick a headline to read its summary. `rss NAME` prints the headlines. Feeds are listed in `/bin/settings/rss.txt` (`name | url`).
- `cron add every 1h notify ...` and `cron add at 22:00 ha off desk lamp` work as you'd expect.

| | | |
|:-:|:-:|:-:|
| ![fm](docs/fm.png)<br>`fm` | ![cron edit](docs/cron-edit.png)<br>`cron edit` | ![ha](docs/ha.png)<br>`ha` |

##  0.62: cron, top, make, share, screenshots, richer packages

- **`top`**: a task manager in the style of btop. It shows CPU use (with a history line), temperature, memory, SD card, page file and battery meters, and a task list: the shell, the services (SD card, page file, Wi-Fi) and the scheduled commands. Select a cron job and press `R` to run it or `K` to remove it.
- **`cron`**: scheduled commands, kept in `/bin/settings/cron.txt`. `cron add every 30m mqtt pub home/calc alive`, `cron add at 07:30 date sync`, `cron`, `cron remove N`, `cron run N`. They run while the shell prompt waits for a key; whatever you had typed comes back afterwards.
- **`make`**: programs made of several `.c` files. A `project.txt` in the folder lists them (`name: game`, `files: main.c player.c map.c`). `make` builds, `make run` builds and runs, `make new FOLDER` starts a project. In the editor, F5 and F9 build the whole project, and a compile error opens the right file.
- **`share`**: send a file to another PicoCalc on the same Wi-Fi. Run `share receive` on one, and `share FILE` on the other. It finds the receiver by itself (or give `share FILE HOST`), and the receiver is asked before anything is saved. Files arrive in `/files/shared`.
- **Screenshots:** **Ctrl+F2** anywhere (the shell, the editor, a program) saves the screen as a `.bmp` in `/files/screenshots`. The `screenshot` command does the same. They capture the text screen; pixel graphics drawn by programs are not included.
- **Packages can bring more:**
  - **Scripts**: a package's `.sh` files go to `/bin`, so they run by name.
  - **A settings page**: a `settings.txt` adds a page to the `settings` app, saved in `/bin/settings/NAME.cfg`. Scripts read it with `setting NAME KEY`.
  - **Themes**: a package's `.theme` files go to `/bin/themes`, and `theme NAME` uses them.
  - `pkg remove` takes all of it away again.
- **New packages:** `theme-ocean`, `theme-sunset`, `theme-forest`, and `toolbox` (`backup.sh` and `sysreport.sh`, with a settings page). `mqtt` now has a settings page too.
- `> FILE` makes any missing folders.

| | | |
|:-:|:-:|:-:|
| ![top](docs/top.png)<br>`top` | ![make](docs/make.png)<br>`make run` | ![package settings](docs/settings-pkg.png)<br>A package's settings page |

##  0.61: more settings

All of these are in the `settings` app, or can be set with `set KEY VALUE` / `net set KEY VALUE`.

| Setting | Where in `settings` | What it does |
|---|---|---|
| **Lock PIN** (`lock_pin`) | System | Asks for a PIN at power-on (even in safe mode), and when you type `lock`. 4–16 characters, kept as a hash. After 3 wrong tries it waits a little longer each time. Empty turns it off. |
| **Script folders** (`script_path`) | System | Where typing `NAME` finds `NAME.sh`, after the current folder. Separate folders with `:`, e.g. `/bin:/scripts`. |
| **Program memory** (`vm_mem_kb`) | System | The memory programs get, in KB. 0 (the default) means all free memory. |
| **Wi-Fi reserve** (`wifi_reserve_kb`, `wifi_off_reserve_kb`) | System | Pico 2 W: memory kept back from programs for Wi-Fi and HTTPS: 96 KB while Wi-Fi is on or the program uses the network, 16 KB otherwise. |
| **Code cache** (`code_cache_kb`) | System | Flash where programs are copied to run in place (256 KB; 0 = off). Takes effect after a restart. |
| **Key repeat** (`key_repeat_delay`, `key_repeat_rate`) | Sound and keys | How long a key is held before it repeats (500 ms) and how fast it repeats (12 a second). A delay of 0 turns repeat off. |
| **Key click** (`key_click`, `key_click_hz`, `key_click_ms`) | Sound and keys | A click on every key, with its pitch and length. |
| **Join at boot** (`boot_join`) | Wireless | Connect to a saved Wi-Fi network at power-on. |
| **Sync at boot** (`boot_clock`) | Clock | Join Wi-Fi and set the clock at power-on. |
| **Check at boot** (`boot_update`) | Packages | Say at power-on when a new CalcIDE is out. It never installs by itself; type `update` for that. |
| **Web IDE PIN** (`httpd_pin`) | Wireless | A PIN for `httpd` that stays the same (4–7 digits), so a bookmark keeps working. Empty means a new one each time. |

Holding Esc at power-on (safe mode) skips the Wi-Fi, clock and update steps, but not the lock.

##  0.6: settings app, pipes and scripts, update rollback

- **`settings`**: a full-screen settings app. Pick a page (display, editor, colours, sound, system, screen, wireless, clock, packages) with the arrow keys and change values with Left/Right or Enter. Every change is applied and saved at once. `settings colours` opens one page directly.
- **Settings moved to `/bin/settings/settings.conf`.** An old `/CalcIDE.conf` is moved there automatically at the first boot of 0.6, with its values kept. `set`, `color`, `alias` and the rest work as before. Package settings (such as `mqtt`'s) live in `/bin/settings` too. Wi-Fi settings stay in `/bin/wireless`.
- **Pipes and redirection:** `cmd | cmd`, `> FILE`, `>> FILE`, `< FILE`, with the new filters `grep` (`-i -v -c -n -q`), `head`, `tail`, `wc`, `sort` (`-r -n -f -u`). Example: `ls /calcide/examples | grep -c .c`.
- **Shell scripts:** `sh FILE.sh ARGS`, or type a script's name if it's in the current folder or `/bin`. Scripts have variables (`n=1`, `$1`, `$#`, `$?`, `$(cmd)`), `let n = $n + 1`, `read NAME`, `if`/`else`/`end`, `while`, `for X in a b *.c 1..10`, `break`, `continue` and `exit N`. See [commands.md](commands.md#pipes-and-scripts).
- **Update rollback:** before `update` installs new firmware it keeps the running one in `/bin/update/previous.bin`. The new firmware starts "on trial": if it doesn't reach the prompt 3 times in a row, CalcIDE puts the previous firmware back by itself. `update rollback` goes back by hand.
- **Three new packages:**

  | Package | What it does |
  |---|---|
  | `worldclock` | The time in 30 cities, with their summer time rules: `worldclock`, `worldclock tokyo london`, `worldclock list`. Needs the clock set (`date sync`). |
  | `mqtt` | An MQTT client: `mqtt set host broker.local`, `mqtt pub home/temp 21.5`, `mqtt sub home/#`. Pico 2 W. |
  | `maze` | Find the way out of random mazes that grow every level. `H` shows the way (costs 10 s). Best times are kept. |

| | | |
|:-:|:-:|:-:|
| ![settings](docs/settings.png)<br>`settings` | ![scripts](docs/scripts.png)<br>Pipes and scripts | ![maze](docs/maze.png)<br>`maze` |

##  0.51: more packages, tidier pkg

- **Seven new packages**, installed with `pkg install NAME` and run by typing the name:

  | Package | What it does |
  |---|---|
  | `blocks` | A falling-blocks puzzle: fill rows to clear them. Best score is kept. |
  | `calc` | A scientific calculator: `calc 2^10/3`, or interactive with variables (`x = 2*pi`), `deg`/`rad`, `ans`, `0x` and `0b` numbers. |
  | `convert` | Units: `convert 5 km mi`, `convert 72 f c`, `convert 100 c` (all temperature units), `convert list`. |
  | `hexview` | `hexview FILE`: page through any file in hex, go to an offset, find text or bytes. |
  | `mines` | Find the hidden mines from the numbers around them (3 sizes). |
  | `notes` | Quick dated notes: `notes add TEXT`, `notes find WORD`, or browse them with `notes`. |
  | `timer` | A stopwatch with laps, and a countdown: `timer 5m`, `timer 1:30`. |

- **`pkg installed`** shows each package's size and file count, and works without Wi-Fi.
- **`pkg remove`** shows what it will delete and asks `[y/N]` first (`-y` skips the question). It also warns when another installed package needs the one you remove.
- **[Your first package](pkg/README.md#your-first-package)**: a step-by-step guide to writing and publishing a package.
- **Fixes:** the web IDE console no longer repeats what you type into a program, and `sysinfo.c` shows the real uptime.

| | | |
|:-:|:-:|:-:|
| ![blocks](docs/blocks.png)<br>`blocks` | ![units](docs/units.png)<br>`units` (was `calc`) | ![notes](docs/notes.png)<br>`notes` |

##  0.5: web IDE, packages, updates over Wi-Fi, network clock

These need the Pico 2 W firmware (`calcide-0.66-rp2350w.uf2`) and Wi-Fi. Details are in **[WIRELESS.md](WIRELESS.md)**.

- **Web IDE:** `httpd` now also gives you an IDE in the browser. Click **Code** next to a `.c` file to get an editor with line numbers. **Compile** shows the errors and jumps to the first one, and **Run** starts the program on the PicoCalc. Its output appears in the browser, and you can type input to it there. **Stop** works like the break key.
- **Package manager:** `pkg list`, `pkg install snake`, `pkg remove snake`, `pkg update`, `pkg upgrade`, `pkg search WORD`, `pkg info NAME`. Packages come from the [`pkg/`](pkg/) folder of this repository and install to `/pkg/NAME/`. A package with a main program is compiled to `/bin/NAME.cbc`, so you start it by typing its name. The first packages are `snake`, `bigclock`, `weather` and `rpn` (0.51 adds seven more). [pkg/README.md](pkg/README.md) explains how to make one.
- **Firmware updates over Wi-Fi:** `update` checks [`dist/latest.txt`](dist/latest.txt), downloads the right firmware for your board, verifies its SHA-256 and installs it. The stand-alone `.uf2` build flashes itself and restarts. The SD boot launcher build replaces its `.bin` on the SD card. `update check` only looks, and `update file X.bin` installs a firmware file from the SD card on any board.
- **Network clock:** after joining Wi-Fi, the clock is set from `pool.ntp.org`. `date` shows the date and time, `date zone -5 us` sets the time zone and US daylight saving (`eu` for Europe), and `date set 2026-12-03 14:05` sets it by hand. Files now get real dates. HTTPS checks certificate dates once the clock is known. In C, `time(0)` returns real Unix time, and the new `date_now(v)` and `date_str(buf)` give the local date.
- **Fix:** Wi-Fi no longer freezes on a real Pico 2 W. CalcIDE could start with interrupts switched off, which stopped the network stack from ever running.

##  0.4: wireless (Pico 2 W)

With a **Raspberry Pi Pico 2 W** in the PicoCalc and the new `calcide-0.4-rp2350w.uf2` firmware, CalcIDE gets Wi-Fi. The full guide is **[WIRELESS.md](WIRELESS.md)**.

- **`wifi`**: `scan`, `join NAME [PASS]`, `auto`, `saved`, `forget`, `off`. Networks are saved on the SD card and joined automatically when needed.
- **`ping HOST`**.
- **`wget URL [FILE]`**: HTTP and **HTTPS**, with certificates checked against `/bin/wireless/certs.pem`. `gh:USER/REPO/PATH` downloads from GitHub. Downloads are capped at 2 MB/s by default (`download_limit` in `/bin/wireless/net.cfg`).
- **`httpd`**: a **web file manager**. From a phone or PC browser, browse the SD card, upload, download, edit, rename and delete. It's protected by a PIN shown on the PicoCalc.
- **`xfer wifi`**: the USB file transfer, over Wi-Fi. `calcxfer.py wifi:ADDRESS …`, with a PIN.
- **Networking in C**: `net_connect`, `tls_connect`, `net_send`/`net_recv`/`net_gets`/`net_puts`, `net_listen`/`net_accept`, `udp_open`/`udp_send`/`udp_recv`, `ping`, `http_get`, `http_get_str`. There are two new examples: `netfetch.c` and `chatserver.c`.
- **`net`** shows and changes the settings. Everything wireless lives in **`/bin/wireless/`** on the SD card: `net.cfg`, `networks.cfg` and `certs.pem`.

The RP2040 builds and the plain Pico 2 build stay without networking. The commands are there, but they say that the board has no Wi-Fi.

##  0.35: calcfetch and disk-image drives

- **`calcfetch`:** a fastfetch-style system summary beside a calculator logo. It shows the OS, chip and clock, uptime, display, memory, disk, mounted drives, page file, battery, temperature and sound, followed by the colour palette.
- **Disk images as drive letters:** `mount games.img D:` attaches a FAT image file from the SD card as drive D: (up to four drives, D: to Z:, optionally read-only). `cd D:`, `ls`, `cp`, `edit`, `run` and C programs all work on it. `mkimg FILE.img MB [LABEL]` makes a blank formatted image, `drives` lists everything, and `unmount D:` detaches one. Images can be nested, and an image that is in use can't be deleted.
- **`--image card.img` on the PC build:** run CalcIDE with a disk image as its SD card, for example a `dd` dump of your real card.

### Windows image editor

`dist/calcimg.exe` is a Windows program that creates `.img` disk images from 32 MB to 2 GB, and lets you add, extract, rename and delete the files inside them. Mount the result with `mount card.img D:`. See [tools/calcimg/README.md](tools/calcimg/README.md).

##  0.34: tracker, sound shaping, WAV export, USB transfer

- **`tracker FILE.song`:** a step editor for songs. Four channel columns, one row per sixteenth note. Type `a`–`g` for notes and `k s h o p t l y` for drums; an empty cell holds the note above it. Enter plays from the current bar, Ctrl+S saves an ordinary `.song` file, and Ctrl+W also renders a `.wav`. It opens any `.song` that fits the 1/16 grid, including the bundled ones. F1 lists every key.
- **Sound shaping:** `AT120` attack and `RL400` release in ms, `VB0`–`VB9` vibrato, `C4~G4/2` pitch slides, `TP+5` / `TP-2` transpose, and `C4/16*3` for any multiple of a length. `songs/shapes.song` demonstrates each one.
- **Save to WAV:** `play FILE.song -o out.wav` (or any notes) renders to the SD card instead of the speakers: 8-bit mono, 16 kHz. From C, use `play_to_wav(notes, path)`.
- **USB file transfer:** type `xfer`, then on the PC run `python3 tools/calcxfer.py PORT put hello.c` (also `get`, `ls`, `mkdir`, `rm`, `bye`). Every file is CRC-checked, and you don't need to take the SD card out.

##  0.33: a little synthesizer

`play` is now a 4-channel synthesizer mixed in software at 16 kHz.

- **Several channels at once:** separate them with `|`.
- **Instruments:** five waveforms: `ISQ` square, `IPLS` pulse, `ITRI` triangle, `ISAW` saw, `ISIN` sine. Each channel has its own volume (`V0`–`V9`).
- **Drums:** a synthesized kit (no samples needed): `K` kick, `SN` snare, `HH` closed and `OH` open hi-hat, `CP` clap, `TH`/`TL` high and low tom, `CY` crash.
- **Repeats:** `[ ... ]x4`, and they nest.
- **Song files:** `.song` files hold one line per channel (`1:` to `4:`). Play one with `play FILE.song` or `play("@/path.song")` from C.

```
play T128 IPLS L8 [E5 G5 A5 G5]x2 | ITRI V9 A2/2 F2/2 | [K HH SN HH]x2
```

**[SONGS.md](SONGS.md) is the full guide to playing and writing songs**, with a step-by-step song-writing demo and a C demo (`jukebox.c`).

`install` puts thirteen songs in `/calcide/songs/`:

| Song | What it tests |
|---|---|
| `demo.song` | every instrument, then every drum (start here) |
| `sunrise.song` | the tutorial song built step by step in SONGS.md (0:36) |
| `shapes.song` | the 0.34 effects: envelopes, vibrato, slides and transpose |
| `beat.song` | drums only: rock, funk, claps, a tom fill |
| `ode.song` | Ode to Joy: melody, bass and drums |
| `furelise.song` | Für Elise: two triangle-wave "hands" |
| `canon.song` | Pachelbel's Canon: three voices entering one by one |
| `chiptune.song` | an original 4-channel chiptune with arpeggios |
| `lavalamp.song` | *Lava Lamp Dream*: a 70s psychedelic E dorian vamp with organ and saw-wave lead (1:20) |
| `tangerine.song` | *Tangerine Sitar*: a raga in D phrygian dominant over a drone, with tom "tabla" (1:18) |
| `velvetfuzz.song` | *Velvet Fuzz*: a heavy A minor riff, organ verse and a pentatonic solo (1:20) |
| `caravan.song` | *Cosmic Caravan*: a G mixolydian groove with sine "flute" and wah stabs (1:23) |
| `mandala.song` | *Electric Mandala*: F lydian; it floats, builds into a groove, then drifts away (1:20) |

`tools/songcheck.py` checks that a song's channels are all the same length. `examples/drums.c` plays melody, bass and drums from C, and `examples/jukebox.c` builds tunes at run time, turns the keyboard into a drum pad and plays song files from a menu.

##  0.3

- **Melodies:** `play("T140 C4 E4 G4/2 R C5")` from C, or the `play` command. Notes, sharps and flats, octaves, lengths, dotted notes, rests, tempo.
- **WAV playback:** `play_wav("song.wav")` or the `wav` command. 8- and 16-bit PCM, mono or stereo, up to 48 kHz, through the speakers.
- **GPIO and UART for hardware projects:** `gpio_mode`, `gpio_write`, `gpio_read`, and `uart_open`, `uart_putc`, `uart_getc`, `uart_puts` and friends. UART0 is on GP0/GP1 and UART1 on GP4/GP5. The pins the PicoCalc itself uses are refused, so a program can't break the screen, keyboard or SD card. There's also a `gpio` command, plus `blink.c` and `serial.c` examples.
- **Command history is saved** to `/calcide/history.txt` (at most 16 KB, oldest commands dropped first), so Up-arrow works across restarts.
- **`selftest`:** checks memory, the SD card (read, write and speed), the page file, the compiler and VM end to end, battery, temperature and clock. It then asks you to confirm the screen, a key press and the speaker. `selftest quick` skips the questions.

##  0.2

- **64-bit `double` and `long long`.** `float` stays 32-bit and fast; `double` is a true IEEE double, so `printf("%.15f")` means what it says.
- **More C:** variadic functions of your own (`<stdarg.h>`, `vprintf` and friends), `setjmp`/`longjmp`, `#` stringizing in macros, designated initializers (`.x = 1`, `[3] = 5`) and compound literals (`(struct pt){1, 2}`).
- **Better compile errors:** each error shows the line with a caret under the column, and up to 10 errors are reported per compile instead of just the first.
- **A faster VM:** computed-goto dispatch, plus fused instructions for compare-and-branch, store-and-discard and global loads.
- **Several files open in the editor** as tabs (F6/F7 to switch, Ctrl+W to close; `max_files` sets the limit), and **auto-closing** brackets and quotes.
- **New settings:** `cpu_mhz_idle` and `cpu_mhz_run` (a slow clock at the prompt, a fast one while compiling and running), a boot screen (`splash`, `splash_ms`, `splash_image` for your own `.bmp`), `break_key`, `show_stats`, `auto_close` and `max_files`.

| | | |
|:-:|:-:|:-:|
| ![Boot screen](docs/splash.png)<br>Boot screen | ![date](docs/date.png)<br>`date` | ![bigclock](docs/bigclock.png)<br>`pkg install bigclock` |


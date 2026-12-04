# CalcIDE command reference

Commands are case-insensitive. Arguments are separated by spaces, and double quotes group words (`echo "two  spaces"`). Paths can be absolute (`/calcide/examples`) or relative to the current directory, and `.` and `..` work as usual.

If a word isn't a command or an alias, CalcIDE looks for a program with that name: `NAME.cbc` in the current directory, then in `/bin`. So `primes` runs `primes.cbc`, like on DOS.

`help` lists every command and `help CMD` shows its usage. Synonyms are listed together below.

## Contents

- [Line editing keys](#line-editing-keys)
- [System](#system)
- [Display and sound](#display-and-sound)
- [SD card and files](#sd-card-and-files)
- [Programming](#programming)
- [The page file: pf](#the-page-file-pf)
- [Wireless (Pico 2 W)](#wireless-pico-2-w)
- [Date and time](#date-and-time)
- [Shell conveniences](#shell-conveniences)
- [make: projects with several files](#make-projects-with-several-files)
- [Pipes and scripts](#pipes-and-scripts)
- [Settings: set](#settings-set)

## Line editing keys

| Key | Action |
|---|---|
| Left / Right, Home / End (Ctrl+A / Ctrl+E) | move in the line |
| Backspace / Del | delete |
| Up / Down | previous / next command from history |
| Tab | complete a command name or a path (press again to list matches) |
| Ctrl+U or Esc | clear the line |
| Ctrl+K | delete to the end of the line |
| Ctrl+C or Brk | cancel the line, or stop a running program |

## System

| Command | What it does |
|---|---|
| `battery` | Battery level in percent with a bar graph, and whether it is charging (read from the keyboard controller). |
| `shutdown [N]` | Power off, after N seconds if given. Any key cancels the countdown. The keyboard controller cuts power a few seconds after the request. |
| `reset [N]`, `restart [N]` | Restart the device, after N seconds if given. |
| `mem`, `free` | Total SRAM, free heap, largest free block, the memory programs will get, the memory kept back (the Wi-Fi reserve), and the code cache. `mem cache clear` empties the code cache. |
| `uptime` | Time since boot. |
| `version`, `ver` | CalcIDE and compiler version, chip and build date. |
| `calcfetch` | System information beside a calculator logo, in the style of fastfetch: OS, chip and clock, uptime, display, memory, disk, mounted drives, page file, battery, temperature, sound, and the 16 colours. |
| `temp` | The RP2350's (or RP2040's) internal temperature sensor, in °C and °F. |
| `clock [MHZ]` | Show the CPU clock and the three clock settings. With a number, set the base clock (48–300 on RP2350, saved as `cpu_mhz`; 0 restores the chip's default). Hold Esc at power-on to skip a bad setting. |
| `clock idle MHZ` | The clock at the prompt and in the editor (`cpu_mhz_idle`; 0 = the base clock). |
| `clock run MHZ` | The clock while compiling and running programs (`cpu_mhz_run`; 0 = the base clock). |
| `backlight [N] [KBD]` | Screen backlight 0–255, and optionally the keyboard backlight. Saved. |
| `exit` | Leave CalcIDE. The Pico restarts, which with the PicoCalc SD boot launcher installed lands back in its menu. A stand-alone install just restarts CalcIDE. |
| `bye` | Say goodbye and power off. |
| `settings [PAGE]` | The full-screen settings app. Pages: display, editor, colours, sound, system, screen, wireless, clock, packages. Up/Down pick, Left/Right or Enter change, Esc goes back. Changes are saved at once. |
| `lock` | Lock the PicoCalc until the lock PIN is typed. Set the PIN in `settings system`, or with `set lock_pin PIN` (`set lock_pin off` removes it). |
| `top` | The task manager: CPU use and its history, temperature, RAM, SD, page file and battery meters, and the tasks (shell, services, cron jobs). Up/Down choose; on a cron job `R` runs it and `K` removes it, `C` opens the cron editor. Esc quits. |
| `cron` | List the scheduled commands, when each runs next, and how it went last time. |
| `cron add every N[s\|m\|h] CMD` | Run CMD every N seconds (10 at least), minutes or hours. |
| `cron add at HH:MM CMD` | Run CMD every day at that time (needs the clock: `date sync`). |
| `cron remove N`, `cron run N`, `cron reload` | Remove job N, run it now, re-read `/bin/settings/cron.txt` after editing it. Jobs run while the shell prompt waits for a key. |
| `cron edit` | The cron editor: Up/Down choose, `A` add, Enter edit, `D` delete, `R` run now, Esc quit. |
| `screenshot` | Save the screen as `/files/screenshots/shot-NNNN.bmp`. **Ctrl+F2** does the same anywhere. Text only: pixel graphics are not in it. |
| `bootsel` | Reboot into the RP2350/RP2040 USB bootloader to flash a new `.uf2`. |

```
/> battery
Battery: 87%  on battery
[#################...]
/> shutdown 10
Power off in 10 s (any key cancels)
/> clock
CPU clock: 150.000 MHz
```

## Display and sound

| Command | What it does |
|---|---|
| `width [40\|64]` | 40 columns (8×10 font) or 64 columns (5×10 font), always 32 rows. Saved. |
| `font [8x10\|5x10]` | The same switch, named by font. `font dos` and `font small` also work. |
| `cls`, `clear` | Clear the screen. |
| `color FG [BG]` | Default shell colours, 0–15 or names. Saved. |
| `color list` | Show the 16 colours with their numbers and names. |
| `color theme NAME`, `theme NAME` | Set shell and editor colours together: `dos`, `classic`, `turbo`, `green`, `amber`, `paper`, `matrix`, `night`. |
| `cursor [on\|off]` | Show or hide the cursor. `cursor block` / `cursor underline` sets its shape. Saved. |
| `beep [HZ] [MS]` | Play a tone (default 880 Hz, 200 ms). 20–20000 Hz, up to 10 s. |
| `mute [on\|off]` | Mute or unmute all system and program sounds. With no argument it toggles. Saved. |

```
/> width 64
64 x 32
/> color yellow blue
/> theme green
/> beep 440 500
```

## SD card and files

| Command | What it does |
|---|---|
| `ls [-l] [PATH...]` | List a directory, sorted, directories first. Colours: directories blue, `.c`/`.h` green, `.cbc` yellow. |
| `dir [PATH]` | Long listing with sizes (same as `ls -l`). |
| `cd [DIR]` | Change directory. With no argument, go to `home` from the settings. |
| `pwd` | Print the current directory. |
| `fm [DIR] [DIR]` | Two-pane file manager. Tab/Left/Right switch panes, Enter opens, `E` edit, `X` run, `C`/F5 copy, `M`/F6 move, `N`/F7 new folder, `R` rename, `D`/F8/Del delete. Esc quits into the active folder. |
| `encrypt FILE [-b 128\|256\|512] [-o OUT]` | Encrypt with a password (PBKDF2-SHA256, ChaCha20, HMAC-SHA256) into `FILE.enc`. 512 is two 256-bit layers. |
| `decrypt FILE.enc [-o OUT] [-c]` | Decrypt; a wrong password or a changed file is refused before anything is written. `-c` prints to the screen. On a PC: `tools/calcide_decrypt.py`. |
| `mkdir [-p] DIR...`, `md` | Make directories; `-p` creates parents as needed. |
| `rmdir DIR`, `rd` | Remove an empty directory. |
| `rm [-r] PATH...`, `del` | Remove files; `-r` removes directories and everything in them. |
| `cp FROM TO`, `copy` | Copy a file. If TO is a directory, the file keeps its name. |
| `mv FROM TO`, `ren` | Move or rename a file or directory (replaces an existing file). |
| `cat FILE...`, `type` | Print files. |
| `more FILE` | Print a file one screen at a time (any key: next page, q: stop). |
| `touch FILE` | Create an empty file. |
| `hex FILE` | Hex dump. |
| `df` | Total, used and free space on the SD card, and on each image drive. |
| `tree [DIR]` | Directory tree with file sizes, the totals, and SD card usage. |
| `sd`, `sdcard` | Card information: present, SDHC/SDSC, mounted, file system (FAT16/FAT32/exFAT), label, size, free. |
| `mount` | Mount the card (after swapping cards), reload the settings, and list the drives. |
| `mount IMAGE.img [D:] [ro]` | Mount a FAT disk image file as a drive letter (see *Disk images and drive letters* below). `mount --image IMAGE.img D:` also works. |
| `unmount D:` | Unmount an image drive. |
| `unmount`, `umount` | Unmount every image drive, then flush and unmount the card so it can be removed safely. |
| `drives` | List C: (the SD card) and every mounted image drive with its type, size, free space, image file and label. |
| `mkimg FILE.img MB [LABEL]` | Create a blank, formatted FAT image of 1–2047 MB (FAT12, FAT16 or FAT32 by size). |
| `sync` | Flush file system buffers to the card. |

```
/> mkdir -p /projects/game
/> cp /calcide/examples/life.c /projects/game
/> cd /projects/game
/projects/game> ls -l
    1275  life.c
1 entries, 1275 bytes
/projects/game> tree /projects
/projects
`-- game/
    `-- life.c 1275
1 directories, 1 files, 2 KB
```

### Disk images and drive letters

A disk image is a file holding a whole FAT file system: a dump of an SD card or USB stick, a floppy image, or one made with `mkimg`. `mount` attaches one as a drive letter, and from then on it works like a folder:

```
/> mkimg games.img 16 GAMES
/games.img: 16 MB, formatted - mount it with 'mount games.img D:'
/> mount games.img D:
games.img mounted as D: - try 'cd D:' or 'ls D:'
/> cp /calcide/examples/life.c D:/
/> cd D:
D:/> run life.c
D:/> drives
drive  type    size      free      image / label
C:     FAT32   30436 MB  29811 MB  SD card
D:     FAT16      16 MB     15 MB  /games.img (GAMES)
D:/> unmount D:
```

- **C:** (or `/`, or `sd:`) is always the SD card; **D: to Z:** are images, up to four at once. Without a letter, `mount` takes the first free one from D:.
- A path starting with `/` is on the SD card even when the current directory is on another drive, so programs and songs that use `/calcide/...` keep working. `D:name` is relative to the current directory when that is on D:, and to D:'s root otherwise.
- Every command and program sees image drives: `ls`, `cp`, `edit`, `cc`, `run`, `play`, `tracker`, `xfer`, and `fopen()` in C.
- `mv` between drives copies the file, then deletes the original.
- `ro` mounts read-only, so nothing on the image can change.
- An image can sit on another image (`mount D:/inner.img`). Unmount the inner drive first; CalcIDE refuses to unmount or delete an image while it is in use.
- Images of a whole SD card with a partition table work too: the first FAT partition is used. Images can be up to 2 GB. The image file is not defragmented, so a fragmented image is slower but still works.
- Drives are not remembered across a restart. To mount one at boot, add the command to `autoexec`, for example `set autoexec mount /games.img D:`.

On the PC build, `calcide --image card.img` (or `CALCIDE_IMAGE=card.img`) uses a disk image as the SD card instead of a folder. A `dd` copy of a real PicoCalc card works, and so does an image made with `mkimg`. Changes are written straight into the image, and `fsck.vfat` stays clean.

## Programming

| Command | What it does |
|---|---|
| `edit [FILE...]`, `ed` | Open the editor (see the README for its keys). Several files open as tabs: F6/F7 switch, Ctrl+W closes. F5 inside it compiles and runs. |
| `cc FILE.c` | Compile to `FILE.cbc` next to the source. Errors show `file:line: error: message`. |
| `cc FILE.c -o OUT.cbc [-v]` | Choose the output; `-v` prints sizes and the compiler's memory use. |
| `run FILE.c [ARGS]` | Compile, then run. |
| `run FILE[.cbc] [ARGS]` | Run a compiled program. Arguments go to `main(argc, argv)`. |
| `run pf:NAME [ARGS]` | Run a program stored in the page file, directly from flash. |
| `NAME [ARGS]` | Run `NAME.cbc` from the current directory or `/bin`. |
| `install [-f]` | Write the examples to `/calcide/examples`, the compiler source to `/calcide/cc`, and create `/bin`. Existing files are kept unless you give `-f`. |

A program that ends with a non-zero code shows `[exit code N]`. With `set show_stats 1`, every program ends with a summary instead:

```
[48211 instr, 12 ms, heap 3 KB, stack 152 B, exit 0]
```

A compile error shows the line with a caret under the problem. Up to 10 errors are reported at once:

```
multi.c:3:13: error: expected ';' at the end of the line
    3|     int x = 1
     |             ^
multi.c:5:12: error: expected expression
    5|     x = y +;
     |            ^
2 errors
```

A runtime error shows what happened and where:

```
Runtime error: division by zero
  at /err.c:1 in divide()
[exit code -1]
```

## The page file: pf

768 KB of on-board flash for named objects. Names are up to 39 characters, and `/` makes folders.

| Command | What it does |
|---|---|
| `pf set NAME VALUE...` | Store a text value. |
| `pf store FILE [NAME]` | Copy a file from the SD card into flash. The kind (`text`, `data`, `program`) is detected. |
| `pf get NAME FILE` | Copy an object back to the SD card. |
| `pf view NAME` | Print a text object. |
| `pf dump NAME` | Hex dump of any object. |
| `pf list` | Name, kind, size and pages of every object, plus free space. |
| `pf tree` | Objects as a tree, using `/` in names as folders. |
| `pf free` | Page file size, used and free space. |
| `pf wipe NAME` | Delete one object. |
| `pf format` | Erase the whole page file (asks for confirmation). |
| `pf run NAME [ARGS]` | Run a stored program (same as `run pf:NAME`). |

```
/> pf set notes/todo buy milk
/> pf store /bin/hi.cbc tools/hi
stored tools/hi (180 bytes)
/> pf tree
pf:
|-- notes/
|   |-- todo (var, 8)
|-- tools/
|   |-- hi (program, 180)
/> pf free
page file: 768 KB (192 pages of 4 KB)
 used   12 KB  (2 objects, directory 4 KB)
 free  756 KB
```

## Sound and hardware

| Command | What it does |
|---|---|
| `play NOTES...` | Play a tune. Notes are `C D E F G A B` with `#` or `b` and an octave (`C#4`, `Eb5`; the default octave is 4). `/N` sets the length (`/1 /2 /4 /8 /16 /32`, default `/4`), `.` makes a note dotted, `R` is a rest, `T140` sets the tempo, `L8` the default length and `O5` the default octave. The break key stops it. See the synthesizer reference below for channels, instruments and drums. |
| `play FILE.song` | Play a song file (e.g. `play /calcide/songs/chiptune.song`). |
| `play ... -o OUT.wav` | Render notes or a `.song` to a WAV file (8-bit mono, 16 kHz) instead of the speakers: `play /calcide/songs/caravan.song -o /caravan.wav`. |
| `wav FILE.wav` | Play an 8- or 16-bit PCM WAV file, mono or stereo, up to 48 kHz. |
| `tracker [FILE.song]` | A step editor for songs (see *The tracker* below). With no file, it edits `untitled.song`. |
| `xfer` | Copy files to and from a PC over USB until a key is pressed (see *USB file transfer* below). |
| `gpio` | List the GPIO pins programs may use: 0–5, 8, 9, 20–22 and 28. |
| `gpio PIN` | Read a pin. |
| `gpio PIN in\|out\|up\|down` | Set a pin's mode (`up`/`down` are inputs with a pull resistor). |
| `gpio PIN 0\|1` | Make a pin an output and set it. |
| `selftest [quick] [flash]` | Check RAM, the SD card (write, read back, speed), the page file, the compiler and VM (compiles and runs a test program), battery, temperature and clock. Then it shows colour bars and box lines, waits for a key, and plays three notes, asking y/n after each. `quick` skips the interactive part; `flash` also writes and erases a page-file object. |

### The synthesizer

Up to four channels play at once, separated by `|`, and they are mixed at 16 kHz. [SONGS.md](SONGS.md) is a full tutorial on writing songs and playing them from C.

| Token | Meaning |
|---|---|
| `C4` `D#5` `Eb3` | a note (A4 = 440 Hz) |
| `/1 /2 /4 /8 /16 /32`, `.` | length, dotted |
| `R` | rest |
| `K` `SN` `HH` `OH` `CP` `TH` `TL` `CY` | kick, snare, closed hi-hat, open hi-hat, clap, high tom, low tom, crash; they take lengths too: `HH/8` |
| `ISQ` `IPLS` `ITRI` `ISAW` `ISIN` | instrument: square, 25% pulse, triangle, saw, sine (default square) |
| `V0`..`V9` | channel volume (default 7) |
| `T120` | tempo in quarter notes per minute; the first `T` in the string sets the start for every channel |
| `L8`, `O5` | default length, default octave |
| `[ ... ]x3` | repeat (nests; `[ ]` alone repeats twice) |
| `AT120` `RL400` | attack and release time in ms (`AT0 RL0` = the default short, click-free envelope) |
| `VB0`..`VB9` | vibrato depth, about 5.5 Hz (`VB0` = off) |
| `C4~G4/2` | slide from C4 to G4 over the note's length |
| `TP+5` `TP-12` `TP0` | transpose the channel's following notes (not drums) by semitones |
| `C4/16*3` | a length times N (three sixteenths); also `R/1*4` |
| `@/path.song` | (from C) play a song file |

A `.song` file is plain text. `#` starts a comment, but only at the start of a line or after a space, since `C#` is a note. A line `1: ...` to `4: ...` adds to that channel, and a line without a number goes to channel 1. Lines for the same channel run on, one after another:

```
# my song
T120
1: ISQ O5 [E E F G G F E D]x2
2: ITRI V9 [C3/2 G2/2]x4
3: [K/4 HH/8 HH/8 SN/4 HH/8 HH/8]x4
```

```
/> play T160 E5/8 D#5/8 E5/8 D#5/8 E5/8 B4/8 D5/8 C5/8 A4/4.
/> play T120 C4 E4 G4 C5 | K/4 SN/4 K/4 SN/4
/> play /calcide/songs/ode.song
/> wav /music/intro.wav
/> gpio 2 1
GP2 = 1
/> selftest quick
CalcIDE 0.3 self test
memory     PASS  64 KB tested, 412 KB free, largest 398 KB
sd card    PASS  FAT32 32 KB verified, write 480 KB/s, read 1100 KB/s
...
```

### The tracker

`tracker FILE.song` edits a song as a grid: four channel columns, with one row per sixteenth note (16 rows per bar). A cell is a note, a drum, `---` (note off), or empty. An empty cell holds whatever is above it, so a C4 followed by three empty rows is a quarter note. Saving writes a normal `.song` file. The song ends at the end of the last bar that has something in it.

| Key | Action |
|---|---|
| `a`–`g` | a note at the octave shown in the title bar |
| `#` | raise the note a semitone |
| `+` / `-` | octave up / down (the cell, and the default for new notes) |
| `k s h o p t l y` | kick, snare, hi-hat, open hat, clap, high tom, low tom, crash |
| `r` | note off (a rest) |
| Space, Del, Backspace | clear the cell (Space also moves down) |
| `n` | step: how far the cursor moves after a note (1, 2, 4, 8 rows) |
| `i`, `[` `]` | the channel's instrument; its volume down / up |
| `{` `}` | tempo down / up by 5 |
| Arrows, Tab, PgUp/PgDn, Home/End | move (PgUp/PgDn move a bar) |
| Ins / Ctrl+K | insert / delete a row in this channel |
| Ctrl+D | copy this bar to the next bar |
| Enter | play from the start of this bar; F5 or Ctrl+R plays it all; break stops |
| Ctrl+S | save; Ctrl+W saves and also renders `FILE.wav` |
| F1 | help; Esc or Ctrl+Q quits (asks to save) |

Notes preview as you type them. Any `.song` opens if its notes fit the sixteenth-note grid (no `/32`). Slides, effects and tempo changes are dropped, and you're told when that happens.

### USB file transfer

`xfer` turns the USB serial port into a file server. Plug the PicoCalc into a PC and type `xfer` on it. Then, on the PC (Python 3; on Windows install `pyserial` first):

```
python3 tools/calcxfer.py /dev/ttyACM0 ls /
python3 tools/calcxfer.py /dev/ttyACM0 put game.c /code/
python3 tools/calcxfer.py /dev/ttyACM0 get /caravan.wav
python3 tools/calcxfer.py /dev/ttyACM0 mkdir /music put a.song /music/ put b.song /music/
python3 tools/calcxfer.py /dev/ttyACM0 bye
```

`xfer wifi` does the same over Wi-Fi on a Pico 2 W (see below and [WIRELESS.md](WIRELESS.md)).

The port is `/dev/ttyACM0` on Linux, `/dev/cu.usbmodem…` on macOS and `COM3` (or similar) on Windows. Every file is checked with a CRC-32. A destination ending in `/` keeps the file's name. Pressing any key on the PicoCalc, or `bye`, ends transfer mode. While it is on, the screen shows each file sent or received.

## Wireless (Pico 2 W)

These need the `rp2350w` firmware on a Pico 2 W. Other builds have the commands, but they say that the board has no Wi-Fi. The full guide is [WIRELESS.md](WIRELESS.md).

| Command | What it does |
|---|---|
| `wifi` | Connection status: network, address, gateway, signal. |
| `wifi scan` | Networks in range, strongest first. |
| `wifi join NAME [PASS] [--nosave]` | Joins a network and saves it in `/bin/wireless/networks.cfg` (asks for the password if needed). |
| `wifi auto` / `wifi saved` / `wifi forget NAME` / `wifi off` | Joins the first saved network in range / lists saved networks / deletes one / disconnects. |
| `net` | Shows the settings in `/bin/wireless/net.cfg`. |
| `net set KEY VALUE` | Changes and saves a setting, for example `net set download_limit 512`. |
| `net reload` / `net defaults` | Re-reads the files / puts every setting back to its default. |
| `ping HOST [-c N]` | Pings a host; `-c 0` keeps going until a key is pressed. |
| `wget URL [FILE] [-q] [--limit KB/s]` | Downloads over HTTP or HTTPS. URL may be `gh:USER/REPO/PATH` (or `gh:USER/REPO@BRANCH/PATH`). FILE `-` prints the download on the screen. |
| `share receive` | Wait for a file from another PicoCalc on the same Wi-Fi. Asks before saving it in `/files/shared`. |
| `share FILE [HOST[:PORT]]` | Send a file; without HOST it finds the PicoCalcs running `share receive`. |
| `httpd [PORT]` | Web file manager and web IDE for the SD card; open the address it shows and type its PIN (a new one each time, or a fixed one: `net set httpd_pin 2468`). **Code** opens a `.c` file in the editor, which has Compile, Run (on the PicoCalc, output in the browser), input and Stop. Any key on the PicoCalc stops the server when no program is running. |
| `xfer wifi` | File transfer over Wi-Fi, for `calcxfer.py wifi:ADDRESS`, with a PIN. |
| `pkg list` | Packages in the repository (`*` installed, `^` newer version available). |
| `pkg installed` | The installed packages with their version, size and number of files, and the total. Works without Wi-Fi. |
| `pkg search WORD` / `pkg info NAME` | Finds packages by name or description / shows one package's files, dependencies and status. |
| `pkg install NAME...` | Downloads to `/pkg/NAME/` (installing anything it `needs` first). Its main program is compiled to `/bin/NAME.cbc`, so you start it by typing `NAME`. |
| `pkg remove [-y] NAME...` | Deletes `/pkg/NAME/` and `/bin/NAME.cbc`. It shows the size and asks `[y/N]` first (`-y` skips the question), and warns if another installed package needs it. |
| `pkg update` / `pkg upgrade [NAME]` | Re-reads the package list (and shows which packages have updates) / installs the newer versions. |
| `update` | Checks for new CalcIDE firmware, asks, downloads it, checks its SHA-256 and installs it. The `.uf2` build flashes itself and restarts. The SD boot build replaces its `.bin` in the launcher's apps folder. |
| `update check` / `update -y` | Only reports whether there is a newer version / installs without asking. |
| `update notes` | What's new in the newest version. `update` shows the same before it asks to download. |
| `update file X.bin [--older]` | Installs a firmware `.bin` from the SD card. This works on every board, even without Wi-Fi. It says which version and board the file is for, and asks before installing an older version (even with `-y`; `--older` skips that question), the same version again, or a build for another board. One for another chip is refused. |
| `update rollback` | Go back to the firmware kept in `/bin/update/previous.bin` by the last update. A new firmware that fails to start 3 times is rolled back automatically. |

## Date and time

The PicoCalc has no battery-backed clock. On the Pico 2 W, the time is set from the network every time Wi-Fi joins (and again every 6 hours). On other boards, or offline, use `date set`. The time keeps running until the power goes off.

| Command | What it does |
|---|---|
| `date` | The local date and time, with the time zone and where the time came from. |
| `date sync [SERVER]` | Sets the clock now from a time server (`ntp_server` in net.cfg, default `pool.ntp.org`). |
| `date set YYYY-MM-DD [HH:MM[:SS]]` / `date set HH:MM[:SS]` | Sets the clock by hand, in local time. |
| `date zone HOURS [us\|eu\|none]` | The time zone and daylight saving rule, saved in net.cfg: `date zone -5 us` (New York), `date zone 0 eu` (London), `date zone +1 eu` (Paris), `date zone +5:30` (India). |
| `date utc` | The time in UTC and as Unix seconds. |

C programs: `time(0)` returns Unix time once the clock is set (seconds since power-on before that). `date_now(v)` fills `int v[8]` with year, month, day, hour, minute, second, weekday (0 = Sunday) and day of the year, in local time, and returns 0 if the time is not known. `date_str(buf)` writes `"2026-12-03 14:05:09"` into a 20-byte buffer.

## Shell conveniences

| Command | What it does |
|---|---|
| `help [CMD]` | List commands, or show one command's usage. |
| `history [-c]` | Numbered command history; `-c` clears it, including the saved copy. History is saved to `/calcide/history.txt` (at most 16 KB, oldest first to go) and reloaded at boot; `set history_save 0` turns that off. |
| `!!`, `!N` | Repeat the last command, or command number N. |
| `alias` | List aliases. |
| `alias NAME=COMMAND` | Define an alias (saved in `/bin/settings/settings.conf`). Words typed after the alias are appended. |
| `alias NAME COMMAND...` | The same, without `=`. |
| `unalias NAME` | Remove an alias. |
| `echo TEXT` | Print text. |
| `sleep [S]` | Wait S seconds (Ctrl+C stops). |

```
/> alias ll=ls -l
/> alias ex=cd /calcide/examples
/> ex
/calcide/examples> ll
```

## make: projects with several files

A folder with a `project.txt` is a project:

```
# project.txt
name: game
files: main.c player.c map.c
```

| Command | What it does |
|---|---|
| `make` | Build the project in this folder into `NAME.cbc`. The files are compiled together as one program, so a function in one file can be called from another (declare it first, or put the declarations in a `.h`). |
| `make run [ARGS]` | Build it and run it. |
| `make clean` | Remove `NAME.cbc`. |
| `make new FOLDER` | Start a project: `project.txt`, `main.c`, `util.c` and `util.h`. |

In the editor, **F5** and **F9** build the whole project when the file (or a `.h` next to it) belongs to one, and an error opens the file it is in.

## Pipes and scripts

| Syntax / command | What it does |
|---|---|
| `A \| B` | B reads what A prints. Several stages work: `cat log.txt \| grep -i err \| wc -l`. |
| `CMD > FILE`, `CMD >> FILE` | Write (or append) the output to a file. |
| `CMD < FILE` | The command reads its input (keys, `gets`, `read`) from a file. |
| `grep [-i -v -c -n -q] TEXT [FILE...]` | Lines containing TEXT. `-i` any case, `-v` the others, `-c` count, `-n` line numbers, `-q` quiet (only the result code). |
| `head [-N] [FILE]`, `tail [-N] [FILE]` | The first or last N lines (10). |
| `wc [-l -w -c] [FILE...]` | Count lines, words and bytes. |
| `sort [-r -n -f -u] [FILE]` | Sort lines: reverse, numeric, ignore case, drop repeats. |
| `setting PKG KEY [VALUE]` | Read (or change) a package's setting, from `/bin/settings/PKG.cfg` or the default in its `settings.txt`. In scripts: `dest=$(setting toolbox dest)`. |
| `sh FILE [ARGS]` | Run a script. A script in the current folder or a `script_path` folder (`/bin` by default; `set script_path /bin:/scripts`) also runs by typing `NAME`. |

Scripts are one command per line, with `#` comments, and:

| In a script | Meaning |
|---|---|
| `NAME=value`, `$NAME`, `${NAME}` | Variables. |
| `$1`..`$9`, `$0`, `$#`, `shift` | Arguments, script name, how many. |
| `$?` | The last command's result (0 = it worked). |
| `$(cmd)` | The output of a command. |
| `let N = EXPR` | Integer arithmetic: `+ - * / %` and brackets. |
| `read NAME` | Read a line into a variable. |
| `if COND` / `else` / `end` | `fi` works as `end`. |
| `while COND` / `end` | `done` works as `end`. `break`, `continue`. |
| `for X in a b *.c 1..10` / `end` | Words, file patterns and number ranges. |
| `exit [N]` | Stop, with result N. |

A condition is a comparison (`$n < 10`, `$a == yes`, `!=`, `<=`, `>=`, `>`), `exists PATH`, `isdir PATH`, `isfile PATH`, `ok`/`failed` (the last command), `true`/`false`, `not COND`, or any command (true if it worked, such as `grep -q x f.txt`).

```
# backup.sh: copy every .c file to /backup
mkdir /backup
n=0
for f in *.c
  cp $f /backup/$f
  let n = $n + 1
end
echo copied $n files
```

## Settings: set

| Command | What it does |
|---|---|
| `set` | List every setting and its value. |
| `set KEY VALUE`, `set KEY=VALUE` | Change a setting, apply it, and save `/bin/settings/settings.conf`. |
| `set save` | Write the file now. |
| `set reload` | Re-read the file (after editing it by hand). |
| `set defaults` | Back to the factory settings. |

The keys are listed in the README under *Settings: settings.conf*. Some examples:

```
/> set tabsize 2
/> set keyword_color lightred
/> set autoexec ex
/> set prompt $p$g
/> set vm_mem_kb 128
/> set break_key esc
/> set splash_image /pics/boot.bmp
/> set splash_ms 5000
/> set max_files 6
/> set show_stats 1
```

# CalcIDE command reference

Commands are case-insensitive. Arguments are separated by spaces, and double quotes group words (`echo "two  spaces"`). Paths can be absolute (`/bin/pkg/examples`) or relative to the current directory, and `.` and `..` work as usual.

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
- [Pipes and scripts](#pipes-and-scripts)
- [Packages](#packages)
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
| `shutdown [N]` | Power off, after N seconds if given. Any key cancels the countdown. The keyboard controller cuts power a few seconds after the request. |
| `reset [N]`, `restart [N]` | Restart the device, after N seconds if given. |
| `mem`, `free` | Total SRAM, free heap, largest free block, the memory programs will get, the memory kept back (the Wi-Fi reserve), and the code cache. `mem cache clear` empties the code cache. |
| `version`, `ver` | CalcIDE and compiler version, chip and build date. |
| `exit` | Leave CalcIDE. The Pico restarts, which with the PicoCalc SD boot launcher installed lands back in its menu. A stand-alone install just restarts CalcIDE. |
| `lock` | Lock the PicoCalc until the lock PIN is typed. Set the PIN in `settings system`, or with `set lock_pin PIN` (`set lock_pin off` removes it). |
| `cron` | List the scheduled commands, when each runs next, and how it went last time. |
| `cron add every N[s\|m\|h] CMD` | Run CMD every N seconds (10 at least), minutes or hours. |
| `cron add at HH:MM CMD` | Run CMD every day at that time (needs the clock: `date sync`). |
| `cron remove WORD` | Remove every job whose command starts with WORD (for a package's `remove:` hook: `cron remove mypkg`). |
| `cron remove N`, `cron run N`, `cron reload` | Remove job N, run it now, re-read `/bin/settings/cron.txt` after editing it. Jobs run while the shell prompt waits for a key. |
| `cron edit` | The cron editor: Up/Down choose, `A` add, Enter edit, `D` delete, `R` run now, Esc quit. |
| `i2c scan` | The I2C bus on the pins in settings (`i2c_sda`, `i2c_scl`; GP4/GP5 to start with): every address that answers, as a table. |
| `i2c read ADDR [REG] [N]`, `i2c write ADDR BYTE...` | Read N bytes (from register REG), or write bytes, to the part at ADDR (`0x48`). |
| `screenshot` | Save the screen as `/files/screenshots/shot-NNNN.bmp`. **Ctrl+F2** does the same anywhere. Text only: pixel graphics are not in it. |
| `bootsel` | Reboot into the RP2350/RP2040 USB bootloader to flash a new `.uf2`. |

```
/> shutdown 10
Power off in 10 s (any key cancels)
/> set cpu_mhz 200
```

The live system monitor (`top`), the settings app (`settings`), and the clock, battery and temperature readouts are packages: `pkg install top settings`.

## Display

| Command | What it does |
|---|---|
| `cls`, `clear` | Clear the screen. |
| `cursor [on\|off]` | Show or hide the cursor. `cursor block` / `cursor underline` sets its shape. Saved. |
| `beep [HZ] [MS]` | Play a tone (default 880 Hz, 200 ms). 20–20000 Hz, up to 10 s. |

```
/> set width 64
/> set fg yellow
/> set bg blue
/> beep 440 500
```

Colours, fonts and width are settings (`set KEY VALUE`, or `settings`). Colour themes are the `theme` package.

## SD card and files

| Command | What it does |
|---|---|
| `ls [-l] [PATH...]` | List a directory, sorted, directories first. Colours: directories blue, `.c`/`.h` green, `.cbc` yellow. |
| `dir [PATH]` | Long listing with sizes (same as `ls -l`). |
| `cd [DIR]` | Change directory. With no argument, go to `home` from the settings. |
| `pwd` | Print the current directory. |
| `mkdir [-p] DIR...`, `md` | Make directories; `-p` creates parents as needed. |
| `rmdir DIR`, `rd` | Remove an empty directory. |
| `rm [-r] PATH...`, `del` | Remove files; `-r` removes directories and everything in them. |
| `cp FROM TO`, `copy` | Copy a file. If TO is a directory, the file keeps its name. |
| `mv FROM TO`, `ren` | Move or rename a file or directory (replaces an existing file). |
| `cat FILE...`, `type` | Print files. |
| `more FILE` | Print a file one screen at a time (any key: next page, q: stop). |
| `touch FILE` | Create an empty file. |
| `mount` | Mount the card (after swapping cards), reload the settings, and list the drives. |
| `mount IMAGE.img [D:] [ro]` | Mount a FAT disk image file as a drive letter (see *Disk images and drive letters* below). `mount --image IMAGE.img D:` also works. |
| `unmount D:` | Unmount an image drive. |
| `unmount`, `umount` | Unmount every image drive, then flush and unmount the card so it can be removed safely. |
| `drives` | List C: (the SD card) and every mounted image drive with its type, size, free space, image file and label. |
| `sync` | Flush file system buffers to the card. |

```
/> mkdir -p /projects/game
/> cp /bin/pkg/examples/life.c /projects/game
/> cd /projects/game
/projects/game> ls -l
    1275  life.c
1 entries, 1275 bytes
```

The two-pane file manager of 0.66 is now the `fm` package (one pane: Enter opens, `c` copies, `m` moves, `d` deletes, `n` makes a folder).

### Disk images and drive letters

A disk image is a file holding a whole FAT file system: a dump of an SD card or USB stick, or a floppy image (make one on a PC: `mkfs.vfat -C games.img 16384`). `mount` attaches one as a drive letter, and from then on it works like a folder:

```
/> mount games.img D:
games.img mounted as D: - try 'cd D:' or 'ls D:'
/> cp /bin/pkg/examples/life.c D:/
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
- Every command and program sees image drives: `ls`, `cp`, `edit`, `cc`, `run`, packages, and `fopen()` in C.
- `mv` between drives copies the file, then deletes the original.
- `ro` mounts read-only, so nothing on the image can change.
- An image can sit on another image (`mount D:/inner.img`). Unmount the inner drive first; CalcIDE refuses to unmount or delete an image while it is in use.
- Images of a whole SD card with a partition table work too: the first FAT partition is used. Images can be up to 2 GB. The image file is not defragmented, so a fragmented image is slower but still works.
- Drives are not remembered across a restart. To mount one at boot, add the command to `autoexec`, for example `set autoexec mount /games.img D:`.

On the PC build, `calcide --image card.img` (or `CALCIDE_IMAGE=card.img`) uses a disk image as the SD card instead of a folder. A `dd` copy of a real PicoCalc card works, and so does an image made with `mkfs.vfat`. Changes are written straight into the image, and `fsck.vfat` stays clean.

## Programming

| Command | What it does |
|---|---|
| `edit [FILE...]`, `ed` | Open the editor (see the README for its keys). Several files open as tabs: F6/F7 switch, Ctrl+W closes. F5 inside it compiles and runs. |
| `cc FILE.c` | Compile to `FILE.cbc` next to the source. Errors show `file:line: error: message`. |
| `cc FILE.c -o OUT.cbc [-v]` | Choose the output; `-v` prints sizes and the compiler's memory use. |
| `run FILE.c [ARGS]` | Compile, then run. |
| `run FILE[.cbc] [ARGS]` | Run a compiled program. Arguments go to `main(argc, argv)`. |
| `run pf:NAME [ARGS]` | Run a program stored in the page file, directly from flash. |
| `NAME [ARGS]` | Run `NAME.cbc` from the current directory or `/bin`, or an installed package's command. |
| `cc FILE.c -q` | Compile quietly: only errors and warnings are shown. |
| `cc -n FILE.c` | Only check it: the errors, or `no errors`; nothing is written. |

A program that ends with a non-zero code shows `[exit code N]`. With `set show_stats 1`, every program ends with a summary instead:

```
[12 ms, memory 380 KB, heap 3 KB, stack 152 B, reserve 16 KB, exit 0]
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

## Sound: the play package

`beep` is built in, and programs have `play()`, `play_wav()` and the sound built-ins. The `play` command is a package (`pkg install play`; `pkg install songs` adds 13 songs in `/bin/pkg/songs`):

| Command | What it does |
|---|---|
| `play NOTES...` | Play a tune. Notes are `C D E F G A B` with `#` or `b` and an octave (`C#4`, `Eb5`; the default octave is 4). `/N` sets the length (`/1 /2 /4 /8 /16 /32`, default `/4`), `.` makes a note dotted, `R` is a rest, `T140` sets the tempo, `L8` the default length and `O5` the default octave. The break key stops it. Quote notes that use `|` for channels: `play "C4 E4 \| K SN"`. |
| `play FILE.song` | Play a song file (e.g. `play /bin/pkg/songs/chiptune.song`). |
| `play FILE.wav` | Play an 8- or 16-bit PCM WAV file, mono or stereo, up to 48 kHz. |
| `play ... -o OUT.wav` | Render notes or a `.song` to a WAV file (8-bit mono, 16 kHz) instead of the speakers. |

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
/> play "T120 C4 E4 G4 C5 | K/4 SN/4 K/4 SN/4"
/> play /bin/pkg/songs/ode.song
/> play /music/intro.wav
```

### USB file transfer: the xfer package

`xfer` (`pkg install xfer`) turns the USB serial port into a file server. Plug the PicoCalc into a PC and type `xfer` on it. Then, on the PC (Python 3; on Windows install `pyserial` first):

```
python3 tools/calcxfer.py /dev/ttyACM0 ls /
python3 tools/calcxfer.py /dev/ttyACM0 put game.c /code/
python3 tools/calcxfer.py /dev/ttyACM0 get /caravan.wav
python3 tools/calcxfer.py /dev/ttyACM0 mkdir /music put a.song /music/ put b.song /music/
python3 tools/calcxfer.py /dev/ttyACM0 bye
```

The port is `/dev/ttyACM0` on Linux, `/dev/cu.usbmodem…` on macOS and `COM3` (or similar) on Windows. Every file is checked with a CRC-32. A destination ending in `/` keeps the file's name. Pressing any key on the PicoCalc, or `bye`, ends transfer mode. While it is on, the screen shows each file sent or received.

## Wireless (Pico 2 W)

These need the `rp2350w` firmware on a Pico 2 W. Other builds have the commands, but they say that the board has no Wi-Fi. The full guide is [WIRELESS.md](WIRELESS.md).

| Command | What it does |
|---|---|
| `wifi` | Connection status: network, address, gateway, signal, and the clocks (CPU, and the radio's SPI clock, which stays at 37.5 MHz at any CPU speed). |
| `wifi scan` | Networks in range, strongest first. |
| `wifi join NAME [PASS] [--nosave]` | Joins a network and saves it in `/bin/wireless/networks.cfg` (asks for the password if needed). |
| `wifi auto` / `wifi saved` / `wifi forget NAME` / `wifi off` | Joins the first saved network in range / lists saved networks / deletes one / disconnects. |
| `net` | Shows the settings in `/bin/wireless/net.cfg`. |
| `net set KEY VALUE` | Changes and saves a setting, for example `net set download_limit 512`. |
| `net reload` / `net defaults` | Re-reads the files / puts every setting back to its default. |
| `wget URL [FILE] [-q] [--limit KB/s]` | Downloads over HTTP or HTTPS. URL may be `gh:USER/REPO/PATH` (or `gh:USER/REPO@BRANCH/PATH`). FILE `-` prints the download on the screen. |
| `pkg list` | Packages in the repository (`*` installed, `^` newer version available). |
| `pkg installed` | The installed packages with their version, size and number of files, and the total. Works without Wi-Fi. |
| `pkg search WORD` / `pkg info NAME` | Finds packages by name or description / shows one package's files, dependencies and status. |
| `pkg install NAME...` | Downloads to `/home/downloads/pkg/NAME`, installs anything it `needs` first, then moves it to `/bin/pkg/NAME`. Its main program is compiled to `/bin/pkg/NAME/NAME.cbc`, so you start it by typing `NAME`. |
| `pkg remove [-y] NAME...` | Deletes `/bin/pkg/NAME` and its commands. It shows the size and asks `[y/N]` first (`-y` skips the question), and warns if another installed package needs it. |
| `pkg refresh` / `pkg update [NAME]` | Re-reads the package list / installs the newer versions. |
| `update` | Checks for new CalcIDE firmware, asks, downloads it, checks its SHA-256 and installs it. The `.uf2` build flashes itself and restarts. |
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
/> alias ex=cd /bin/pkg/examples
/> ex
/bin/pkg/examples> ll
```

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
/> set prompt "[$t $b] $p$g"     (time and battery: [14:05 87%] /> )
/> set vm_mem_kb 128
/> set break_key esc
/> set splash_image /pics/boot.bmp
/> set splash_ms 5000
/> set max_files 6
/> set show_stats 1
```

## Packages

`pkg` installs packages into `/bin/pkg/NAME`; their commands work at once. See the README's *Packages* section for the layout and `pkg.txt`.

| Command | What it does |
|---|---|
| `pkg list`, `pkg search WORD`, `pkg info NAME` | The packages there are (from the repository, and the SD card's `/packages`). |
| `pkg install NAME...` | Install, with what each needs; `pkg install /path/folder` installs a folder. |
| `pkg installed` | What is installed; `^` marks a newer version. |
| `pkg update [NAME]` | Replace old versions with new ones (your `data:` files are kept). `upgrade` is the same. |
| `pkg refresh` | Fetch the package list again. |
| `pkg remove [-y] NAME...`, `pkg purge NAME` | Remove packages and their commands; `purge` also removes their settings. A package's `remove:` command runs first. |
| `pkg` | A summary (packages there are, installed, with updates), then the usage. |
| `pkg outdated [-r]` | The installed packages with newer versions (`-r` fetches the list first). |
| `pkg files NAME` | Every file an installed package put on the card, with sizes (and its headers in `/include`). |
| `pkg reinstall NAME...` | Install again, even when it is up to date. |
| `pkg new NAME` | A package folder to start from, in the current folder: `pkg.txt` and `NAME.c`. |
| `pkg check FOLDER` | Is a package folder ready? Reads its `pkg.txt`, checks what it `needs`, and compiles its program. |
| `pkg publish FOLDER` | Checks it, then writes its entry for `pkg/index.txt` to `FOLDER/index-entry.txt` (and shows it), ready to commit. |
| `pkg autoremove [-y]` | Removes packages that came in only because another needed them, once nothing needs them. |
| `setting PKG [KEY [VALUE]]` | Show or change a package's settings. |

A mistyped name gets a suggestion (`did you mean: snake?`), and typing a command that a package you haven't installed would bring says so (`pkg install snake`). `pkg info` also shows the installed size and which packages need it.

`pkg install classic` installs what 0.66 had built in: `settings`, `fm`, `top`, `fmt`, `c`, `xfer`, `play`, `songs`, `theme` and `examples`.

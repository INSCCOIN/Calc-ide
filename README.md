# CalcIDE 1.3

**A self-hosting C IDE for the ClockworkPi PicoCalc.** It boots into a DOS-style command line. From there you write, edit, compile and run C entirely on the PicoCalc, with no PC involved. Source, compiler and programs all live on the SD card.

## Credits

CalcIDE builds on these projects:

| Project | Used for |
|---|---|
| [INSCCOIN/CalcOS](https://github.com/INSCCOIN/CalcOS) | The LCD, keyboard and SD-card drivers (adapted), the flash STORE design that became `pf`, the boot-time safe mode and the sound code. |
| [clockworkpi/PicoCalc](https://github.com/clockworkpi/PicoCalc) | Hardware reference: pin map, ST7365P init sequence, keyboard-controller registers (`picocalc_keyboard/reg.h`), battery and power-off protocol, and the SD boot launcher (`pico_multi_booter`) memory layout. |
| [raspberrypi/pico-sdk](https://github.com/raspberrypi/pico-sdk) | The SDK the firmware is built on (BSD-3-Clause). |
| [FatFs by ChaN](https://elm-chan.org/fsw/ff/), via [zephyrproject-rtos/fatfs](https://github.com/zephyrproject-rtos/fatfs) | The FAT12/16/32 and exFAT file system with long file names (FatFs licence, in `lib/fatfs`). |
| [dhepper/font8x8](https://github.com/dhepper/font8x8) | The IBM PC style 8×8 glyphs behind the 8×10 MS-DOS font (public domain). |
| X11 misc-fixed `5x8` by Markus Kuhn | The glyphs behind the 5×10 font for 64-column mode (public domain). |

Everything else is new: the Tiny-C compiler, the bytecode VM, the shell, the editor, the console, the page file and the tests. It is MIT licensed, like CalcOS.

---

| | | |
|:-:|:-:|:-:|
| ![The shell](docs/shell.png)<br>The shell | ![The editor](docs/editor.png)<br>The editor | ![64 columns](docs/editor64.png)<br>64 columns |
| ![Mandelbrot](docs/mandel.png)<br>A program (mandel.c) | ![Settings](docs/settings.png)<br>`settings` (a package) | ![Packages](docs/pkg.png)<br>`pkg` |

More in **[the screenshot gallery](docs/SCREENSHOTS.md)**.

## CalcIDE 1.3

1.3 updates 1.0, 1.1 and 1.2 in place: run `update` (or flash the `.uf2`), then `pkg update`.

- **The editor checks C as you type.** About a second after you stop typing, it compiles the file in the background (nothing is written). The first error's line number turns red, the word at the error gets a dotted red underline, and the status line shows the message while the cursor is on that line. An error in an included header shows as `file: message`. Turn it off with *Editor → Live error check* in `settings` (or `set live_check 0`).
- **Jump to a function:** **F10** (or Ctrl+U) lists the functions in the file. Typing narrows the list, and Enter goes there.
- **`cc -n FILE.c`** only checks a file and writes nothing. `cc FILE.c -o OUT.cbc -q` compiles quietly.
- **Packages can clean up when they are removed.** A `remove:` line in `pkg.txt` is a command that `pkg remove` runs first, for example `remove: cron remove mypkg`. `cron remove WORD` removes every job whose command starts with WORD.
- **I2C for sensors.** `i2c scan` lists every address that answers, and `i2c read`/`i2c write` talk to a part. Programs use `i2c_open`, `i2c_write`, `i2c_read` and `i2c_close`. The pins are settable (*System → I2C SDA/SCL pin*), GP4 and GP5 to start with; SDA can be GP0, 4, 8 ... 28 and SCL is the pin after it. `adc_read(28)` reads GP28, the one free analog pin (0-4095 for 0-3.3 V).
- **New packages:**

  | Package | What it is |
  |---|---|
  | `calc` | A scientific and programmer's calculator: history, variables, hex/binary/octal, bit operators, degrees or radians; `calc 2^10+1` answers on the command line |
  | `plot` | Graphs y = f(x) (up to four at once) with zoom, pan and trace, drawn with `gfx` |
  | `forth` | A small Forth: colon words, `if`/`do`/`begin` loops, `create ... does>`, `see`, `include`, words for the screen and sound |
  | `ftp` | An FTP server for the SD card: FileZilla, Windows Explorer or the `ftp` command; one PC at a time, passive and active mode |
  | `asm` | `asm FILE.c` shows the VM bytecode under each line of the C source |
  | `json` | `json.h`, a JSON reader (paths like `list[1].name`) and writer, and a `json FILE [PATH]` command |
  | `2048`, `blocks` 2.0, `delve` | Games on `game.h`: sliding number tiles, falling blocks (now with a landing outline and a hold piece) and a ten-level roguelike |
  | `scope` | A slow oscilloscope on GP28 and a 4-channel logic analyser on the GPIO pins, with trigger, hold and CSV export |
  | `serial` | A serial terminal for an Arduino, a GPS module or another board (UART on GP0/1 or GP4/5) |
  | `sensors` | `sensors.h` for I2C thermometers (TMP102, LM75, MCP9808), clock modules (DS3231, DS1307) and small OLEDs (SSD1306, SH1106), and a `sensors` command that shows them live |
  | `morse` | Type text and hear it as Morse code, or practise reading it by ear |
  | `wiki` | Linked notes: `[[page]]` jumps to another note; search, backlinks and an index |
  | `circuits` | Resistor colour codes (both ways, drawn), Ohm's law, LED resistor and voltage divider sums |
  | `sysmon` | Live graphs of free memory, CPU temperature and battery, with an optional CSV log |
  | `life3d` | Cellular automata in a 12x12x12 cube, drawn with `gfx3d` |

  `game` 1.2 adds the symbols `()*^=,<>_%'[]&\|~#$@;"{}` to `g_text`.

## CalcIDE 1.2

1.2 updates 1.0 and 1.1 in place: run `update` (or flash the `.uf2`), then `pkg update`.

- **Faster drawing, done by the firmware.** Three new built-ins do the pixel work that C programs did before:
  - `fill_tri8` fills a triangle in an 8-bit buffer. It can test and write a depth buffer, and it can blend a shade across the triangle.
  - `hline8` draws one clipped row.
  - `show8` sends only the parts of a picture that changed since the last frame.

  `gfx` and `gfx3d` use the first two, and `game.h`'s `g_show()` uses `show8`, so games and animations send less to the screen. The `gfx3d` demo draws 100 frames in about 0.1 s on a PC, down from about 0.24 s in 1.1. On the PicoCalc it should be faster by a similar amount, but that hasn't been measured yet.
- **Smooth shading in 3D.** `d3_smooth(1)` works out the light at each corner and blends it across the triangle (Gouraud shading), so spheres, toruses and cylinders look round. **S** turns it on and off in the demo. Corner normals are made once for each mesh; call `d3_normals(m)` after you move its vertices.
- **calcfetch at power-on:** turn on *Package: calcfetch → At power-on* in `settings` (or `setting calcfetch boot 1`). Any package can do the same with a `boot` setting.
- **Battery and clock in the prompt:** `$t` is the time (HH:MM), `$d` the date, `$b` the battery (with `+` while charging), and `$$` a `$`. For example: `set prompt "[$t $b] $p$g"`.
- **pkg:**
  - `pkg autoremove` removes packages that were only installed because another package needed them, once nothing needs them any more. `installed.txt` marks those packages `auto`.
  - `pkg publish FOLDER` checks a package, then writes its index entry (`index-entry.txt`) ready to add to the repository. It warns you if the version hasn't been raised.
  - `needs-fw: 1.2` in `pkg.txt` sets the oldest firmware a package works with. Older firmware says so clearly instead of failing to compile. `game`, `gfx` and `gfx3d` 1.1 need 1.2.

## CalcIDE 1.1

1.1 updates 1.0 in place: no reflash with BOOTSEL and no SD card format. Run `update` (or flash the `.uf2`), then `pkg update` for the new settings app.

- **Wi-Fi works at every CPU speed.** The radio's SPI clock now follows the CPU clock and stays at 37.5 MHz. In 1.0 it was only right at 300 MHz, so on a fresh card (150 MHz) `wifi scan` and `wifi join` failed. `wifi status` shows both clocks.
- **Editor: find and replace.** **F4** or **Ctrl+Y** asks what to find and what to put instead, then stops at each match: **y** replaces it, **n** skips it, **a** replaces all the rest, **Esc** stops.
- **Editor: split view.** **F2** or **Ctrl+P** shows two files, one above the other, each with its own status line. **Ctrl+E** moves between them, and F6/F7 change the file in the half you are in. With one file open, F2 asks which file to show below.
- **A new settings app** (`pkg install settings`, or `pkg update`). It has sections: System, Display, Colours, Editor, Sound, Memory and speed, Keyboard, Wi-Fi, and one per package. **Left/Right** change any value: numbers step, on/off flips, colours and choices go round. **H** explains the selected setting, with its range and default. **R** resets it to the default, **D** the whole section. The Colours section previews the shell and editor colours as you change them.
- **pkg is easier to work with:**
  - `pkg new NAME` makes a package folder to start from.
  - `pkg check FOLDER` says whether it is ready and compiles it.
  - `pkg files NAME` lists what a package put on the card.
  - `pkg outdated` lists packages with updates.
  - `pkg reinstall NAME` installs a package again.
  - `pkg` alone gives a summary.
  - `pkg info` shows the size and which packages need it.
  - A mistyped name gets a "did you mean", and typing the name of a package you haven't installed says `pkg install NAME`.
- **New packages:**
  - **gfx**: 2D drawing on top of `game.h`. Circles, ellipses, triangles, any polygon (filled or outlined), rounded boxes, thick lines, flood fill, clipping, colour ramps and gradients, palette fades, big text, `g_printf`, block copy and scrolling, and 8- and 24-bit BMP images.
  - **gfx3d**: filled, flat-shaded 3D with a depth buffer. It has a camera (`d3_look_at`), a light, and cube, box, sphere, cylinder, cone, pyramid, torus and checkerboard floor meshes. It also loads Wavefront `.obj` files and draws depth-tested lines and points, with a wireframe mode. A 160x160 picture shown 2x needs 75 KB.
  - **calcfetch**: your PicoCalc at a glance, like neofetch. It shows chip, CPU speed and temperature, memory, SD card, uptime, packages, Wi-Fi, battery and the colours, beside a picture of a calculator.
| | |
|:-:|:-:|
| ![calcfetch](docs/calcfetch.png)<br>`calcfetch` | ![gfx3d](docs/gfx3d.png)<br>`gfx3d.h`: a lit scene with a depth buffer |

- **New built-in:** `sysinfo(key, buf, max)` gives the firmware version, chip, RAM and SD card sizes, uptime, and the CPU and radio clocks.

## CalcIDE 1.0: a lean core, and everything else as packages

1.0 is a hard restructure of 0.66. The firmware keeps only what has to be in it; the rest moved to packages you install when you want them.

**The core:** the compiler, the VM, the editor, the shell, the package manager, the page file and code cache, and Wi-Fi (`wifi`, `net`, `wget`, `date`). Also kept small and built in: `cron` (the scheduler), `mount`, `debug` (step, break, print), `lock`, `screenshot` and sound for programs.

**Faster.** The VM's inner loop runs from SRAM instead of flash, dispatches through tables kept in RAM, checks memory with one compare where it can, and counts its time slice only on jumps and calls. The compiler fuses common instruction pairs (`LLD`, `LDWO`, increments whose value is dropped), moves a `for` loop's step after the body, drops tests on constant conditions, and lexes faster. Measured on the PC build in instructions executed:

| | 0.66 | 1.0 | |
|---|---|---|---|
| benchmark program (`pkg install benchpkg`) | 8.30 G | 6.70 G | 1.24x fewer |
| the self-hosted compiler compiling `cc.c` | 1.29 G | 0.79 G | 1.64x fewer |
| the native compiler compiling `cc.c` | 27.6 M | 22.2 M | 1.24x fewer |

On the PicoCalc, running the VM from SRAM instead of through the flash cache should add to this; it has not been measured on the hardware yet.

**Smaller.** The firmware is 28% to 44% smaller and needs less static RAM (more for programs):

| | 0.66 flash | 1.0 flash | 1.0 static RAM |
|---|---|---|---|
| RP2350 (Pico 2) | 677 KB | 380 KB | 74 KB |
| RP2350 + Wi-Fi (Pico 2 W) | 1,084 KB | 787 KB | 117 KB (0.66: 159 KB) |
| RP2040 (Pico) | 694 KB | 392 KB | 63 KB |
| RP2040 + Wi-Fi (Pico W) | - | 809 KB | 106 KB |

**Packages, Linux-style.** `pkg install NAME` downloads (or copies from the SD card's `/packages` folder) into a staging folder, `/home/downloads/pkg/NAME`, installs what it needs first, then moves it to `/bin/pkg/NAME` and clears the staging folder. A package's command (`NAME.cbc`, compiled from its `run:` file) and its `.sh` scripts work at once: the shell finds them in `/bin/pkg/commands.txt`. Headers go to `/include`, themes to `/bin/themes`. `pkg update` replaces old versions (keeping your `data:` files); `pkg remove` takes the package and its commands away. See [Packages](#packages).

**What moved to packages:** `settings` (it can change everything: CPU speeds, memory sizes, colours, keyboard, Wi-Fi and every package's settings), `fm`, `top`, `fmt`, the `c` prompt, `xfer` (USB file transfer), `play` and the songs, `theme`, and the examples. **`pkg install classic`** installs all of them.

**What was dropped:** encryption (`encrypt`, `decrypt`, `vault`), the `learn` course, `httpd` and the web IDE, `share`, `make`, `tracker`, `selftest`, `calcfetch` (back as a package in 1.1), disk-image drives (`mkimg`), wireless `xfer`, and the SD boot launcher builds.

**New built-ins for packages:** `system(cmd)` runs a built-in shell command, `exec_after(cmd)` runs a command once the program has ended, `conf_key(i, buf, max)` lists the settings, `usb_read`/`usb_write` use the USB serial port directly, `listdir(path, buf, max)` lists a folder and `stat_path(path, info)` tells if a path is a file or folder. See [compiler.md](compiler.md).

**Also new:** a new boot screen, the Pico W (RP2040 + Wi-Fi) build, and `cc FILE -q` (quiet). `.cbc` programs from 0.66 still run, and C that compiled on 0.66 still compiles.

> **From 0.66 or older, 1.0 and later need a fresh start.** Flash the `.uf2` with BOOTSEL and format the SD card (FAT32), then copy the release's `sdcard/` folder onto it. Settings and programs from 0.66 are not carried over. From 1.0, `update` is enough.

Older versions: [docs/HISTORY.md](docs/HISTORY.md).

## Contents

- [What's in it](#whats-in-it)
- [Downloads and flashing](#downloads-and-flashing)
- [First boot](#first-boot)
- [Packages](#packages)
- [Quick start](#quick-start)
- [The display](#the-display)
- [The editor](#the-editor)
- [Settings: settings.conf](#settings-settingsconf)
- [The page file](#the-page-file)
- [Memory](#memory)
- [Building](#building)
- [Tests](#tests)
- [Troubleshooting](#troubleshooting)
- [Project layout](#project-layout)

The full command reference is in **[commands.md](commands.md)**. The C dialect, built-in library and VM are covered in **[compiler.md](compiler.md)**. Playing and writing music is covered in **[SONGS.md](SONGS.md)**. Wi-Fi and downloads are covered in **[WIRELESS.md](WIRELESS.md)**.

## What's in it

- **A shell** with 65 command names (DOS and Linux synonyms: `dir`/`ls`, `del`/`rm`, `type`/`cat`, ...), pipes, redirection, scripts, history, tab completion and aliases. The core commands: `ls cd pwd cat cp mv rm mkdir edit cc run debug pf pkg mem ver help clear history update wifi net wget date cron mount set setting lock screenshot`, plus `grep head tail wc sort more sh touch echo sleep alias`. Installed packages add their own commands.
- **A full-screen editor** with line numbers, syntax colouring (keywords, types, strings, comments, numbers, preprocessor), auto-indent, auto-closing brackets and quotes, Ctrl+F search, F4 find and replace, F2 split view (two files), go-to-line, line cut/copy/paste, several files open as tabs, and a status line showing the file name, cursor position and free memory in KB. **F5** compiles and runs; a compile error jumps straight to the offending line, opening the right file if the error is in a header.
- **A C compiler** (Tiny-C dialect, closer to "most of C") that runs on the RP2350. It handles `char`, `short`, `int`, `long`, 64-bit `long long`, `unsigned`, 32-bit `float` and 64-bit `double`, structs, unions, enums, typedefs, pointers to pointers, function pointers, arrays (multi-dimensional too), designated initializers, compound literals, variadic functions, `malloc`/`free`, `setjmp`/`longjmp`, `switch`, `goto`, `static`, and a real preprocessor with `#include`, `#define` (with parameters and `#` stringizing), `#if`/`#ifdef`/`#elif`. Comments can be `//`, `/* */` or `##`. Compile errors show the line with a caret, and up to 10 are reported at once.
- **It is self-hosting.** The compiler is written in the dialect it accepts. Compiled by itself and run on the VM, it produces a byte-identical copy of itself. The test suite checks this on every run.
- **A bytecode VM** with runtime checks. It catches null pointers, out-of-bounds memory access, stack overflow, division by zero, bad `free()`, and calls through null function pointers. Errors report the function and source line, and Ctrl+C breaks out of any program.
- **203 built-in functions**: stdio (including files on the SD card), string, ctype, stdlib, math, and PicoCalc hardware (screen, colours, keyboard, sound, melodies, WAV files, GPIO, UART, backlight, battery, CPU speed, temperature, pixels, and the page file).
- **A page file (`pf`)**: 768 KB of on-board flash for named objects. It stores text, data and even programs, which can run straight from flash. The design follows CalcOS's STORE.
- **All settings live in `/bin/settings/settings.conf`** on the SD card (`set KEY VALUE`, or the `settings` package): colours (shell and editor syntax colours), width/font, cursor, sound, backlight, idle and run clock speeds, boot screen, break key, memory sizes, prompt, autoexec and aliases.

## Downloads and flashing

Everything is in `dist/`:

| File | For |
|---|---|
| `calcide-1.3-rp2350w.uf2` | PicoCalc with a **Raspberry Pi Pico 2 W** (RP2350 + Wi-Fi) |
| `calcide-1.3-rp2350.uf2` | PicoCalc with a **Raspberry Pi Pico 2** (RP2350), no networking |
| `calcide-1.3-rp2040w.uf2` | PicoCalc with a **Raspberry Pi Pico W** (RP2040 + Wi-Fi) |
| `calcide-1.3-rp2040.uf2` | PicoCalc with a **Raspberry Pi Pico** (RP2040), no networking |
| `calcide-1.3-*.bin` | Plain firmware images, used by `update` (or `update file NAME.bin`) |
| `latest.txt` | The newest version, with each file's size and SHA-256, read by `update` |
| `calcide-1.3.zip` | Everything above, the source, the documentation, and `sdcard/` (the packages, for an SD card) |

Hold BOOTSEL on the Pico, plug in USB, and copy the `.uf2` onto the drive that appears. From a running CalcIDE, `bootsel` does the same without opening the case.

The RP2350 is the main target. The RP2040 builds have the same features with half the RAM: programs get about 150 KB instead of about 400 KB, and the compiler cannot compile its own (large) source there. On the Pico W, Wi-Fi and HTTPS leave less still; it is the tightest of the four.

## First boot

1. Format an SD card as FAT32 and copy the release's `sdcard/` folder onto it, so that it has `/packages`. (Without it, `pkg` downloads packages over Wi-Fi instead.)
2. Put it in the PicoCalc and switch on. CalcIDE creates `/bin/settings/settings.conf`, `/bin/pkg`, `/home` and `/include`.
3. Type **`pkg list`** to see the packages, and **`pkg install classic`** for everything 0.66 had built in, or `pkg install examples` for just the example programs.
4. `cd /bin/pkg/examples`, then `run hello.c`.

Holding **Esc** while switching on starts in safe mode, which skips the saved CPU clock and the `autoexec` command.

The console is mirrored to **USB serial** at any baud rate (`/dev/ttyACM0`, or a COM port). That terminal can also type into CalcIDE, so the arrow keys work there too.

## Packages

```
/bin/pkg/NAME/            an installed package: its files, pkg.txt, NAME.cbc
/bin/pkg/installed.txt    NAME VERSION lines
/bin/pkg/commands.txt     the commands packages give (the shell reads it)
/home/downloads/pkg/NAME  staging while installing; emptied afterwards
/include                  headers from packages (#include <game.h>)
/packages/NAME            packages on the SD card (from the release zip)
```

| | |
|---|---|
| `pkg list`, `pkg search WORD`, `pkg info NAME` | what there is |
| `pkg install NAME...` | install, with what it needs; `pkg install /path/folder` installs a folder |
| `pkg installed` | what is installed (`^` marks a newer version) |
| `pkg update [NAME]` | replace old versions with new ones; your `data:` files are kept |
| `pkg refresh` | fetch the package list again |
| `pkg remove [-y] NAME`, `pkg purge NAME` | remove a package and its commands (purge: its settings too) |

A package is a folder with a `pkg.txt`:

```
version: 1.2
desc: what it does, in a line
run: main.c          compiled to NAME.cbc at install: the NAME command
needs: ui            installed first
data: notes.txt      the user's files: kept on update
remove: cron remove NAME   a command run by pkg remove, before the files go
files: main.c ui.h   (in the repository's index only; a local folder copies everything)
```

`.sh` files become commands too, `.h` files go to `/include`, `.theme` files to `/bin/themes`, and a `settings.txt` gives the package a page in `settings`. `tools/make_pkg_index.py` builds `pkg/index.txt`, which `pkg` reads from the repository named by `net set pkg_repo`.

The packages in this repository: `2048`, `asm`, `basic`, `benchpkg`, `bigclock`, `blocks`, `browse`, `c`, `calc`, `calcfetch`, `calendar`, `ccsrc` (the compiler's source, for self-hosting), `circuits`, `classic`, `db`, `delve`, `examples`, `fm`, `fmt`, `forth`, `ftp`, `game`, `gfx` (2D), `gfx3d` (3D), `ha`, `hexedit`, `json`, `life3d`, `mail`, `maze`, `mines`, `morse`, `mqtt`, `notes`, `notify`, `play`, `plot`, `rpn`, `rss`, `scope`, `sensors`, `serial`, `settings`, `snake`, `songs`, `sysmon`, `theme` and `theme-forest`/`-ocean`/`-sunset`, `timer`, `toolbox`, `top`, `ui`, `units`, `unzip`, `weather`, `wifitool`, `wiki`, `worldclock`, `xfer` and `zip`.

## Quick start

```
/> pkg install examples
/> cd /bin/pkg/examples
/bin/pkg/examples> edit hello.c        (F5 = compile and run, Esc = quit)
/bin/pkg/examples> run fib.c           (compiles if needed, then runs)
/bin/pkg/examples> cc primes.c         (compile only: writes primes.cbc)
/bin/pkg/examples> primes              (run a .cbc by name, like DOS)
/bin/pkg/examples> run pfdemo.c        (a program that keeps data in flash)
```

To self-host the compiler on the device:

```
/> pkg install ccsrc                        (the compiler's source, in /bin/pkg/ccsrc)
/> cc /bin/pkg/ccsrc/cc.c -o /bin/cc.cbc   (native compiler builds the VM compiler)
/> run /bin/cc.cbc hello.c -o hello.cbc    (the VM compiler, written in Tiny-C, compiles)
/> run hello.cbc
```

## The display

The panel is 320×320 pixels. CalcIDE uses 32 rows of 10-pixel text in two modes:

| Mode | Font | Grid | Why |
|---|---|---|---|
| `width 40` | 8×10 (IBM PC style, MS-DOS look) | **40 × 32** | 320 / 8 = 40 |
| `width 64` | 5×10 (X11 fixed 5×8) | **64 × 32** | 320 / 5 = 64, the narrowest legible glyph |

`font 8x10` and `font 5x10` are the same switch, seen from the font side. Both fonts include the CP437 shade, box-drawing and block characters (0xB0–0xDF), so programs can draw DOS-style frames.

There are 16 colours with the CGA/DOS palette, and the console understands ANSI escape sequences (colours, cursor movement, clearing). Programs written for a VT100 or ANSI.SYS display correctly.

## The editor

`edit FILE` opens the editor. If the file doesn't exist yet, it starts empty. `edit a.c b.h c.c` opens each file in a tab of its own. With more than one file open, the top row becomes a tab strip (`1:a.c* 2:b.h`), and `*` marks unsaved changes.

| Key | Action |
|---|---|
| Arrows, Home, End, PgUp, PgDn | move (Home toggles first non-blank / column 0) |
| Ctrl+T | jump to top / bottom |
| Ctrl+G | go to line |
| **Ctrl+F** | find (case-insensitive); **F3** or Ctrl+N finds the next |
| **F4** / Ctrl+Y | find and replace: at each match **y** replaces, **n** skips, **a** replaces all the rest, Esc stops; it goes on from the top back to where it started |
| **F2** / Ctrl+P | split view: two files, one above the other (asks for the second if only one is open); again to unsplit |
| Ctrl+E | the other half of the split |
| Ctrl+S | save |
| Ctrl+O | open a file in a new tab (or switch to it if it's open) |
| **F6 / F7** | previous / next tab |
| Ctrl+W | close the tab (asks to save) |
| Ctrl+X / Ctrl+C / Ctrl+V | cut / copy / paste line |
| Ctrl+D | duplicate line; Ctrl+K deletes the line |
| Tab | indent to the next tab stop (spaces) |
| `(` `[` `{` `"` `'` | with `auto_close` on, the closing half is inserted too; typing the closer steps over it, Backspace in an empty pair deletes both, and Enter between `{}` opens an indented block |
| **F10** / Ctrl+U | the functions in the file: type to narrow the list, Enter goes there |
| **F9** / Ctrl+B | compile; on an error the cursor jumps to the line |
| **F5** / Ctrl+R | save, compile and run |
| **F8** / Ctrl+L | format the C file (indentation and spacing, as `fmt`); with *Format on save* on, every save does it |
| F1 | help |
| Esc / Ctrl+Q | quit the editor (asks to save each modified file) |

In a `.c` file the editor also checks the code about a second after you stop typing: the first error's line number turns red, the word at the error is underlined, and the status line shows the message while the cursor is on that line (*Live error check* in settings).

Rows 1–30 hold text, row 0 shows key hints, and row 31 is the status line: file name (with `*` if modified), line, column and free memory in KB. In split view rows 1–14 are the top file and row 15 its status line, rows 16–30 the bottom file and row 31 its status line; the active half's status line starts with `>`.

## Settings: settings.conf

`/bin/settings/settings.conf` is plain text in `key = value` form, with `#` comments. CalcIDE writes it whenever you change a setting from the shell (`settings`, `color`, `width`, `cursor`, `mute`, `alias`, `set ...`). You can also edit it in the editor: `edit /bin/settings/settings.conf`, then `set reload`. (Before 0.6 it was `/CalcIDE.conf`; that file is moved here automatically.) Colours accept 0–15 or a name (`black red green brown blue magenta cyan lightgray darkgray lightred lightgreen yellow lightblue lightmagenta lightcyan white`).

| Key | Default | Meaning |
|---|---|---|
| `width` | 40 | 40 or 64 columns (`font` follows it) |
| `fg`, `bg` | lightgray, black | shell colours |
| `editor_fg`, `editor_bg` | white, blue | editor text |
| `keyword_color` | yellow | `if while return ...` |
| `type_color` | lightcyan | `int char struct ...` |
| `string_color` | lightgreen | strings and characters |
| `comment_color` | lightgray | comments |
| `number_color` | lightmagenta | numbers |
| `preproc_color` | lightred | `#include`, `#define` |
| `linenum_color` | cyan | the line-number gutter |
| `status_fg`, `status_bg` | black, cyan | editor title and status bars |
| `match_color` | brown | search match background |
| `syntax`, `line_numbers`, `autoindent` | 1 | editor switches |
| `tabsize` | 4 | 1–8 |
| `cursor`, `cursor_style` | 1, 0 | cursor on/off; 0 = underline, 1 = block |
| `mute`, `volume`, `key_click` | 0, 100, 0 | sound |
| `backlight`, `kbd_backlight` | 200, 64 | 0–255 |
| `cpu_mhz` | 0 | base clock; 0 = the chip's default (150 MHz RP2350, 125 MHz RP2040) |
| `cpu_mhz_idle` | 0 | clock at the prompt and in the editor (0 = `cpu_mhz`), e.g. 48 to save battery |
| `cpu_mhz_run` | 0 | clock while compiling and running programs (0 = `cpu_mhz`), e.g. 200 |
| `splash` | 1 | show the boot screen before the command line |
| `splash_ms` | 3000 | how long the boot screen stays (any key skips it) |
| `splash_image` | | a `.bmp` to show instead of the CalcIDE logo, e.g. `/boot.bmp` |
| `key_click_hz`, `key_click_ms` | 2000, 2 | the key click's pitch and length |
| `key_repeat_delay`, `key_repeat_rate` | 500, 12 | ms before a held key repeats (0 = no repeat), and repeats a second |
| `script_path` | /bin | folders searched for `NAME.sh`, separated by `:` |
| `lock_pin` | | a PIN asked at power-on and by `lock` (stored as `lock_hash`); empty = off |
| `break_key` | both | the key that stops a program: `both` (Ctrl+C or Brk), `ctrlc`, `brk` or `esc` |
| `show_stats` | 0 | after every program: instructions, time, heap and stack used, exit code |
| `auto_close` | 1 | editor: close brackets and quotes as you type |
| `live_check` | 1 | editor: when you stop typing in a `.c` file for a second, compile it and underline the first error |
| `max_files` | 4 | editor: files open at once (1–8) |
| `vm_mem_kb` | 0 | memory for programs; 0 = all free memory |
| `vm_stack_kb` | 32 | program stack |
| `wifi_reserve_kb` | 96 | Pico 2 W: kept free for Wi-Fi/HTTPS while Wi-Fi is on or the program has network calls |
| `wifi_off_reserve_kb` | 16 | the same when Wi-Fi is off and the program has none |
| `code_cache_kb` | 256 | flash for running programs in place, 0 = off (after a restart) |
| `i2c_sda`, `i2c_scl`, `i2c_khz` | 4, 5, 100 | the I2C pins and speed for `i2c` and `i2c_open()` (SDA on GP0, 4, 8 ... 28; SCL the pin after) |
| `history` | 32 | shell history lines (up to 200) |
| `history_save` | 1 | keep the history in `/calcide/history.txt` (16 KB at most) |
| `prompt` | `$p> ` | `$p` = current directory, `$g` = `>`, `$t` = time, `$d` = date, `$b` = battery, `$$` = `$` |
| `home` | `/` | start-up directory |
| `autoexec` | | a command run at boot (an alias can chain several) |
| `alias.NAME` | | `alias.ll = ls -l` |
| `lcd_bits`, `lcd_madctl`, `lcd_invert`, `bl_swap` | 16, 0x48, 1, 0 | panel quirks (see [Troubleshooting](#troubleshooting)) |

Themes set the shell and editor colours in one go: `theme dos`, `classic`, `turbo`, `green`, `amber`, `paper`, `matrix` or `night`.

### The boot screen

With `splash = 1`, CalcIDE shows a boot screen for `splash_ms` (3 seconds by default) before the command line, with a progress bar counting down; any key skips it. Point `splash_image` at a `.bmp` on the SD card to show your own picture instead of the logo; the 3-second timer stays the same. BMPs can be 1, 4, 8, 16, 24 or 32 bits per pixel (uncompressed), in any size: they are centred on the 320×320 screen and cropped if larger. Holding Esc at power-on skips the boot screen. If the image cannot be read, the logo is shown instead.

### CPU clocks

`cpu_mhz_idle` and `cpu_mhz_run` let the RP2350 run slowly while you type and quickly while it works: the run clock is switched on for `cc`, `run`, F5/F9 in the editor and programs run by name, and the idle clock comes back when they finish. Both are 0 by default, meaning "use `cpu_mhz`", so nothing changes until you set them:

```
clock idle 48       (saves battery at the prompt and in the editor)
clock run 200       (a mild overclock while compiling and running)
clock               (shows the current clock and all three settings)
```

Speeds above the chip's rating raise the core voltage first. If a setting stops the machine from booting, hold Esc while switching on (safe mode), then `clock 0`.

## The page file

`pf` manages 768 KB at the top of the Pico's flash: 192 pages of 4 KB, with page 0 used as a directory. Objects have names of up to 39 characters, and a `/` in a name shows up as a folder in `pf tree`. Reading costs no RAM, because objects are read in place through the XIP window. Programs (`.cbc`) stored there run directly from flash with `run pf:NAME`.

```
pf set greeting hello world     store a text value
pf store prog.cbc tools/prog    copy a file from the SD card
pf view greeting                print a text object
pf dump tools/prog              hex dump
pf list | pf tree | pf free     what's there and how much space is left
pf get tools/prog copy.cbc      copy an object back to the SD card
pf run tools/prog               run a program from flash
pf wipe greeting                delete one object
pf format                       erase everything (asks first)
```

From C: `pf_read(name, buf, max)` and `pf_write(name, buf, len)`.

Replacing an object writes the new copy first and switches the directory last, so a power cut cannot lose both. Flash wears out after roughly 100,000 erases per page, so the page file is for saving data, not for values that change every second.

## Memory

| | RP2350 | RP2040 |
|---|---|---|
| SRAM | 520 KB | 264 KB |
| firmware static RAM, no Wi-Fi (incl. 24/12 KB stack) | 74 KB | 63 KB |
| free heap at the prompt | ~450 KB | ~200 KB |
| memory a program gets (auto) | ~400 KB | ~150 KB |
| flash used by the firmware, no Wi-Fi | 380 KB | 392 KB |

The compiler, the editor buffer and the VM each allocate memory only while they run and free it on return, so each tool gets nearly all of RAM. `mem` shows the free heap, the largest free block, the reserve and the code cache. A program's code runs from flash (the code cache, or the page file with `pf run`), so only its data, heap and stack take RAM. On the Pico 2 W, 96 KB is kept back for Wi-Fi only while Wi-Fi is on or the program uses the network (16 KB otherwise). Compiling a small program takes about 70 KB, mostly the built-in library's declarations. Compiling the compiler itself takes about 300 KB natively, or about 330 KB of VM memory for the self-hosted version.

## Building

You need CMake, `arm-none-eabi-gcc`, Python 3 and pico-sdk 2.1 or newer.

```bash
export PICO_SDK_PATH=/path/to/pico-sdk
```

```bash
cmake -B build-pico2 -DPICO_BOARD=pico2 && cmake --build build-pico2 -j
```

```bash
cmake -B build-pico -DPICO_BOARD=pico && cmake --build build-pico -j
```

```bash
cmake -B build-pico2w -DPICO_BOARD=pico2_w && cmake --build build-pico2w -j
```

```bash
cmake -B build-picow -DPICO_BOARD=pico_w && cmake --build build-picow -j
```

`./tools/make_dist.sh` builds all four variants and the zip into `dist/`.

There is also a host build that runs the whole IDE in a terminal. In it, a directory stands in for the SD card and a file stands in for the flash page file:

```bash
make && CALCIDE_ROOT=sdroot ./build-host/calcide
```

## Tests

```bash
make test
```

This runs 52 checks:

- 15 C programs, each compiled by CalcIDE and run on the VM, with output compared against the same program built by the host gcc. They cover 64-bit arithmetic, `double` maths, variadic functions, `setjmp`, designated initializers, compound literals and stringizing.
- 11 deliberate errors: runtime errors, and compile errors including the multi-error report.
- The self-hosting check: the native compiler compiles `cc.c`, the VM-hosted compiler compiles `cc.c` again, and the two `.cbc` files must be identical; then the self-hosted compiler builds a working program.
- The firmware's FatFs layer against FAT32 and FAT16 disk images, checked afterwards with `fsck.vfat`.
- The boot-screen BMP decoder on 1, 4, 8, 24 and 32-bit images, checked pixel by pixel against PIL.
- Every song has channels of equal length.
- Scripted shell and editor sessions (tabs, auto-close, `show_stats`, the page file, packages installed from `/packages`, `play`), and history surviving a restart.
- The `xfer` package against `tools/calcxfer.py` over a pseudo-terminal.
- Networking against local servers: `wget` (plain, chunked, redirects, HTTPS with a test CA) and sockets from C.
- `pkg` against a local repository (dependencies, upgrades, unsafe file names, remove), `update` (checksums, sizes, notes, older and same versions), the clock against a fake NTP server, and every package in `pkg/` compiling.
- Pipes and scripts, settings (and the `settings` package), cron, the debugger, `fmt` and the `c` prompt as packages, `malloc` under random use, the Wi-Fi reserve, the code cache, `blit`/`keydown`, and the `game`, `wifitool`, `mqtt`, `notify`, `ha`, `rss`, `units`, `db`, `zip`, `basic`, `browse` and `mail` packages.
- 1.3: the editor's live error check (read back from the screen) and function list, `cc -n`, `remove:` hooks and `cron remove WORD`, the I2C and ADC built-ins against pretend parts, `ftp` against Python's FTP client (list, download, upload, folders, rename, active mode, a wrong password), and the new packages, including that the games and graphs draw.
- 1.2: the prompt codes, packages run at power-on, `pkg autoremove`/`publish`/`needs-fw`, `fill_tri8`, `hline8` and `show8` (depth, shading, clipping, only what changed), and smooth shading in `gfx3d`.
- 1.1: the clocks in `wifi status`, `pkg new`/`check`/`files`/`outdated` and the hints, `sysinfo()`, find and replace and split view in the editor, the settings app's arrows, help and resets, and the `gfx`, `gfx3d` and `calcfetch` packages (a 3D frame is checked for depth and lighting).

The error recovery was also fuzzed during development with 1,600 randomly broken programs, with no crashes or hangs. On 120 of them, the native and self-hosted compilers gave identical messages.

## Troubleshooting

- **Blank screen, but the keyboard lights up:** the two backlight registers are swapped on your keyboard firmware. Connect over USB serial and type `set bl_swap 1`.
- **Mirrored or rotated text:** `set lcd_madctl 0x08` (or `0x48`, `0xC8`), then `reset`.
- **Wrong colours:** `set lcd_invert 0`; if the colours are still wrong, `set lcd_bits 18`.
- **A bad clock setting:** hold Esc while switching on (safe mode), then `set cpu_mhz 150`.
- **"no SD card mounted":** check the card is FAT/exFAT formatted, then `mount`.
- **A program hangs:** Ctrl+C (or the Brk key) stops it.

## Project layout

```
cc/            the compiler (Tiny-C, self-hosting) and the shared opcode list
  cc.c         compiler, written in the dialect it compiles
  ops.h        bytecode opcodes (shared with the VM)
  prelude.h    the built-in library declarations and <picocalc.h>
  ccport.h     lets gcc build cc.c into the firmware
src/           portable core: shell, editor, console, VM, config, page file, VFS
platform/
  picocalc/    the board: LCD, keyboard, SD/FatFs, flash, sound, fonts
  posix/       a terminal build for development and tests
lib/fatfs/     FatFs R0.16
pkg/           the package repository for `pkg` (index.txt + one folder per package;
               the examples and songs are in pkg/examples and pkg/songs)
wireless/      the HTTPS root certificates (built into the firmware)
tests/         test programs, error cases, shell scripts, network and package tests
tools/         embed.py, make_fonts.py, cbcdis.py (disassembler), screenshot.py,
               make_pkg_index.py (pkg/index.txt), make_dist.sh (dist/ and latest.txt)
docs/          screenshots (SCREENSHOTS.md; tools/make_screenshots.py makes them)
```

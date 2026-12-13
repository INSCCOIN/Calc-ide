# CalcIDE packages

**Packages here:** 2048, asm, basic, benchpkg, bigclock, blocks, browse, c, calc, calcfetch, calendar, ccsrc, circuits, classic, db, delve, examples, fm, fmt, forth, ftp, game, gfx, gfx3d, ha, hexedit, json, life3d, mail, maze, mines, morse, mqtt, notes, notify, play, plot, rpn, rss, scope, sensors, serial, settings, snake, songs, sysmon, theme, theme-forest, theme-ocean, theme-sunset, timer, toolbox, top, ui, units, unzip, weather, wifitool, wiki, worldclock, xfer, zip. `classic` installs what CalcIDE 0.66 had built in. On the PicoCalc, `pkg list` shows them and `pkg install NAME` installs one.

This folder is the package repository that `pkg` on the PicoCalc reads
(`net set pkg_repo` can point it somewhere else). Every folder is one package.

```
pkg/
  index.txt          the list pkg downloads (made by tools/make_pkg_index.py)
  snake/
    pkg.txt          about the package
    snake.c          its files
```

## Making a package

1. Make a folder `pkg/NAME/`. NAME uses letters, digits, `-` and `_` (at most 31). It becomes the command that runs the package.
2. Put the program and any files it needs in it: at most 24 files, names without spaces, under 48 characters. Subfolders are fine.
3. Write `pkg/NAME/pkg.txt`:

   ```
   version: 1.0
   desc: One line about it (under 80 characters)
   run: main.c
   needs: other-package
   data: saves.txt
   needs-fw: 1.2
   remove: cron remove NAME
   ```

   - `run:` (optional): the program to compile when the package is installed. It becomes `/bin/pkg/NAME/NAME.cbc`, listed in `/bin/pkg/commands.txt`, so typing `NAME` runs it.
   - `needs:` (optional): packages to install first, separated by spaces.
   - `data:` (optional): files that belong to the user once installed (separated by spaces). An upgrade does not overwrite them and `pkg remove` leaves them. See [`calendar`](calendar/).
   - `needs-fw:` (optional): the oldest CalcIDE firmware it works with. Older firmware refuses to install it and says why.
   - `remove:` (optional): a command that `pkg remove` runs before it deletes the package, to clean up after it: its cron jobs (`cron remove NAME` removes every job starting with NAME), files it made elsewhere, and so on. It runs from the shell, so it can be a script: `remove: sh /bin/pkg/NAME/cleanup.sh`.
   - A setting called `boot` (in its `settings.txt`) set to 1 makes the package's program run at power-on, like `calcfetch`.

   On the PicoCalc, `pkg new NAME` makes this folder for you, `pkg check NAME` checks it and compiles it, `pkg install /path/NAME` installs it, and `pkg publish /path/NAME` writes its index entry.
4. Check that it compiles on the PC build:

   ```bash
   make
   CALCIDE_ROOT=$PWD ./build-host/cctool cc /pkg/NAME/main.c -o /tmp.cbc
   ```

5. Rebuild the index, and commit both:

   ```bash
   python3 tools/make_pkg_index.py
   ```

`make test` fails if `index.txt` is out of date, or if a package doesn't compile.

## Scripts, settings pages, themes and libraries

Besides a program, a package can bring:

- **A library.** Every `NAME.h` in the package is copied to `/include`, so any program can `#include <NAME.h>`. A package that uses it says `needs: NAME`. See [`ui`](ui/), [`notify`](notify/), [`db`](db/) and [`zip`](zip/).
- **Scripts.** Every `NAME.sh` in the package becomes a command, so typing `NAME` runs it. See [`toolbox`](toolbox/).
- **A settings page.** A `settings.txt` adds a page called *Package: NAME* to the `settings` app. One setting a line:

  ```
  # label | key | type | default | help
  Broker   | host | text          |      | the MQTT broker's name or address
  Port     | port | int 1..65535  | 1883 | 1883 is the usual port
  Password | pass | secret        |      | shown as ****
  Retain   | keep | bool          | 0    | keep the last message
  Units    | unit | choice c,f    | c    | Celsius or Fahrenheit
  ```

  Values are saved in `/bin/settings/NAME.cfg` as `key value` lines. A C program reads that file itself (see [`mqtt`](mqtt/mqtt.c)); a script uses `setting NAME KEY`, which gives the default from `settings.txt` until the value is changed.
- **Themes.** Every `NAME.theme` is copied to `/bin/themes`, and `theme NAME` (the `theme` package; say `needs: theme`) applies it. A theme is `key = colour` lines for the colour settings only: `fg`, `bg`, `editor_fg`, `editor_bg`, `status_fg`, `status_bg` and the `*_color` keys. See [`theme-ocean`](theme-ocean/).

`pkg remove` runs the package's `remove:` command, then deletes its commands and themes again (a package's settings file stays, in case it comes back).

## On the PicoCalc

The files are staged in `/home/downloads/pkg/NAME` and installed in `/bin/pkg/NAME/`. A program can open them there, for example `fopen("/bin/pkg/NAME/words.txt", "r")`. A folder on the SD card's `/packages` (or anywhere: `pkg install /path/folder`) installs without Wi-Fi. To publish a new version, change the files, raise `version:` and rebuild the index. `pkg update` then installs it.

## Your first package

This walks through making a small package, `dice`, from nothing to
`pkg install dice` on the PicoCalc. It takes about ten minutes.

### 1. Write the program

You can write it on the PicoCalc (`edit`), in the web IDE, or on a PC.
Make `pkg/dice/dice.c`:

```c
// dice.c - roll dice: dice [N] [SIDES]   (default 2 six-sided dice)
#include <stdio.h>
#include <stdlib.h>
#include <picocalc.h>

int main(int argc, char **argv)
{
    int n = argc > 1 ? atoi(argv[1]) : 2;
    int sides = argc > 2 ? atoi(argv[2]) : 6;
    int i, roll, total = 0;
    if (n < 1 || n > 20 || sides < 2) { printf("usage: dice [N] [SIDES]\n"); return 1; }
    srand(millis());
    for (i = 0; i < n; i++) {
        roll = rand() % sides + 1;
        total += roll;
        textcolor(BRIGHT_YELLOW);
        printf("[%d] ", roll);
    }
    textcolor(WHITE);
    printf(" total %d\n", total);
    return 0;
}
```

Things worth knowing:

- `main(int argc, char **argv)` gets the words typed after the command, so
  `dice 3 20` gives `argv[1] = "3"` and `argv[2] = "20"`.
- `#include <picocalc.h>` gives you the screen, keys, sound and clock
  (`gotoxy`, `textcolor`, `inkey`, `getkey`, `beep`, `millis`, `date_now`...).
  [compiler.md](../compiler.md) lists everything.
- A full-screen program should call `cursor(0)` at the start, and `cls()`
  and `cursor(1)` before it returns, so the shell looks normal afterwards.
- Leave the last screen column of the bottom row empty: writing there
  scrolls the screen.
- Keep data with the package in `/bin/pkg/dice/`, or small values (a best score)
  in the page file with `pf_write("dice/best", &best, 4)`.

### 2. Try it

On the PicoCalc: `run dice.c 3 20`. On a PC, from the repository:

```bash
make
```

```bash
CALCIDE_ROOT=$PWD ./build-host/cctool cc /pkg/dice/dice.c -o /dice.cbc
```

```bash
CALCIDE_ROOT=$PWD ./build-host/cctool run /dice.cbc 3 20
```

### 3. Describe it

Make `pkg/dice/pkg.txt`:

```
version: 1.0
desc: Roll dice: dice [N] [SIDES]
run: dice.c
```

`run:` names the program to compile when someone installs the package; the
package's name (the folder name) becomes the command. Add `needs: OTHER`
if it uses another package's files.

### 4. Add it to the index

```bash
python3 tools/make_pkg_index.py
```

This rewrites `pkg/index.txt`, the list the PicoCalc downloads. `make test`
fails if you forget, and it also compiles every package.

### 5. Publish it

Commit `pkg/dice/` and `pkg/index.txt` and push them to the branch the
PicoCalc reads (`main` by default; `net set github_branch NAME` changes it).
Then, on the PicoCalc:

```
pkg update
pkg install dice
dice 3 20
```

To test before pushing, serve the repository from a PC on the same Wi-Fi
(`python3 -m http.server 8000` in the repository folder) and point the
PicoCalc at it: `net set pkg_repo http://YOUR-PC:8000/pkg`.

### 6. Update it later

Change the files, raise `version:` (1.0 to 1.1), run
`tools/make_pkg_index.py` again and push. `pkg update` then shows
`dice 1.0 -> 1.1` and installs it.

### Your own repository

A package repository is just a folder of package folders plus `index.txt`,
on any web server or GitHub repository. Point the PicoCalc at yours with
`net set pkg_repo gh:USER/REPO/pkg` (or an `http://` / `https://` address).

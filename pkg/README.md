# CalcIDE packages

**Packages here:** basic, bigclock, blocks, browse, calendar, db, ha, hexedit, mail, maze, mines, mqtt, notes, notify, rpn, rss, snake, theme-forest, theme-ocean, theme-sunset, timer, toolbox, ui, units, unzip, vault, weather, worldclock, zip. On the PicoCalc, `pkg list` shows them and `pkg install NAME` installs one.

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
   ```

   - `run:` (optional): the program to compile when the package is installed. It becomes `/bin/NAME.cbc`, so typing `NAME` runs it.
   - `needs:` (optional): packages to install first, separated by spaces.
   - `chip:` (optional): `rp2350` or `rp2040` if the package only works on that chip. `pkg install` refuses it on the other one. See [`mcmd`](mcmd/).
   - `data:` (optional): files that belong to the user once installed (up to 4, separated by spaces). An upgrade does not overwrite them and `pkg remove` leaves them. See [`calendar`](calendar/).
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
- **Scripts.** Every `NAME.sh` in the package is copied to `/bin`, so typing `NAME` runs it. See [`toolbox`](toolbox/).
- **A settings page.** A `settings.txt` adds a page called *Package: NAME* to the `settings` app. One setting a line:

  ```
  # label | key | type | default | help
  Broker   | host | text          |      | the MQTT broker's name or address
  Port     | port | int 1..65535  | 1883 | 1883 is the usual port
  Password | pass | secret        |      | shown as ****
  Retain   | keep | bool          | 0    | keep the last message
  Units    | unit | choice c,f    | c    | Celsius or Fahrenheit
  ```

  More types: `step 128,256,384,512` picks from a list with Left/Right (like `choice`); `folder` opens a folder picker (Enter opens a folder, Left goes up, Space chooses it); `info` is a read-only row and `action` a button (Enter, after a yes/no). `info` and `action` rows are answered by the firmware, so they only work for packages built into it, like [`mcmd`](mcmd/settings.txt).

  Values are saved in `/bin/settings/NAME.cfg` as `key value` lines. A C program reads that file itself (see [`mqtt`](mqtt/mqtt.c)); a script uses `setting NAME KEY`, which gives the default from `settings.txt` until the value is changed.
- **Themes.** Every `NAME.theme` is copied to `/bin/themes`, and `theme NAME` (or the *Theme* line in `settings display`) uses it. A theme is `key = colour` lines for the colour settings only: `fg`, `bg`, `editor_fg`, `editor_bg`, `status_fg`, `status_bg` and the `*_color` keys. See [`theme-ocean`](theme-ocean/).

`pkg remove` deletes the scripts and themes again (a package's settings file stays, in case it comes back).

## On the PicoCalc

The files are installed in `/pkg/NAME/`. A program can open them there, for example `fopen("/pkg/NAME/words.txt", "r")`. To publish a new version, change the files, raise `version:` and rebuild the index. `pkg upgrade` then installs it.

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
- Keep data with the package in `/pkg/dice/`, or small values (a best score)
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
`dice 1.0 -> 1.1`, and `pkg upgrade` installs it.

### Your own repository

A package repository is just a folder of package folders plus `index.txt`,
on any web server or GitHub repository. Point the PicoCalc at yours with
`net set pkg_repo gh:USER/REPO/pkg` (or an `http://` / `https://` address).

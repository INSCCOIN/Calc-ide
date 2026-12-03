# CalcIDE packages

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
   ```

   - `run:` (optional): the program to compile when the package is installed. It becomes `/bin/NAME.cbc`, so typing `NAME` runs it.
   - `needs:` (optional): packages to install first, separated by spaces.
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

## On the PicoCalc

The files are installed in `/pkg/NAME/`. A program can open them there, for example `fopen("/pkg/NAME/words.txt", "r")`. To publish a new version, change the files, raise `version:` and rebuild the index. `pkg upgrade` then installs it.

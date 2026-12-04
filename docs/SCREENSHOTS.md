# CalcIDE screenshots

Every screenshot here is taken from the PC build by
`python3 tools/make_screenshots.py` (after `make`). It types each scene's keys
into CalcIDE and renders the screen with the firmware's own fonts and
palette, so it shows exactly what the PicoCalc's 320×320 screen shows. The web
IDE pictures are taken in a real browser with Playwright.

## Starting up

| | |
|:-:|:-:|
| ![Boot screen](splash.png)<br>The boot screen | ![calcfetch](calcfetch.png)<br>`calcfetch` |
| ![Shell](shell.png)<br>The shell: `version`, `ls`, `run`, `battery`, `mem` | ![help](help.png)<br>`help` |

## The editor

| | |
|:-:|:-:|
| ![Editor](editor.png)<br>The editor (40 columns) | ![Editor 64](editor64.png)<br>64 columns (`width 64`) |
| ![Editor keys](editor-help.png)<br>F1: the editor's keys | ![Compile error](editor-error.png)<br>F9 with a compile error |

## Programs

| | |
|:-:|:-:|
| ![Mandelbrot](mandel.png)<br>`run mandel.c` | ![Life](life.png)<br>`run life.c` |
| ![Guess](guess.png)<br>`run guess.c` (keyboard input) | ![sysinfo](sysinfo.png)<br>`run sysinfo.c` |
| ![Runtime error](errors.png)<br>A runtime error, with the line and function | ![Tracker](tracker.png)<br>`tracker` (song editor) |

## Files, memory and settings

| | |
|:-:|:-:|
| ![Files](files.png)<br>`tree`, `df`, `ls -l` | ![Page file](pf.png)<br>The flash page file (`pf`) |
| ![Themes](themes.png)<br>`theme turbo` and `color list` | ![Self test](selftest.png)<br>`selftest quick` |

## Wireless (Pico 2 W)

On the PC build the network is the PC's own, so these show `(PC network)`.

| | |
|:-:|:-:|
| ![wifi](wifi.png)<br>`wifi` | ![net](net.png)<br>`net`: settings in /bin/wireless/net.cfg |
| ![httpd](httpd.png)<br>`httpd`: the web file manager and IDE with its PIN | ![date](date.png)<br>`date`: the network clock (0.5) |
| ![pkg](pkg.png)<br>`pkg update`, `pkg list`, `pkg info` (0.5) | ![pkg install](pkg-install.png)<br>`pkg install bigclock` (0.5) |
| ![bigclock](bigclock.png)<br>The `bigclock` package | ![update](update.png)<br>`update check` (0.5) |

## New in 0.64

| | |
|:-:|:-:|
| ![debug](debug.png)<br>`debug fib.c`: step, finish, list | ![c](c-prompt.png)<br>`c`, the C prompt |
| ![learn](learn.png)<br>`learn 4` | ![fmt](fmt.png)<br>`fmt -c` |
| ![calendar](calendar.png)<br>`calendar` | ![vault](vault.png)<br>`vault` |
| ![basic](basic.png)<br>`basic` | ![db](db.png)<br>`db` |
| ![zip](zip.png)<br>`zip` and `zip -l` | ![units](units.png)<br>`units` |

## New in 0.63

| | |
|:-:|:-:|
| ![fm](fm.png)<br>`fm`: the two-pane file manager | ![cron edit](cron-edit.png)<br>`cron edit`: editing a job's schedule |
| ![encrypt](encrypt.png)<br>`encrypt -b 512` and `decrypt -c` | ![notify](notify.png)<br>The `notify` package |
| ![ha](ha.png)<br>`ha`: Home Assistant over MQTT | ![rss](rss.png)<br>`rss`: headlines from a feed |
| ![rss item](rss-item.png)<br>`rss`: a headline's summary | |

## New in 0.62

| | |
|:-:|:-:|
| ![top](top.png)<br>`top`: the task manager | ![cron](cron.png)<br>`cron`: scheduled commands |
| ![make](make.png)<br>`make new` and `make run` | ![package settings](settings-pkg.png)<br>A package's settings page (`mqtt`) |
| ![theme package](theme-pkg.png)<br>The `theme-ocean` package in the editor | |

## New in 0.61

| | |
|:-:|:-:|
| ![settings keys](settings-keys.png)<br>Key repeat and click settings | ![lock](lock.png)<br>`lock`: the lock PIN |

## New in 0.6

| | |
|:-:|:-:|
| ![settings](settings.png)<br>`settings`: the settings app | ![settings page](settings-page.png)<br>A settings page (editor colours) |
| ![scripts](scripts.png)<br>Pipes, `wc` and a shell script | ![maze](maze.png)<br>`maze` |
| ![worldclock](worldclock.png)<br>`worldclock` | ![mqtt](mqtt.png)<br>`mqtt pub` and `mqtt sub` |

## Packages (0.51)

Installed with `pkg install NAME`.

| | |
|:-:|:-:|
| ![pkg installed](pkg-installed.png)<br>`pkg installed` and `pkg remove` | ![blocks](blocks.png)<br>`blocks` |
| ![units](units.png)<br>`units` (calc and convert in one) | ![db](db.png)<br>`db query` |
| ![hexedit](hexedit.png)<br>`hexedit hello.c`, after `/printf` | ![mines](mines.png)<br>`mines` |
| ![notes](notes.png)<br>`notes` | ![timer](timer.png)<br>`timer 5m` |

## MCMD, the DOS environment (0.65)

FreeDOS in package `mcmd` (Pico 2 / Pico 2 W): `ver`, `MCMD` (the status
program) and `dir /w` on drive C:, the SD folder `/dos`.

![MCMD](mcmd.png)

## The web IDE (0.5)

The file manager in a browser, and a program edited in the browser and run on
the PicoCalc, with its input typed in the browser.

![Web file manager](web-files.png)

![Web IDE](web-ide.png)

In dark mode:

![Web file manager, dark](web-files-dark.png)

![Web IDE, dark](web-ide-dark.png)

MCMD - a DOS environment for the PicoCalc (RP2350 only)
=======================================================

MCMD runs period DOS programs (.COM and .EXE, 8086/80186) on an emulated
PC: FreeDOS's kernel and FreeCOM give a COMMAND.COM-compatible prompt,
the PicoCalc's PSRAM is the PC's memory (256 KB by default, 512 KB at
most) and an SD folder is drive C:.

  mcmd            start DOS (also: command)
  mcmd status     PSRAM, memory, drive C: and display
  mcmd setup      copy the FreeDOS system files to the C: folder again
  mcmd test       test the PSRAM
  settings mcmd   every setting, with live PSRAM / DOS memory readouts

In DOS: MCMD (status), MCMD EXIT, MCMD 40 / MCMD 80, MCMD NARROW / PAN.
Ctrl+Esc goes back to Calc-IDE from anywhere.

Drive C:
  The C: folder (default /dos) is shown to DOS as a FAT16 hard disk.
  Copy your programs into it with the file manager, xfer or the web IDE.
  Long names show as 8.3 aliases (MYLONG~1.TXT) and keep their long names.
  DOS's changes (new, changed, deleted and renamed files) are written to
  the folder when you leave MCMD with Ctrl+Esc or MCMD EXIT. Switching the
  PicoCalc off inside DOS loses changes to files that were made in DOS.

First start
  `mcmd` copies the FreeDOS files from /pkg/mcmd/dos into the C: folder:
  KERNEL.SYS, COMMAND.COM, FDCONFIG.SYS, AUTOEXEC.BAT and C:\MCMD\.
  FDCONFIG.SYS and AUTOEXEC.BAT are yours to change; they are never
  overwritten.

Your own DOS files
  MCMD boots the FreeDOS kernel. You can use another shell (for example a
  COMMAND.COM you own) by putting it in the C: folder and changing the
  SHELL= line in FDCONFIG.SYS. MS-DOS's own IO.SYS/MSDOS.SYS cannot be
  booted: MCMD boots KERNEL.SYS only. To start over, run `mcmd setup`.

Memory
  Guest RAM (128-512 KB) comes from the PSRAM, through an SRAM cache whose
  size is a setting (0 turns it off). The SD card and the flash page file
  are never used as memory. The disk's tables (FAT, root folder, names)
  take another 80-300 KB of PSRAM; `mcmd status` shows it.

What it emulates
  8086/80186 CPU (no 8087, no 286/386), CGA text 40x25 and 80x25 and
  graphics 320x200 (4 colours) and 640x200, the BIOS keyboard, timer
  (18.2 Hz) and clock (from Calc-IDE's date), one hard disk. No sound,
  serial or printer.

FreeDOS (kernel 2043, FreeCOM 0.86a) is free software under the GNU GPL
version 2: see dos/COPYING and dos/SOURCES.TXT for the source code.

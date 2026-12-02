# CalcIDE Image Editor (Windows)

`calcimg.exe` creates FAT disk images (`.img`, **32 MB to 2 GB**) and edits
what is inside them. It is a single file with no installer: download it and run it.

The images work with CalcIDE (`mount card.img D:` on the PicoCalc, or
`calcide --image card.img` on a PC), and in emulators. You can also write
one to a real SD card with any imaging tool.

## Using it

- **File > New Image**: choose a size from 32 to 2048 MB (or use one of the
  quick buttons), a volume label, and the file system (Automatic picks
  FAT16 or FAT32 based on the size). Leave "Partition table" ticked if you
  want the image to look like a real SD card.
- **File > Open Image** (or drop a `.img` onto the window or the .exe). It
  refuses images smaller than 32 MB or larger than 2 GB. **Open Read-only**
  lets you look at an image without changing it.
- **Browse**: double-click a folder to open it; `..` or Backspace goes up.
- **Add Files / Add Folder**: copy files from the PC into the folder you are
  looking at. Folders are copied with everything in them, and file dates
  are kept. You can also drag files and folders in from Explorer.
- **Extract** (Ctrl+E): copy the selected items (or the whole folder, if
  nothing is selected) to a folder on the PC.
- **New Folder** (Ctrl+Shift+N), **Rename** (F2), **Delete** (Del: folders
  are deleted with their contents), **Image > Set Label**, **Image > Properties**.

The status bar shows the file system, the label, and the total and free space.

## From the command line

```
calcimg --new card.img 256 MYLABEL
calcimg --add card.img hello.c songs --to /
calcimg --ls card.img /songs
calcimg --get card.img /songs C:\backup
```

The exit code is 0 on success.

## Building

From the repository root, with mingw-w64 installed:

```
make win        # -> build-win/calcimg.exe
```

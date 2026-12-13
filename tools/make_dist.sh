#!/bin/sh
# Build every firmware variant and the release zip into dist/.
#   PICO_SDK_PATH=/path/to/pico-sdk ./tools/make_dist.sh
set -e
cd "$(dirname "$0")/.."
: "${PICO_SDK_PATH:?set PICO_SDK_PATH to your pico-sdk}"
V=1.3
NOTES="The editor checks C as you type and underlines the error, F10 jumps to a function, packages can clean up when removed, I2C and analog input for programs, and 16 new packages. Updates 1.0-1.2 in place."
# longer notes, shown by update before it downloads ("note" lines)
MORE="- editor: about a second after you stop typing, the first error is underlined and shown (settings: Live error check)
- editor: F10 (Ctrl+U) lists the functions in the file; type to narrow, Enter goes there
- cc -n FILE.c only checks; pkg.txt remove: runs a command when a package is removed; cron remove WORD
- i2c scan / read / write, and i2c_open/write/read/close and adc_read(28) for programs (pins in settings)
- new packages: calc, plot, forth, ftp, asm, json, 2048, delve, scope, serial, sensors, morse, wiki, circuits, sysmon, life3d
- blocks 2.0 is drawn with game.h; then pkg update"
mkdir -p dist
build() {   # dir board
    cmake -S . -B "$1" -DPICO_BOARD="$2" -DCMAKE_BUILD_TYPE=Release >/dev/null
    cmake --build "$1" -j >/dev/null
}
build build-pico2        pico2
build build-pico2w       pico2_w
build build-pico         pico
build build-picow        pico_w
for v in "pico2 rp2350" "pico2w rp2350w" "pico rp2040" "picow rp2040w"; do
    set -- $v
    cp build-$1/calcide.uf2 dist/calcide-$V-$2.uf2
    cp build-$1/calcide.bin dist/calcide-$V-$2.bin     # plain images for `update`
done
# the list `update` reads: version, then variant file size sha256
{
    echo "# CalcIDE firmware for the update command (made by tools/make_dist.sh)"
    echo "version $V"
    echo "notes $NOTES"
    printf '%s\n' "$MORE" | sed 's/^/note /'
    for v in rp2350w rp2350 rp2040w rp2040; do
        f=calcide-$V-$v.bin
        echo "file $v $f $(wc -c < dist/$f | tr -d ' ') $(sha256sum dist/$f | cut -d' ' -f1)"
    done
} > dist/latest.txt
rm -f dist/calcide-$V.zip
tmp=$(mktemp -d)
git archive --format=tar --prefix=calcide-$V/ HEAD -- . ':!dist' | tar -x -C "$tmp"
mkdir -p "$tmp/calcide-$V/dist" "$tmp/calcide-$V/sdcard/packages"
cp dist/calcide-$V-*.uf2 dist/calcide-$V-*.bin "$tmp/calcide-$V/dist/"
# copy sdcard/ to a freshly formatted SD card: pkg install works without Wi-Fi
for d in pkg/*/; do [ -f "$d/pkg.txt" ] && cp -r "$d" "$tmp/calcide-$V/sdcard/packages/"; done
(cd "$tmp" && zip -qr calcide-$V.zip calcide-$V)
mv "$tmp/calcide-$V.zip" dist/
rm -rf "$tmp"
ls -l dist

#!/bin/sh
# Build every firmware variant and the release zip into dist/.
#   PICO_SDK_PATH=/path/to/pico-sdk ./tools/make_dist.sh
set -e
cd "$(dirname "$0")/.."
: "${PICO_SDK_PATH:?set PICO_SDK_PATH to your pico-sdk}"
V=1.0
NOTES="lean core, faster VM and compiler, everything else as packages (pkg install classic). Needs a fresh flash and a formatted SD card."
# longer notes, shown by update before it downloads ("note" lines)
MORE="- the VM runs from RAM; programs run 1.2x to 1.6x fewer VM instructions (1.6x when the compiler compiles itself)
- the firmware is about 300 KB smaller and leaves more RAM free
- settings, fm, top, fmt, c, xfer, play, themes and examples are packages: pkg install classic
- packages live in /bin/pkg/NAME; their commands work at once and go when removed
- new built-ins for packages: system, exec_after, conf_key, usb_read/write, listdir, stat_path
- Pico W (RP2040 + Wi-Fi) is supported
- encryption, learn, httpd, share, make and the SD boot builds are gone
- 1.0 wants a fresh flash and a freshly formatted SD card"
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

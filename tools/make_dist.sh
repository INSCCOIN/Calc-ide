#!/bin/sh
# Build every firmware variant and the release zip into dist/.
#   PICO_SDK_PATH=/path/to/pico-sdk ./tools/make_dist.sh
set -e
cd "$(dirname "$0")/.."
: "${PICO_SDK_PATH:?set PICO_SDK_PATH to your pico-sdk}"
V=1.1
NOTES="Wi-Fi fix, editor find and replace and split view, new settings app, pkg new/check/files/outdated, gfx, gfx3d and calcfetch packages. Updates 1.0 in place."
# longer notes, shown by update before it downloads ("note" lines)
MORE="- Wi-Fi works at every CPU speed (the radio's clock now follows the CPU's); wifi status shows both clocks
- editor: F4 / Ctrl+Y find and replace (one at a time or all), F2 / Ctrl+P split view with two files, Ctrl+E switches
- settings (pkg update settings): sections, arrows change any value, H explains a setting, R and D reset to defaults, colours preview live
- pkg: new, check, files, outdated, reinstall; 'did you mean'; an unknown command names the package that brings it
- new packages: gfx (2D shapes, fills, clipping, gradients, BMPs), gfx3d (filled, lit 3D with a depth buffer), calcfetch
- new built-in: sysinfo(key, buf, max)
- no reflash or format needed: update from 1.0, then pkg update"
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

#!/bin/sh
# Build every firmware variant and the release zip into dist/.
#   PICO_SDK_PATH=/path/to/pico-sdk ./tools/make_dist.sh
set -e
cd "$(dirname "$0")/.."
: "${PICO_SDK_PATH:?set PICO_SDK_PATH to your pico-sdk}"
V=1.2
NOTES="Faster drawing in the firmware (triangles, lines, only what changed), smooth 3D shading, calcfetch at power-on, time and battery in the prompt, pkg autoremove/publish, needs-fw. Updates 1.0 and 1.1 in place."
# longer notes, shown by update before it downloads ("note" lines)
MORE="- new built-ins fill_tri8 (depth, smooth shades), hline8 and show8 (sends only what changed): gfx, gfx3d and game.h use them
- gfx3d: d3_smooth(1) for smooth (Gouraud) shading; S in the demo
- calcfetch can run at power-on (settings, Package: calcfetch)
- prompt: \$t time, \$d date, \$b battery, e.g. set prompt \"[\$t \$b] \$p\$g\"
- pkg autoremove, pkg publish FOLDER, needs-fw: in pkg.txt
- then pkg update: game, gfx and gfx3d 1.1 need this firmware"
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

#!/bin/sh
# Build every firmware variant and the release zip into dist/.
#   PICO_SDK_PATH=/path/to/pico-sdk ./tools/make_dist.sh
set -e
cd "$(dirname "$0")/.."
: "${PICO_SDK_PATH:?set PICO_SDK_PATH to your pico-sdk}"
V=0.66
NOTES="update shows notes and guards older firmware, 80 KB more memory with Wi-Fi off, programs run from flash, faster malloc; packages: game, wifitool"
# longer notes, shown by update before it downloads ("note" lines)
MORE="- update shows what's new first; update file asks before going back to an older version (--older)
- Wi-Fi off: programs get about 80 KB more (Settings > System > Wi-Fi reserve)
- programs run from a code cache in flash, so their code takes no RAM (mem; code_cache_kb)
- malloc/free are much faster and fragment less
- pkg install game: sprites, tile maps, double buffering, held keys, sound; plays Starfall
- pkg install wifitool: Wi-Fi doctor, scan, signal meter and log, ping, dns, port, speed"
mkdir -p dist
build() {   # dir board sdboot
    cmake -S . -B "$1" -DPICO_BOARD="$2" -DCALCIDE_SDBOOT="$3" -DCMAKE_BUILD_TYPE=Release >/dev/null
    cmake --build "$1" -j >/dev/null
}
build build-pico2        pico2 OFF
build build-pico2w       pico2_w OFF
build build-pico         pico  OFF
build build-pico2-sdboot pico2 ON
build build-pico-sdboot  pico  ON
build build-pico2w-sdboot pico2_w ON
cp build-pico2/calcide.uf2        dist/calcide-$V-rp2350.uf2
cp build-pico2w/calcide.uf2       dist/calcide-$V-rp2350w.uf2
cp build-pico2w-sdboot/calcide.bin dist/calcide-$V-rp2350w-sdboot.bin
cp build-pico/calcide.uf2         dist/calcide-$V-rp2040.uf2
cp build-pico2-sdboot/calcide.bin dist/calcide-$V-rp2350-sdboot.bin
cp build-pico-sdboot/calcide.bin  dist/calcide-$V-rp2040-sdboot.bin
# plain images for `update` (it flashes them itself)
cp build-pico2/calcide.bin        dist/calcide-$V-rp2350.bin
cp build-pico2w/calcide.bin       dist/calcide-$V-rp2350w.bin
cp build-pico/calcide.bin         dist/calcide-$V-rp2040.bin
# the list `update` reads: version, then variant file size sha256
{
    echo "# CalcIDE firmware for the update command (made by tools/make_dist.sh)"
    echo "version $V"
    echo "notes $NOTES"
    printf '%s\n' "$MORE" | sed 's/^/note /'
    for v in rp2350w rp2350 rp2040 rp2350w-sdboot rp2350-sdboot rp2040-sdboot; do
        f=calcide-$V-$v.bin
        echo "file $v $f $(wc -c < dist/$f | tr -d ' ') $(sha256sum dist/$f | cut -d' ' -f1)"
    done
} > dist/latest.txt
rm -f dist/calcide-$V.zip
tmp=$(mktemp -d)
git archive --format=tar --prefix=calcide-$V/ HEAD -- . ':!dist' | tar -x -C "$tmp"
mkdir -p "$tmp/calcide-$V/dist"
cp dist/*.uf2 dist/*.bin "$tmp/calcide-$V/dist/"
(cd "$tmp" && zip -qr calcide-$V.zip calcide-$V)
mv "$tmp/calcide-$V.zip" dist/
rm -rf "$tmp"
ls -l dist

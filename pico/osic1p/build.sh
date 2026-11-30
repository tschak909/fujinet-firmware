#!/usr/bin/env bash
# build.sh -- the C1P card's 6502 clients and their boot disks -> build/client:
# boot.bin (track 0's loader), fnhello/fntest/fdctest at $2000 and ramtest at $0300,
# each as NAME.65d, and pattern.65d for the floppy test. With FUJI_CONFIG=config.bin,
# also autorun.65d, CONFIG's disk. Needs cc65's ca65 and ld65.
set -euo pipefail
cd "$(dirname "$0")"
OUT=build/client
mkdir -p "$OUT"

asm() { # asm NAME START
    ca65 -I client -o "$OUT/$1.o" "client/$1.s"
    ld65 -C client/c1p.cfg -S "$2" -o "$OUT/$1.bin" "$OUT/$1.o"
}

asm boot 0x0E00
for prog in fnhello fntest fdctest; do
    asm "$prog" 0x2000
    python3 -I tools/mk65d.py boot "$OUT/boot.bin" "$OUT/$prog.bin" "$OUT/$prog.65d" \
        --load 0x2000 --needs-ram > /dev/null
done
asm ramtest 0x0300
python3 -I tools/mk65d.py boot "$OUT/boot.bin" "$OUT/ramtest.bin" "$OUT/ramtest.65d" \
    --load 0x0300 > /dev/null
python3 -I tools/mk65d.py pattern "$OUT/pattern.65d" > /dev/null
if [ -n "${FUJI_CONFIG:-}" ]; then
    python3 -I tools/mk65d.py boot "$OUT/boot.bin" "$FUJI_CONFIG" "$OUT/autorun.65d" \
        --load 0x1000 --needs-ram
fi
rm -f "$OUT"/*.o
ls "$OUT"

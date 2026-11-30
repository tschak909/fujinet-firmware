#!/usr/bin/env bash
# fetch-disks.sh -- the disks the rig boots, into build/disks (git-ignored): OS-65D V3.1,
# V3.2 and V3.3 and PICO-DOS for the C1P as .65d, from a mirror of the osiweb and Mark's
# Lab archives; CP/M-65 (BSD-2) from osiemu's images; David Gesswein's public-domain
# floppy test. Nothing here is committed; the OSI images keep their owners' copyrights.
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=build/disks
mkdir -p "$OUT"
MIRROR=https://raw.githubusercontent.com/douggilliland/Retro-Computers/master/6502/OSI/OS65D
OSIEMU=https://raw.githubusercontent.com/ivop/osiemu/main

fetch() {
    [ -s "$OUT/$2" ] || curl -sfL -o "$OUT/$2" "$1" || { echo "fetch-disks: $1 failed" >&2; exit 1; }
}

fetch "$MIRROR/C1P-OS65D_3.1.65D" os65d31.65d
fetch "$MIRROR/OS65Dv32-C1%26C4.65d" os65d32.65d
fetch "$MIRROR/C1P-OS65D3.3%2BOverlay.65D" os65d33.65d
fetch "$MIRROR/C1-OS65D.65d" tutor5.65d
fetch "$MIRROR/C1P-PICO_DOS.65D" picodos.65d
fetch https://raw.githubusercontent.com/dgesswein/OSI/master/floppytest/DiskTest5.65D disktest5.65d
for pair in osi600mf:cpm65a osimf-b:cpm65b; do
    name=${pair%:*}
    if [ ! -s "$OUT/${pair#*:}.65d" ]; then
        fetch "$OSIEMU/cpm65/$name.os5" "$name.os5"
        python3 -I tools/mk65d.py from-os5 "$OUT/$name.os5" "$OUT/${pair#*:}.65d" > /dev/null
        rm -f "$OUT/$name.os5"
    fi
done
ls "$OUT"

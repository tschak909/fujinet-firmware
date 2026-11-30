#!/usr/bin/env bash
# apply.sh /path/to/mame -- graft the FujiNet Challenger 1P card into a MAME tree as the
# c1pfn machine: the card's own sources and pico/common's go into src/mame/osi/, and
# osi.cpp gains one include at its end. Idempotent.
# Then: make -C /path/to/mame SUBTARGET=osi SOURCES=src/mame/osi/osi.cpp REGENIE=1
# (only ever in a tree of its own: SOURCES= rebuilds the whole tree's project files).

set -euo pipefail
cd "$(dirname "$0")"

MAME=${1:?usage: apply.sh /path/to/mame}
OSIDIR="$MAME/src/mame/osi"
DRIVER="$OSIDIR/osi.cpp"
FW=../firmware

[ -f "$DRIVER" ] || { echo "apply.sh: $DRIVER missing" >&2; exit 1; }

. ../../common/emu/graft.lib.sh

graft "$OSIDIR" osic1p_fujinet.cpp osic1p_fujinet.h c1pfn.ipp
graft_common "$OSIDIR" fujibus fuji_ring fuji_pipe fuji_iolink fuji_tcache
graft "$OSIDIR" "$FW"/src/c1p_{card,disk}.c \
    "$FW"/include/{c1p_card,c1p_disk,c1p_inline,fuji_tcache_cfg}.h
graft_fujins "$OSIDIR" c1p c1p_card.cpp c1p_disk.cpp c1p_card.h c1p_disk.h \
    osic1p_fujinet.cpp -- fuji_tcache_accept

if ! grep -q 'c1pfn.ipp' "$DRIVER"; then
    printf '\n#include "c1pfn.ipp"\n' >> "$DRIVER"
    echo "apply.sh: osi.cpp updated"
fi
grep -q '^c1pfn$' "$MAME/src/mame/mame.lst" || sed -i '/^c1p$/a c1pfn' "$MAME/src/mame/mame.lst"

echo "apply.sh: done"

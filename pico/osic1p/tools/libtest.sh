#!/usr/bin/env bash
# libtest.sh -- fujinet-lib's test programs for the osic1p platform, each made a boot disk
# in build/libtest for `run.sh libtest --set PROG=NAME`. Builds them first in $FNLIB (a
# fujinet-lib checkout) with defoogi; they load at $1000, so they want an 8K C1P.
set -euo pipefail
HERE=$(cd "$(dirname "$0")/.." && pwd)
FNLIB=${FNLIB:-$HOME/Workspace/fujinet-lib}
(cd "$FNLIB" && defoogi make testing/osic1p GIT_VERSION="$(git rev-parse --short HEAD)")
OUT=$HERE/build/libtest
mkdir -p "$OUT"
for bin in "$FNLIB"/testing/r2r/osic1p/*.bin; do
    name=$(basename "$bin" .bin)
    cp "$bin" "$OUT/$name.bin"
    python3 -I "$HERE/tools/mk65d.py" boot "$HERE/build/client/boot.bin" "$bin" \
        "$OUT/$name.65d" --load 0x1000 --needs-ram > /dev/null
done
ls "$OUT"

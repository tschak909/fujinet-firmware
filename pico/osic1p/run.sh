#!/usr/bin/env bash
# run.sh <scenario> [--show] [--native] [--async] [--keep] [--trace] [--set KEY=VALUE]...
# run.sh boot <image>... [--native] [--async]
#
# Boots MAME's c1pfn (a Challenger 1P with the card, pico/osic1p/emu) against fujinet-pc's
# BoIP port and drives emu/scenarios/<scenario>.steps with emu/c1ptext.lua. Header lines:
#   ; mount <slot> <image> [rw]    slot 0 is drive A; client:NAME is build/client/NAME,
#                                  disk:NAME build/disks/NAME, libtest:NAME build/libtest/NAME
#   ; timeout <seconds>            wall clock for the whole run
#   ; switches <n>                 the card's RAM 1, floppy 2 (default 3)
#   ; ram <4K|8K>                  the 600 board's own RAM (default 8K)
#   ; clock 2                      the 1.97 MHz speed-up
#   ; realtime                     run at the machine's real speed, for clocks
#   ; http                         serve FNTEST.TXT at 127.0.0.1:8061, as FNTEST expects
# Each run mounts fresh copies, so images stay as they were. --native boots osiemu (an
# 610 of its own, from mk65d.py os5 copies) instead, as an oracle; --async lets emulated
# time run while the link waits; --trace writes every $C000-$C011 access to the run
# directory. --set KEY=VALUE puts VALUE for each %KEY% in the scenario. --show plays the
# scenario in a MAME window at real speed and leaves it open. `boot` opens a window with
# the images in slots 1, 2... (client:fnhello.65d, client:autorun.65d) to use by hand.
#
#   FNPC=~/Workspace/fnpc-osic1p  FUJINET_TCP=127.0.0.1:1960  FNPC_WEB=127.0.0.1:8060
#   MAME=~/Workspace/mame-osi  OSIEMU=~/Workspace/osiemu  MAME_ARGS="-video soft"
set -euo pipefail
{ # parsed whole before it runs, so editing this file can't upset a run in progress
HERE=$(cd "$(dirname "$0")" && pwd)
cd "$HERE" # scenarios name files from here
FNPC=${FNPC:-$HOME/Workspace/fnpc-osic1p}
FUJINET_TCP=${FUJINET_TCP:-127.0.0.1:1960}
FNPC_WEB=${FNPC_WEB:-127.0.0.1:8060}
MAME=${MAME:-$HOME/Workspace/mame-osi}
OSIEMU=${OSIEMU:-$HOME/Workspace/osiemu}
ROMS=${ROMS:-$HOME/Workspace/mame/roms}
export FUJINET_TCP

NAME=${1:?usage: run.sh <scenario> [--show] [--native] [--async] [--keep] [--trace]}
shift
NATIVE=; KEEP=; TRACE=; SHOW=
SETS=()
BOOTS=()
if [ "$NAME" = boot ]; then
    SHOW=1
    while [ $# -gt 0 ] && [ "${1#--}" = "$1" ]; do
        BOOTS+=("$1")
        shift
    done
fi
unset FUJINET_ASYNC
while [ $# -gt 0 ]; do
    case $1 in
    --native) NATIVE=1 ;;
    --async) export FUJINET_ASYNC=1 ;;
    --keep) KEEP=1 ;;
    --trace) TRACE=1 ;;
    --set) SETS+=("$2"); shift ;;
    --show) SHOW=1 ;;
    *) echo "run.sh: unknown option $1" >&2; exit 2 ;;
    esac
    shift
done
TAG=$NAME$(for pair in "${SETS[@]}"; do printf -- '-%s' "${pair#*=}"; done)
TAG=$TAG${NATIVE:+-native}${FUJINET_ASYNC:+-async}
OUT=$HERE/build/run/$TAG
rm -rf "$OUT"
mkdir -p "$OUT"
SCEN=$OUT/scenario
if [ "$NAME" = boot ]; then
    {
        echo "; ${BOOTS[*]}, by hand"
        echo "; timeout 0"
        for idx in "${!BOOTS[@]}"; do echo "; mount $idx ${BOOTS[$idx]} rw"; done
    } > "$SCEN"
else
    SRC_SCEN=$HERE/emu/scenarios/$NAME.steps
    [ -f "$SRC_SCEN" ] || { echo "run.sh: no $SRC_SCEN" >&2; exit 2; }
    cp "$SRC_SCEN" "$SCEN"
fi
for pair in "${SETS[@]}"; do
    sed -i "s|%${pair%%=*}%|${pair#*=}|g" "$SCEN"
done

resolve() {
    case $1 in
    client:*) echo "$HERE/build/client/${1#client:}" ;;
    disk:*) echo "$HERE/build/disks/${1#disk:}" ;;
    libtest:*) echo "$HERE/build/libtest/${1#libtest:}" ;;
    *) echo "$1" ;;
    esac
}

TIMEOUT=120
SWITCHES=3
RAM=8K
CLOCK=0
THROTTLE=-nothrottle
HTTP=
MOUNTS=()
while read -r semi key rest; do
    [ "$semi" = ";" ] || continue
    case $key in
    mount) MOUNTS+=("$rest") ;;
    timeout) TIMEOUT=$rest ;;
    switches) SWITCHES=$rest ;;
    ram) RAM=$rest ;;
    clock) [ "$rest" = 2 ] && CLOCK=1 ;;
    realtime) THROTTLE=-throttle ;;
    http) HTTP=1 ;;
    esac
done < "$SCEN"

STARTED=
HOST=${FUJINET_TCP%:*}
PORT=${FUJINET_TCP##*:}
if [ -z "$NATIVE" ] && ! ss -ltn | grep -q "$HOST:$PORT "; then
    (cd "$FNPC" && exec ./fujinet -u "http://$FNPC_WEB" -c fnconfig.ini -s SD) \
        > "$OUT/fujinet.log" 2>&1 &
    STARTED=$!
    for _ in $(seq 50); do ss -ltn | grep -q "$HOST:$PORT " && break; sleep 0.2; done
fi
HTTPPID=
if [ -n "$HTTP" ]; then
    mkdir -p "$OUT/http"
    printf 'FUJINET C1P FNTEST OK\r\n' > "$OUT/http/FNTEST.TXT"
    (cd "$OUT/http" && exec python3 -I -m http.server 8061 --bind 127.0.0.1) \
        > "$OUT/http.log" 2>&1 &
    HTTPPID=$!
fi
# Waits for each to go, so the next run finds its ports free.
cleanup() {
    [ -n "$STARTED" ] && [ -n "$KEEP" ] && STARTED=
    for pid in $HTTPPID $STARTED; do
        kill "$pid" 2>/dev/null && wait "$pid" 2>/dev/null
    done
    true
}
trap cleanup EXIT

MARGS=(); FLOPS=()
mkdir -p "$FNPC/SD/run"
for spec in "${MOUNTS[@]}"; do
    read -r slot image mode <<< "$spec"
    src=$(resolve "$image")
    [ -f "$src" ] || { echo "run.sh: no image $src" >&2; exit 2; }
    copy=$TAG-$slot.65d
    if [ -n "$NATIVE" ]; then
        python3 -I "$HERE/tools/mk65d.py" os5 "$src" "$OUT/$TAG-$slot.os5" > /dev/null
        FLOPS+=("--floppy$slot" "$OUT/$TAG-$slot.os5")
    else
        cp "$src" "$FNPC/SD/run/$copy"
        MARGS+=("$slot=/run/$copy${mode:+:$mode}")
    fi
done
if [ -z "$NATIVE" ]; then
    python3 -I "$HERE/../common/tools/fnmount.py" --clear "${MARGS[@]}" > "$OUT/mount.log"
fi

STEPS=$OUT/steps
{
    echo "config :fujinet:SWITCHES \"FujiNet 24K RAM\" $((SWITCHES & 1))"
    echo "config :fujinet:SWITCHES \"FujiNet floppy\" $((SWITCHES & 2))"
    echo "config :CLOCK \"CPU clock\" $CLOCK"
    cat "$SCEN"
} > "$STEPS"

if [ -n "$NATIVE" ]; then
    # osiemu reads a script of its own (a local patch): the steps, turned into it.
    python3 -I - "$STEPS" > "$OUT/osiemu.scr" <<'EOF'
import re, sys
for line in open(sys.argv[1]):
    line = line.strip()
    if not line or line.startswith(";") or line.startswith("config"):
        continue
    verb, _, rest = line.partition(" ")
    secs = None
    match = re.match(r'^(.*?)\s+([\d.]+)$', rest)
    if verb in ("wait",) and match:
        rest, secs = match.group(1), float(match.group(2))
    rest = rest.strip().strip('"')
    if verb == "wait":
        print("expect %s %d" % (rest, int((secs or 30) * 60)))
    elif verb == "must":
        print("expect %s 1" % rest)
    elif verb == "type":
        print("type " + rest)
    elif verb == "sleep":
        print("wait %d" % int(float(rest) * 60))
    elif verb == "key" and rest == "SHIFT LOCK":
        pass  # osiemu's keyboard types capitals as they are
    elif verb == "dump":
        print("dump")
    elif verb == "pass":
        print("quit")
    else:
        sys.exit("run.sh: --native can't do: " + line)
EOF
    SPEED=quarter
    [ "$CLOCK" = 1 ] && SPEED=half
    RAMTOP=$( [ "$RAM" = 4K ] && echo 0x0fff || echo 0x7fff )
    (cd "$OSIEMU" && SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy \
        OSIEMU_SCRIPT="$OUT/osiemu.scr" timeout -s KILL "$TIMEOUT" ./osiemu --video-mode 600 \
        --kernel kernel/syn-600-c1-dcwm.rom --cpu-speed "$SPEED" --force-ramtop "$RAMTOP" \
        -w "${FLOPS[@]}") > "$OUT/osiemu.log" 2>&1 && STATUS=0 || STATUS=$?
    if [ "$STATUS" = 0 ] && ! grep -q "script: FAIL" "$OUT/osiemu.log"; then
        echo "$TAG: PASS"
        exit 0
    fi
    echo "$TAG: FAIL ($(grep 'script: FAIL' "$OUT/osiemu.log" || echo "exit $STATUS"); see $OUT/osiemu.log)"
    exit 1
fi

if [ -n "$SHOW" ]; then
    # A window at real speed, left open: the steps play, then it's yours.
    C1P_KEEP=${C1P_KEEP:-1} C1P_STEPS=$STEPS C1P_TRACE=${TRACE:+$OUT/fdc.trace} \
        "$MAME/osi" c1pfn -rompath "$ROMS" -skip_gameinfo -window -ram "${RAM,,}" ${MAME_ARGS:-} \
        -autoboot_script "$HERE/emu/c1ptext.lua" -cfg_directory "$OUT/cfg" \
        -nvram_directory "$OUT/nvram" 2>&1 | tee "$OUT/mame.log" || true
    exit 0
fi
C1P_STEPS=$STEPS C1P_TRACE=${TRACE:+$OUT/fdc.trace} timeout -s KILL "$TIMEOUT" \
    "$MAME/osi" c1pfn -rompath "$ROMS" -skip_gameinfo -video none -sound none -ram "${RAM,,}" \
    "$THROTTLE" -autoboot_script "$HERE/emu/c1ptext.lua" -cfg_directory "$OUT/cfg" \
    -nvram_directory "$OUT/nvram" > "$OUT/mame.log" 2>&1 || true

if grep -q "^VERDICT PASS" "$OUT/mame.log"; then
    echo "$TAG: PASS"
    exit 0
fi
echo "$TAG: FAIL ($(grep '^VERDICT' "$OUT/mame.log" || echo 'no verdict'); see $OUT/mame.log)"
exit 1
}

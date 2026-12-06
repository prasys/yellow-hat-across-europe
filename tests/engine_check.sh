#!/bin/sh
# The engine and the kit agree on which EXE an engine belongs to. An engine
# linked with the lift_id.c the kit writes for a file accepts that file
# (exit 0), refuses one of the same size with other bytes (3) and one of
# another size (3), and a folder without one (66). The files are random bytes;
# the lift is the empty one of `make STUB=1`, rebuilt here with that lift_id.c.
#   tests/engine_check.sh [python] [euro|mate]
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
PY=${1:-python3}
GAME=${2:-euro}
case $GAME in
  mate) B=$ROOT/build/stub-mate; EXE=$B/madeline-mate; FILE=MATE/MATE.EXE; SIZE=185360 ;;
  *)    B=$ROOT/build/stub; EXE=$B/madeline; FILE=MADEURO.EXE; SIZE=151552 ;;
esac
[ -f "$EXE.exe" ] && EXE=$EXE.exe
T=$B/test-check
rm -rf "$T" && mkdir -p "$T/disc" "$T/same-size" "$T/other-size" "$T/empty"
mkdir -p "$(dirname "$T/disc/$FILE")" "$(dirname "$T/same-size/$FILE")" "$(dirname "$T/other-size/$FILE")"
head -c "$SIZE" /dev/urandom > "$T/disc/$FILE"                 # as big as the real one
cp "$T/disc/$FILE" "$T/same-size/$FILE"
printf 'x' | dd of="$T/same-size/$FILE" bs=1 seek=4096 conv=notrunc 2>/dev/null
cmp -s "$T/disc/$FILE" "$T/same-size/$FILE" && printf 'y' | dd of="$T/same-size/$FILE" bs=1 seek=4096 conv=notrunc 2>/dev/null
head -c $((SIZE + 1)) /dev/urandom > "$T/other-size/$FILE"
"$PY" -c 'import sys; sys.path.insert(0, sys.argv[1]); import madeline_kit as k; k.write_lift_id(sys.argv[2], sys.argv[3])' \
    "$ROOT/kit" "$B/gen" "$T/disc/$FILE"
make -C "$ROOT" -s GAME="$GAME" STUB=1 >/dev/null
fail=0
for d in disc:0 same-size:3 other-size:3 empty:66; do
    MADELINE_SAVE_DIR="$T/save" "$EXE" --check "$T/${d%:*}" >/dev/null 2>&1 && rc=0 || rc=$?
    [ "$rc" = "${d#*:}" ] || { echo "engine_check ($GAME): --check on ${d%:*} gave $rc, expected ${d#*:}" >&2; fail=1; }
done
rm -f "$B/gen/lift_id.c"     # the next `make STUB=1` writes the empty lift's again
make -C "$ROOT" -s GAME="$GAME" STUB=1 >/dev/null
[ "$fail" = 0 ] && echo "engine_check ($GAME): ok"
exit "$fail"

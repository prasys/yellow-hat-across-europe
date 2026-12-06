#!/bin/sh
# Lift MATE.EXE (Madeline and the Magnificent Puppet Show, a Win16 NE) from
# your extracted CD to C with pcrecomp's tools/ne, into build/mate/gen:
#   gen/src/seg*.c         the lifted code, and its glue (_dispatch.c,
#                          _unresolved_stubs.c, _win16_stubs.c)
#   gen/runtime/*.h        mem_layout.h, segments.h, runtime_api.h
#   gen/win16_entry.c      what the host needs of the EXE (scripts/ne_entry.py)
# Offline: the Win16 ordinal names come from src/runtime/win16/win16_imports.json,
# and the imports this project answers itself (src/runtime/win16) get no stub.
# Huge blocks' selectors are 8 apart, as on Windows (--selector-step 8): the
# game's own code assumes it (src/runtime/win16/kernel16.c, "selectors").
#   scripts/lift_mate.sh [game/mate-cd] [build/mate/gen]
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
CD=${1:-"$ROOT/game/mate-cd"}
OUT=${2:-"$ROOT/build/mate/gen"}
EXE=$(cd "$CD" && pwd)/MATE/MATE.EXE
[ -f "$EXE" ] || { echo "no $EXE - extract your Puppet Show disc into $CD first" >&2; exit 66; }
[ -f "$ROOT/third_party/pcrecomp/tools/ne/ne_link.py" ] || git -C "$ROOT" submodule update --init
PY="$ROOT/.venv/bin/python"
if [ ! -x "$PY" ]; then
  if python3 -c 'import capstone' >/dev/null 2>&1; then PY=python3
  elif command -v uv >/dev/null 2>&1; then uv venv -q "$ROOT/.venv" && uv pip install -q --python "$PY" capstone
  else python3 -m venv "$ROOT/.venv" && "$PY" -m pip install -q capstone; fi
fi
NE="$ROOT/third_party/pcrecomp/tools/ne"
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
rm -rf "$OUT/src" "$OUT/runtime"
LOG="$OUT/lift.log"
if ! PCRECOMP_WIN16_IMPORTS="$ROOT/src/runtime/win16/win16_imports.json" \
  "$PY" "$NE/ne_link.py" --work "$OUT" --selector-step 8 --shims "$ROOT/src/runtime/win16" "$EXE" > "$LOG" 2>&1; then
  cat "$LOG" >&2; echo "lift_mate: ne_link.py failed" >&2; exit 1
fi
tail -12 "$LOG"
"$PY" "$NE/patch_borland_eh.py" --work "$OUT" "$EXE"
# Segment 11 is 386 code: it makes its own selector 32-bit (DPMI 0Bh/0Ch) and
# runs as such, and pcrecomp lifts NE code as 16-bit only. Its three routines
# are written in src/games/mate/use32.c; the lift's 16-bit reading of it is
# dropped, and the table of indirect calls made again without it.
for f in seg011_0024 seg011_0114 seg011_020C; do
  grep -q "^void $f(CPU \*cpu)" "$OUT/src/seg011.c" || { echo "lift_mate: $f is not where this EXE should have it" >&2; exit 1; }
done
rm -f "$OUT/src/seg011.c"
"$PY" "$NE/gen_dispatch.py" --src "$OUT/src" --out "$OUT/src/_dispatch.c"
# The flat image: the host loads the segments from the EXE itself (ne_loader.c).
rm -f "$OUT/mem_image.bin"
"$PY" "$ROOT/scripts/ne_entry.py" "$EXE" > "$OUT/win16_entry.c"
echo "lifted $EXE into $OUT"

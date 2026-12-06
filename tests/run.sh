#!/bin/sh
# make test: everything that can be checked without a person watching.
#   - the kit's own tests (tests/test_kit.py): checksum, unpacking, the stamp
#   - both stub engines (make STUB=1: European Adventures on the Win32
#     runtime; make GAME=mate STUB=1: The Magnificent Puppet Show on the Win16
#     one) start (scripts/smoke.sh) and agree with the kit on which EXE they
#     belong to (tests/engine_check.sh)
#   - with a game here: European Adventures boots to its main menu
#     (tests/game.sh), the Puppet Show to its name screen (tests/game_mate.sh)
#   - with KIT=<a release's kit folder>: that kit builds and starts an engine
#     (madeline_kit.py selftest)
# The Python used needs pycdlib (PYTHON, else the checkout's .venv, which this
# makes as scripts/lift.sh does).
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
PY=${PYTHON:-}
if [ -z "$PY" ]; then
    if python3 -c 'import pycdlib' >/dev/null 2>&1; then PY=python3
    else
        [ -x .venv/bin/python ] || python3 -m venv .venv
        PY=.venv/bin/python
        if ! "$PY" -c 'import pycdlib' >/dev/null 2>&1; then
            # a .venv made by uv has no pip of its own
            if "$PY" -m pip --version >/dev/null 2>&1; then "$PY" -m pip install -q pycdlib
            else uv pip install -q --python "$PY" pycdlib; fi
        fi
    fi
fi
make -s -j4 STUB=1 >/dev/null
make -s -j4 GAME=mate STUB=1 >/dev/null
EXE=build/stub/madeline; [ -f "$EXE.exe" ] && EXE=$EXE.exe
MATE=build/stub-mate/madeline-mate; [ -f "$MATE.exe" ] && MATE=$MATE.exe
"$PY" -m unittest discover -s tests -p 'test_*.py'
scripts/smoke.sh "$EXE"
scripts/smoke.sh "$MATE"
tests/engine_check.sh "$PY" euro
tests/engine_check.sh "$PY" mate
tests/game.sh
tests/game_mate.sh
if [ -n "${KIT:-}" ]; then
    T=$(mktemp -d)
    "${KIT_PYTHON:-$KIT/python/bin/python3}" -I -B "$KIT/madeline_kit.py" selftest "$T/engine"
    rm -rf "$T"
fi
echo "test: all passed"

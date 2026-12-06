#!/bin/sh
# With The Magnificent Puppet Show (game/mate-cd, or MADELINE_MATE_CD) and an
# engine built for it (make GAME=mate): start it headless and let it run past
# its start-up checks (256 colours, the timer, 5 MB free, sound), through the
# opening movie to the name screen, with no missing function or interrupt on
# the way, and see it copy the installer's files into its data folder. Needs
# no input. Skipped, not failed, without the game or the engine.
#   tests/game_mate.sh
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
CD=${MADELINE_MATE_CD:-$ROOT/game/mate-cd}
BIN=${MADELINE_MATE_BIN:-$ROOT/build/mate/madeline-mate}
[ -f "$BIN" ] || [ -f "$BIN.exe" ] || { echo "game_mate: skipped (no engine at $BIN: make GAME=mate)"; exit 0; }
[ -f "$CD/MATE/MATE.EXE" ] || { echo "game_mate: skipped (no game in $CD)"; exit 0; }
OUT=$ROOT/build/test-game-mate
rm -rf "$OUT"
MADELINE_GAME=mate MADELINE_BIN=$BIN MADELINE_CD=$CD "$ROOT/scripts/playtest.sh" "$OUT" "90000 shot name.bmp; 90500 quit"
LOG=$OUT/run.log
fail=0
for want in 'MAD000.DAT' 'MOVIE1.MVE' 'MAD150.DAT' 'SCRN150.BMP' 'waveOutOpen'; do
    grep -qiF "$want" "$LOG" || { echo "game_mate: never saw $want" >&2; fail=1; }
done
for f in MAD010/MAD1.MID MAD260/SCRN261.BMP MAD320/MAD05.SAV; do
    [ -f "$OUT/save/MATE/$f" ] || { echo "game_mate: $f was not copied to the data folder" >&2; fail=1; }
done
if grep -E 'FATAL|ERR:|unimplemented|not answered|no lifted function|exit code' "$LOG" >&2; then fail=1; fi
[ "$fail" = 0 ] && echo "game_mate: ok (the name screen reached)"
[ "$fail" = 0 ] || echo "game_mate: see $LOG" >&2
exit "$fail"

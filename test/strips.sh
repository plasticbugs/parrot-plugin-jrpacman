#!/bin/sh
# test/strips.sh [blank|wipe] [N] -- the Nth jump to another view (2 by
# default) in test/game.script's run, as the console shows it a list at a
# time: the plugin built for the Mac (test/host) with JR_TRACE, which logs
# each list's time, run once to find the jump and again with a snapshot
# after each list from a few before it to a few after. blank: the screen
# off while the new view is sent; wipe: sent from the top down over the
# old one, the characters hidden until it has all arrived (src/jrpic.h).
# These are 0.1.1's views, built here with JRPIC_VIEWS.
#
#   JR_ROMS=/path/to/jrpacman.zip test/strips.sh wipe
#
# Out: $TMPDIR/jr-strips/STYLE.png (8 to a row, a list each) and the
# snapshots in $TMPDIR/jr-strips/STYLE/snaps.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
style=${1:-blank}
nth=${2:-2}
case $style in blank) n=0 ;; wipe) n=1 ;; *) echo "strips.sh: blank or wipe" >&2; exit 2 ;; esac
[ -n "$JR_ROMS" ] && [ -f "$JR_ROMS" ] || { echo "strips.sh: set JR_ROMS to your MAME jrpacman.zip" >&2; exit 2; }
top=${TMPDIR:-/tmp}/jr-strips
out=$top/$style
rm -rf "$out"; mkdir -p "$out/tree/JRPACMAN" "$out/tree/PLUGINS" "$out/snaps"
cp "$JR_ROMS" "$out/tree/JRPACMAN/jrpacman.zip"
"$here/tools/mkcard.sh" "$out/tree" "$out/card.cdr" >/dev/null
"$here/test/host/build.sh" "$here/src" "$out/run" --src '../lib/arcade/arc*.c' --src ../lib/wsg/wsg.c \
    --src ../lib/resnet/resnet.c --src ../lib/scalen/scalen.c --define JRPIC_VIEWS=1 --define JR_TRACE \
    --define JRPIC_STYLE=$n 2>"$out/build.log" ||
    { cat "$out/build.log"; exit 1; }
script=$(cat "$here/test/game.script")
mkdir -p "$out/find"
PC_OUT=$out/find PC_CARD=$out/card.cdr PC_END=39000 PC_SCRIPT=$script "$out/run" 2>"$out/find/trace.txt" >/dev/null
# the lists from 4 before the jump began to 4 after it was done
times=$(awk -v n="$nth" '$1 == "jr:" { t[++k] = $2; if (!b && $4 >= n) b = k; if (!d && $5 >= n) d = k }
    END { if (!b || !d) exit 1; for (i = b - 4; i <= d + 4; i++) print t[i] }' "$out/find/trace.txt") ||
    { echo "strips.sh: there's no jump $nth" >&2; exit 1; }
last=$(printf '%s\n' "$times" | tail -1)
snaps=$(printf '%s\n' "$times" | awk '{ printf "%d:snap=s%04d\n", $1 + 1, NR }')
all=$(printf '%s\n%s\n' "$script" "$snaps" | tr ' ' '\n' | grep . | sort -t: -k1,1n | tr '\n' ' ')
PC_OUT=$out/snaps PC_CARD=$out/card.cdr PC_END=$((last + 200)) PC_SCRIPT=$all "$out/run" 2>/dev/null >/dev/null
# shellcheck disable=SC2046
python3 -I "$here/tools/png256.py" sheet "$top/$style.png" --cols 8 $(ls "$out"/snaps/s*.png) >/dev/null
echo "strips.sh: $(printf '%s\n' "$times" | wc -l | tr -d ' ') lists in $top/$style.png"

#!/bin/sh
# test/actors.sh -- where src/jractors.c puts the characters the arcade's
# window leaves out, checked at every VBLANK (test/actors.c): a minute of
# attract mode, test/play.script's two-player game, a game with the rack
# test (levels cleared, the intermissions) and the fruit brought on early,
# and ten minutes of games with the stick pushed about at random (ghosts
# eaten, their eyes going home).
#
#   JR_ROMS=/path/to/jrpacman.zip test/actors.sh
#
# Needs MAME's jrpacman.zip (JR_ROMS); never put it in the repository.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
[ -n "$JR_ROMS" ] && [ -f "$JR_ROMS" ] || { echo "actors.sh: set JR_ROMS to your MAME jrpacman.zip" >&2; exit 2; }
out=${TMPDIR:-/tmp}/jr-actors
rm -rf "$out"; mkdir -p "$out"
sdk=$here/sdk/firmware/revc/sdk
cc -std=gnu11 -O2 -g -Wall -Wextra -Wno-missing-field-initializers -DARC_ROMS_NO_CARD -DZ80_NO_TRACE \
    -I"$here/src" -I"$here/lib" -I"$sdk" -I"$here/tools/mame-compare" \
    "$here/test/actors.c" "$here/src/jrgame.c" "$here/src/jr.c" "$here/src/jrgfx.c" "$here/src/jrpic.c" \
    "$here/src/jrwhole.c" "$here/src/jractors.c" "$here/lib/scalen/scalen.c" "$here/lib/wsg/wsg.c" "$here/lib/resnet/resnet.c" \
    "$here"/lib/arcade/arc*.c "$sdk/swzip.c" "$sdk/cvscale.c" -o "$out/actors" -lm
fail=0
echo "attract:"; "$out/actors" "$JR_ROMS" 3600 || fail=1
echo "play:"; "$out/actors" "$JR_ROMS" 7200 "$here/test/play.script" || fail=1
echo "levels:"; "$out/actors" "$JR_ROMS" 30000 -levels || fail=1
echo "random:"; "$out/actors" "$JR_ROMS" 36000 -random 16 || fail=1
exit $fail

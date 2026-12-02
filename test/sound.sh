#!/bin/sh
# test/sound.sh [FRAMES] -- the plugin's sound against MAME 0.288's, for a
# two-player game (test/play.script): MAME's -wavwrite (headless,
# mame-dump.sh) and the samples the cart's code makes for the same inputs
# at the same VBLANKs (test/sound/samples.c), through tools/samplecmp.py.
#
#   JR_ROMS=/path/to/jrpacman.zip test/sound.sh
#
# Output in $TMPDIR/jr-sound. Needs MAME's jrpacman.zip (JR_ROMS); never
# put it in the repository.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
frames=${1:-7200}
[ -n "$JR_ROMS" ] && [ -f "$JR_ROMS" ] || { echo "sound.sh: set JR_ROMS to your MAME jrpacman.zip" >&2; exit 2; }
out=${TMPDIR:-/tmp}/jr-sound
rm -rf "$out"; mkdir -p "$out"
sdk=$here/sdk/firmware/revc/sdk
cc -std=gnu11 -O2 -g -Wall -Wextra -Wno-missing-field-initializers -DARC_ROMS_NO_CARD -DZ80_NO_TRACE \
    -I"$here/src" -I"$here/lib" -I"$sdk" -I"$here/tools/mame-compare" \
    "$here/test/sound/samples.c" "$here/src/jrgame.c" "$here/src/jr.c" "$here/src/jrgfx.c" "$here/src/jrpic.c" \
    "$here/src/jrwhole.c" "$here/src/jractors.c" "$here/lib/scalen/scalen.c" "$here/lib/wsg/wsg.c" "$here/lib/resnet/resnet.c" "$here"/lib/arcade/arc*.c "$sdk/swzip.c" "$sdk/cvscale.c" \
    -o "$out/samples" -lm
"$out/samples" "$JR_ROMS" "$out/cart.s16" "$frames" "$here/test/play.script"
"$here/tools/mame-compare/mame-dump.sh" "$here/test/jr.desc" "$out" -roms "$JR_ROMS" -frames "$frames" -pixevery 100000 \
    -script "$here/test/play.script" -wav "$out/mame.wav" >"$out/mame-dump.log" 2>&1 || { cat "$out/mame-dump.log"; exit 1; }
python3 -I "$here/tools/samplecmp.py" "$out/mame.wav" "$out/cart.s16"

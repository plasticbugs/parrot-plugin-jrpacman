#!/bin/sh
# test/compare.sh attract|play [FRAMES] -- the board (src/jr.c) against
# MAME 0.288, frame by frame, with tools/mame-compare.
#
#   JR_ROMS=/path/to/jrpacman.zip test/compare.sh attract
#   JR_ROMS=/path/to/jrpacman.zip test/compare.sh play 7200
#
# attract: a minute of attract mode from power on. play: two coins, a
# two-player game, and the stick turned every 30 to 90 frames
# (test/play.script). Both compare work RAM, video RAM, the CPU's
# registers, every write to the latches, the scroll, the sprites' places
# and the sound chip with its machine time, and every 30th (attract) or
# 60th (play) picture. MAME runs headless (mame-dump.sh). Output in
# $TMPDIR/jr-compare-MODE, with the console's picture of each of those
# VBLANKs beside MAME's in side/. Needs MAME's jrpacman.zip (JR_ROMS); never put
# it in the repository. The console's picture is the plugin's, the whole
# maze at half size; JRPIC_WHOLE=2: at the screen's width, JRPIC_VIEWS=1:
# 0.1.1's three views (src/jrpic.h). JR_DSW=8d sets the DIP switches, as
# MAME's DSW1 port reads them (its defaults c9; 8d: 5 lives, bonus at
# 10,000, hard): the model gets them with -dsw, MAME through a cfg file
# (mame-dump.sh -cfg), as if set in its menu.
set -e
here=$(cd "$(dirname "$0")/.." && pwd)
mode=${1:-attract}
[ -n "$JR_ROMS" ] && [ -f "$JR_ROMS" ] || { echo "compare.sh: set JR_ROMS to your MAME jrpacman.zip" >&2; exit 2; }
out=${TMPDIR:-/tmp}/jr-compare-$mode${JRPIC_WHOLE:+-whole$JRPIC_WHOLE}${JRPIC_VIEWS:+-views}${JR_DSW:+-dsw}
rm -rf "$out"; mkdir -p "$out/roms"
unzip -q -o "$JR_ROMS" -d "$out/roms"
case $mode in
    attract) frames=${2:-3600}; script=; pixevery=30 ;;
    play) frames=${2:-7200}; script="$here/test/play.script"; pixevery=60 ;;
    *) echo "compare.sh: attract or play" >&2; exit 2 ;;
esac
cfg=
if [ -n "${JR_DSW:-}" ]; then
    d=$((0x$JR_DSW))
    # each switch as MAME's cfg keeps a change made in its menu: mask, MAME's default, the value
    cfg=$out/jrpacman.cfg
    {
        echo '<?xml version="1.0"?>'
        echo '<mameconfig version="10"><system name="jrpacman"><input>'
        for f in "3 1" "12 8" "48 0" "64 64" "128 128"; do
            # shellcheck disable=SC2086
            set -- $f
            echo "<port tag=\":DSW1\" type=\"DIPSWITCH\" mask=\"$1\" defvalue=\"$2\" value=\"$((d & $1))\" />"
        done
        echo '</input></system></mameconfig>'
    } > "$cfg"
fi
sdk=$here/sdk/firmware/revc/sdk
cc -std=c11 -O2 -g -Wall -Wextra -Wno-missing-field-initializers -DJR_WRITE_HOOK \
    ${JRPIC_WHOLE:+-DJRPIC_WHOLE=$JRPIC_WHOLE} ${JRPIC_VIEWS:+-DJRPIC_VIEWS=1} \
    -I"$here/src" -I"$here/lib" -I"$sdk" -I"$here/tools/mame-compare" \
    "$here/src/jr.c" "$here/src/jrgfx.c" "$here/src/jrpic.c" "$here/src/jrwhole.c" "$here/src/jractors.c" "$here/lib/scalen/scalen.c" \
    "$here/lib/wsg/wsg.c" "$here/lib/resnet/resnet.c" \
    "$here/lib/arcade/arcscreen.c" "$here/lib/arcade/arclist.c" "$sdk/cvscale.c" "$here/test/model/model.c" \
    -o "$out/model"
"$here/tools/mame-compare/mame-dump.sh" "$here/test/jr.desc" "$out" -roms "$JR_ROMS" -frames "$frames" \
    -pixevery "$pixevery" ${script:+-script "$script"} ${cfg:+-cfg "$cfg"} >"$out/mame-dump.log" 2>&1 || { cat "$out/mame-dump.log"; exit 1; }
"$out/model" "$out/roms" "$out" -frames "$frames" -pixevery "$pixevery" ${script:+-script "$script"} -console \
    ${JR_DSW:+-dsw "$JR_DSW"}
python3 -I "$here/tools/mame-compare/compare.py" "$here/test/jr.desc" "$out/mame.dump" "$out/model.dump" \
    "$out/mame.pix" "$out/model.pix" --taps "$out/mame.taps" "$out/model.taps"
# The console's picture of the same VBLANKs (src/jrpic.c), beside MAME's:
# $out/side/NNNNN.png
tools=$here/tools
mkdir -p "$out/png-mame" "$out/png-console" "$out/side"
python3 -I "$tools/mame-compare/pix2png.py" "$out/mame.pix" "$out/png-mame" >/dev/null
python3 -I "$tools/mame-compare/pix2png.py" "$out/console.pix" "$out/png-console" >/dev/null
for f in "$out"/png-console/*.png; do
    b=$(basename "$f")
    python3 -I "$tools/png256.py" side "$out/side/$b" "$out/png-mame/$b" "$f" >/dev/null
done
echo "compare.sh: MAME's pictures and the console's side by side in $out/side"

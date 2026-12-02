#!/bin/sh
# test/dips.sh -- the settings page (keypad 3, lib/dips) on the Mac.
#
#   JR_ROMS=path/to/jrpacman.zip [MAME_ROMPATH=folder/with/coleco.zip] test/dips.sh
#
#   1. lib/dips's own test: the keys, the page's lines, the file's bytes
#   2. test/restart.c: jr_power_on() again with the switches changed is the
#      board at power on with them, frame for frame (after a game under
#      way), as jrg_restart() starts it again
#   3. src/ on the kit's model of the console and the card (test/host), as
#      test/run.sh runs it:
#        dips-menu   a card as firmware 1.14's menu leaves it (jrpacman.dip,
#                    16 zeros, made beside the set): keypad 3, right (LIVES
#                    3 to 5), keypad 3 again: the file has them, the game
#                    starts again, and a game has 5 lives
#        dips-kept   the same card again, the page left shut: 5 from the start
#        dips-old    a card with no jrpacman.dip (a menu before 1.14): the
#                    page says the change isn't kept, the game has 5 all the
#                    same, and no file is made (the plugin makes none:
#                    DIPS_NO_CREATE, src/jrdips.c)
#        dips-none   a card with no jrpacman.dip, the page never opened: no
#                    file, 3 lives
#      Each run's lists then go to the real kernel in headless MAME
#      (tools/mame-replay.sh, with the BIOS in MAME_ROMPATH), and MAME's
#      picture must be the model's.
#
# The lives are the Jr. heads at the bottom left while READY! is up, a head
# a life. test/compare.sh with JR_DSW=8d checks the board against MAME with
# the switches changed. Output in a new folder each time,
# $TMPDIR/jrpacman-dips.XXXXXX (it says which).
set -e
here=$(cd "$(dirname "$0")" && pwd)
top=$(cd "$here/.." && pwd)
out=$(mktemp -d "${TMPDIR:-/tmp}/jrpacman-dips.XXXXXX")
echo "(output in $out)"
status=0
cc=${CC:-cc}
flags="-std=c11 -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -Wall -Wextra -Wno-missing-field-initializers"
sdk=$top/sdk/firmware/revc/sdk

echo "lib/dips"
# shellcheck disable=SC2086
$cc $flags -I"$top/lib" "$top/lib/dips/test.c" "$top/lib/dips/dips.c" -o "$out/dips-test"
"$out/dips-test" | tail -1 || status=1

[ -n "$JR_ROMS" ] || { echo "(the rest needs JR_ROMS, MAME's jrpacman.zip)"; exit $status; }
[ -f "$JR_ROMS" ] || { echo "test/dips.sh: no $JR_ROMS" >&2; exit 2; }

echo "restart"
$cc -std=c11 -O2 -g -Wall -Wextra -Wno-missing-field-initializers -DARC_ROMS_NO_CARD -I"$top/src" -I"$top/lib" \
    -I"$sdk" -I"$sdk/../sdplayer" "$here/restart.c" "$top/src/jr.c" "$top/lib/wsg/wsg.c" "$top/lib/arcade/arcroms.c" \
    "$sdk/swzip.c" -lm -o "$out/restart" 2>&1 | grep -v 'reducing alignment' || true
"$out/restart" "$JR_ROMS" fresh "$out/fresh.txt" | sed 's/^/  /'
"$out/restart" "$JR_ROMS" again "$out/again.txt" | sed 's/^/  /'
if cmp -s "$out/fresh.txt" "$out/again.txt"; then echo "  restarted with 5 lives, hard: the board as at power on with them, 3600 frames"
else echo "  FAIL: the restarted board differs from one powered on: $(cmp "$out/fresh.txt" "$out/again.txt")"; status=1; fi

# the plugin's src/ on the model, as test/run.sh builds it (the kit's lib/)
nl='
'
bopts="--src${nl}../lib/arcade/arc*.c${nl}--src${nl}../lib/wsg/wsg.c${nl}--src${nl}../lib/resnet/resnet.c$nl"
bopts="$bopts--src${nl}../lib/scalen/scalen.c"
set -f; IFS=$nl
# shellcheck disable=SC2086
if ! sh "$here/host/build.sh" "$top/src" "$out/run" $bopts > "$out/build.log" 2>&1; then built=0; else built=1; fi
set +f; IFS=' 	'"$nl"
[ $built = 1 ] || { echo "FAIL: the model's build:"; tail "$out/build.log"; exit 1; }
if grep -v '^ld: warning' "$out/build.log" | grep -q 'warning:'; then echo "FAIL: warnings:"; grep 'warning:' "$out/build.log" | head; status=1; fi
have_mame=0
if [ -n "$MAME_ROMPATH" ] && command -v mame >/dev/null 2>&1 && command -v sjasmplus >/dev/null 2>&1; then have_mame=1; fi

card() {        # card NAME [dip]: jrpacman.zip in /ARCADE, and the menu's jrpacman.dip with "dip"
    rm -rf "$out/tree-$1"
    mkdir -p "$out/tree-$1/ARCADE" "$out/tree-$1/PLUGINS"
    cp "$JR_ROMS" "$out/tree-$1/ARCADE/jrpacman.zip"
    [ "$2" != dip ] || head -c 16 /dev/zero > "$out/tree-$1/ARCADE/jrpacman.dip"
    "$top/tools/mkcard.sh" "$out/tree-$1" "$out/$1.cdr" fat32 mbr >/dev/null
}
dip_of() {      # dip_of CARD: jrpacman.dip's bytes in hex ("none": no file)
    mkdir -p "$out/mnt"
    hdiutil attach -quiet -readonly -nobrowse -mountpoint "$out/mnt" "$1"
    if [ -f "$out/mnt/ARCADE/jrpacman.dip" ]; then od -An -tx1 "$out/mnt/ARCADE/jrpacman.dip" | tr -d ' \n'; else echo none; fi
    hdiutil detach -quiet "$out/mnt"
}
model() {       # model NAME CARD SCRIPT
    o=$out/$1
    mkdir -p "$o"
    echo "$1"
    PC_OUT=$o PC_CARD=$2 PC_NEED0=/ARCADE/jrpacman.zip PC_END=16000 PC_SCRIPT=$3 "$out/run" >"$o/run.log" 2>&1 || true
    if grep -Eq '^FAIL|^  FAIL|FAILED|runtime error' "$o/run.log"; then
        echo "  FAIL:"; grep -E '^FAIL|^  FAIL|FAILED|runtime error' "$o/run.log" | head -5 | sed 's/^/    /'; status=1
    fi
    grep -o 'note "JRPAC[^"]*"' "$o/log.txt" | tail -1 | sed 's/^/  /'
    grep -q 'note "JRPAC [0-9]*/s' "$o/log.txt" || { echo "  FAIL: no game note"; status=1; }
    if [ $have_mame = 1 ]; then
        if "$top/tools/mame-replay.sh" "$o/lists.bin" "$o" 120 >"$o/mame.log" 2>&1 &&
           python3 -I "$top/tools/png256.py" same "$o/screen.png" "$o/mame-256x192.png" >>"$o/mame.log" 2>&1; then
            echo "  MAME: the real kernel shows the same picture ($(grep -o '[0-9]* of [0-9]* lists run' "$o/mame.log"))"
            if grep -q 'lists back to back' "$o/mame.log" && ! grep -q ' 0 of them followed by a wait' "$o/mame.log"; then
                echo "  FAIL in MAME: $(grep 'back to back' "$o/mame.log" | sed 's/^replay: //')"; status=1
            fi
        else echo "  FAIL in MAME:"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1; fi
    fi
}
# 3: the page; right: LIVES 3 to 5; 3: back, the game again; a coin and
# a start once the board started again is past its start-up (6 seconds
# on), and READY! up at 14 seconds
page="4000:key=3 4100:key= 4500:snap=page 4600:joy=right 4700:joy= 5000:snap=changed 5100:key=3 5200:key=
      11000:key=* 11150:key= 12000:key=1 12150:key= 14000:snap=game"
page=$(echo $page)      # one line: the model's script reads up to a space, not a line's end
plain="11000:key=* 11150:key= 12000:key=1 12150:key= 14000:snap=game"
lives5=444950530101cd
card menu dip
model dips-menu "$out/menu.cdr" "$page"
d=$(dip_of "$out/menu.cdr")
case $d in "$lives5"*) echo "  jrpacman.dip: $d (lives 5)" ;; *) echo "  FAIL: jrpacman.dip is $d"; status=1 ;; esac
model dips-kept "$out/menu.cdr" "$plain"
card old
model dips-old "$out/old.cdr" "$page"
d=$(dip_of "$out/old.cdr")
if [ "$d" = none ]; then echo "  no jrpacman.dip made"; else echo "  FAIL: jrpacman.dip is $d"; status=1; fi
card none
model dips-none "$out/none.cdr" "$plain"
d=$(dip_of "$out/none.cdr")
if [ "$d" = none ]; then echo "  no jrpacman.dip made"; else echo "  FAIL: jrpacman.dip is $d"; status=1; fi
python3 -I - "$out" "$top/tools" <<'PYEND' || status=1
import sys
sys.path.insert(0, sys.argv[2])
import png256
bad = 0
# the lives: the Jr. heads in the bottom status row (lines 160-175), left of
# the middle, counted as runs of lit pixels along a line through them
LINE = 168
for name, want in (("dips-menu", 5), ("dips-kept", 5), ("dips-old", 5), ("dips-none", 3)):
    _, _, rows = png256.read(sys.argv[1] + "/" + name + "/game.png")
    lit = [rows[LINE][x] != (0, 0, 0) for x in range(16, 128)]
    n = sum(1 for i in range(len(lit)) if lit[i] and (i == 0 or not lit[i - 1]))
    print("  %s: %d lives" % (name, n) if n == want else "  FAIL: %s shows %d lives, not %d" % (name, n, want))
    bad += n != want
# the page's line 19 (lines 152-159), "NOT SAVED: GET FIRMWARE 1.14", on a
# card without the menu's file only
for name, want in (("dips-menu", False), ("dips-old", True)):
    _, _, rows = png256.read(sys.argv[1] + "/" + name + "/changed.png")
    lit = any(p != (0, 0, 0) for y in range(152, 160) for p in rows[y])
    print("  %s: the page %s" % (name, "says the change isn't kept" if lit else "says nothing of keeping it")
          if lit == want else "  FAIL: %s's page %s the not-saved line" % (name, "has" if lit else "lacks"))
    bad += lit != want
sys.exit(1 if bad else 0)
PYEND
[ $status = 0 ] && echo "dips: all passed" || echo "dips: FAILED"
exit $status

// SPDX-License-Identifier: MIT
// test/actors.c -- src/jractors.c against the board's own sprites, at
// every VBLANK of a run of the plugin's code (src/jrgame.c), for
// test/actors.sh:
//
// - every sprite the arcade shows (slots 1-6) is the one jractors.c makes
//   from the game's actors at the VBLANK before: the same code and flips,
//   colour and place on the maze;
// - the ones it leaves out that jractors.c places (the ghosts and the
//   fruit off the window) move as the shown ones do: from each VBLANK to
//   the next, no more than 3 pixels either way, kept apart by actor (the
//   slots trade), and the same when one leaves the window or comes back.
//
//   actors JRPACMAN.ZIP FRAMES [SCRIPT | -levels | -random SEED]
//
// SCRIPT: test/play.script's inputs. -levels: a two-player game with the
// stick moved about and, in the game, the rack test switch on for a
// moment every 700 frames from frame 1500 (each time the level is
// cleared, and the intermissions come), and the fruit brought on early:
// at 10 dots eaten the count (480A) goes to 95, and the fruit comes at
// 96. -random: one-player games one after another, the stick pushed a new
// way (from SEED) every quarter second to second and a quarter, so ghosts
// get eaten and their eyes go home. Exits 1 if a check fails.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "jr.h"
#include "jrgame.h"
#include "jrpic.h"
#include "mame_compare.h"

static uint8_t zip[256 * 1024], list[16384];
static mc_script_t script;
static bool levels;
static uint32_t rnd;                    // -random's state (0: not -random)
static unsigned held1, held2;

static uint8_t ram_was[0x1000];         // the RAM at the VBLANK before
static jr_actors_t act_was;
static bool have_was;

typedef struct {
    uint32_t frame;
    int16_t mx, my;
    bool left_out;
} seen_t;
static seen_t seen[6];                  // each actor's last place drawn

static uint32_t shown_kept[2], same[2], left_out, by_who[6], ghost_eyes, ghost_home, ghost_blue, ghost_chasing, fruit_play, moves[3], worst[3],
    jumps, differ, shown_other, shown_eyes, shown_fruit;
static const char *move_name[3] = {"off the window", "leaving it", "coming back"};

static void check(void) {
    jr_video_t v;
    jr_video(&v);
    if (have_was) {
        jra_place_t p[8];
        jra_places(&act_was, v.scroll, p);
        const int w0 = 208 - v.scroll, w = w0 < 0 ? 0 : w0 > 208 ? 208 : w0;
        for (int k = 0; k < 8; k++) {
            int sx = 272 - v.spr2[2 * k + 1];
            const int sy = v.spr2[2 * k] - 31 + (k <= 2 ? 1 : 0);
            if (sx > 256 && sx - 256 + 15 >= 16) sx -= 256;
            const bool on_screen = !(sx + 15 < 16 || sx > 271 || sy + 15 < 0 || sy > 223) && (v.spr[2 * k + 1] & 0x1f);
            int mx, my;
            bool out;
            if (on_screen) {
                if (k == 0 || k == 7) {
                    shown_other++;
                    continue;
                }
                mx = w + 208 - sy;
                my = sx - 16;
                // (outside play and the demo the game doesn't keep the
                // ninth bits, and nothing is placed from them: counted apart)
                const bool kept = act_was.kept;
                shown_kept[kept]++;
                if (kept && ram_was[0xe00] == 3) {
                    if (p[k].who == 5) shown_fruit++;
                    else if (p[k].who < 4 && ram_was[0xdac + p[k].who]) shown_eyes++;
                }
                if (p[k].mx == mx && p[k].my == my && p[k].code == v.spr[2 * k] && p[k].colour == v.spr[2 * k + 1] &&
                    p[k].on == kept)
                    same[kept]++;
                else if (kept && differ++ < 10)
                    printf("frame %u slot %d: the arcade's sprite %02X %02X at %d,%d, the game's actors %s%02X %02X at %d,%d\n",
                           (unsigned)jr.frames, k, v.spr[2 * k], v.spr[2 * k + 1], mx, my, p[k].on ? "" : "(off) ",
                           p[k].code, p[k].colour, p[k].mx, p[k].my);
                out = false;
            } else if (p[k].on) {
                left_out++;
                const int a = p[k].who;
                by_who[a]++;
                if (ram_was[0xe00] == 3) {      // in a game
                    if (a == 5) fruit_play++;
                    else if (ram_was[0xdac + a]) ghost_eyes++;       // 4DAC-4DAF: 0 the ghost, else its eyes on their way
                    else if (ram_was[0xda0 + a] != 1) ghost_home++;  // 4DA0-4DA3: 1 out of the house
                    else if (ram_was[0xda7 + a]) ghost_blue++;  // 4DA7-4DAA: blue
                    else ghost_chasing++;
                }
                mx = p[k].mx;
                my = p[k].my;
                out = true;
            } else
                continue;
            const int a = p[k].who;
            seen_t *s = &seen[a];
            if (s->frame + 1 == jr.frames && (out || s->left_out)) {
                const int m = out && s->left_out ? 0 : out ? 1 : 2;
                const int dx = abs(mx - s->mx), dy = abs(my - s->my), d = dx > dy ? dx : dy;
                moves[m]++;
                if ((uint32_t)d > worst[m]) worst[m] = (uint32_t)d;
                if (d > 3 && jumps++ < 10)
                    printf("frame %u: actor %d %s, %d,%d to %d,%d\n", (unsigned)jr.frames, a, move_name[m], s->mx, s->my,
                           mx, my);
            }
            s->frame = jr.frames;
            s->mx = (int16_t)mx;
            s->my = (int16_t)my;
            s->left_out = out;
        }
    }
    jra_take(&act_was, jr.ram);
    memcpy(ram_was, jr.ram, sizeof ram_was);
    have_was = true;
}

static void at_vblank(void) {
    const uint32_t fr = jr.frames;
    if (levels) {
        held1 = held2 = 0;
        if ((fr >= 400 && fr < 410) || (fr >= 450 && fr < 460)) held1 |= JR_P1_COIN;
        if (fr >= 520 && fr < 530) held2 |= JR_P2_START2;
        if (fr > 1500 && (fr / 240) % 4 == 1) held1 |= JR_P1_LEFT;
        if (fr > 1500 && (fr / 240) % 4 == 3) held1 |= JR_P1_UP;
    } else if (rnd) {
        static uint32_t turn_at;
        static unsigned way;
        held1 = held2 = 0;
        if (fr % 6000 >= 400 && fr % 6000 < 410) held1 |= JR_P1_COIN;
        if (fr % 6000 >= 520 && fr % 6000 < 530) held2 |= JR_P2_START1;
        if (fr > 600 && fr >= turn_at) {
            rnd = rnd * 1103515245u + 12345u;
            way = (rnd >> 16) & 3;
            turn_at = fr + 15 + (rnd >> 8) % 60;
        }
        if (fr > 600) held1 |= (const unsigned[]){JR_P1_UP, JR_P1_LEFT, JR_P1_RIGHT, JR_P1_DOWN}[way];
    } else
        for (int i = 0; i < script.n; i++)
            if (script.ev[i].frame == fr) {
                if (!strcmp(script.ev[i].name, "p1")) held1 = mc_apply(held1, 0x2f, script.ev[i].value);
                else if (!strcmp(script.ev[i].name, "p2")) held2 = mc_apply(held2, 0x60, script.ev[i].value);
            }
    jr_inputs((uint8_t)held1, (uint8_t)held2);
    // the rack test (IN0 bit 4, on at 0): jr_inputs keeps it off, so here
    // by hand, for the frames until the next list's inputs
    if (levels && fr >= 1500 && fr % 700 < 4 && jr.ram[0xe00] == 3) jr.in_p1 &= (uint8_t)~0x10;
    if (levels && jr.ram[0xe00] == 3 && jr.ram[0xe04] == 3 && jr.ram[0x80a] == 10 && !jr.ram[0x80b]) jr.ram[0x80a] = 95;
    check();
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: actors JRPACMAN.ZIP FRAMES [SCRIPT | -levels | -random SEED]\n");
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) {
        perror(argv[1]);
        return 1;
    }
    const uint32_t size = (uint32_t)fread(zip, 1, sizeof zip, f);
    fclose(f);
    levels = argc > 3 && !strcmp(argv[3], "-levels");
    if (argc > 4 && !strcmp(argv[3], "-random")) rnd = (uint32_t)atoi(argv[4]) * 2654435761u + 1;
    if (!levels && !rnd && mc_script_load(argc > 3 ? argv[3] : NULL, &script) != 0) {
        perror(argv[3]);
        return 1;
    }
    jrg_screen_init();
    uint32_t room;
    uint8_t *scratch = jrpic_scratch(&room);
    jrg_roms_place(scratch);
    if (arc_roms_take_mem(zip, size, jrg_roms, JRG_NROMS, 0, scratch + JRG_SCRATCH_ROM, room - JRG_SCRATCH_ROM) !=
        ARC_ROMS_ALL(JRG_NROMS)) {
        fprintf(stderr, "actors: %s isn't MAME's jrpacman set\n", argv[1]);
        return 1;
    }
    jrg_frame_hook = at_vblank;
    jrg_start();
    const uint32_t frames = (uint32_t)atoi(argv[2]);
    uint8_t most = 0, sub_was = 0;
    uint32_t cleared = 0, intermissions = 0;
    while (jr.frames < frames) {
        jrg_list(list, (uint8_t)held1, (uint8_t)held2);
        const uint8_t sub = jr.ram[0xe04];      // 4E04 in a game: 3 playing, 12-31 a level cleared, 32 an intermission
        if (jr.ram[0xe00] == 3 && sub == 3 && jr.ram[0xe13] > most) most = jr.ram[0xe13];   // 4E13: the level, from 0
        if (jr.ram[0xe00] == 3 && sub == 32 && sub_was != 32) intermissions++;
        if (jr.ram[0xe00] == 3 && sub == 12 && sub_was != 12) cleared++;
        sub_was = sub;
    }
    printf("%u frames: %u sprites the arcade shows in play and the demo (slots 1-6), %u the same from the game's actors",
           (unsigned)jr.frames, (unsigned)shown_kept[1], (unsigned)same[1]);
    printf("\n  of them in a game: eyes going home %u, the fruit %u", (unsigned)shown_eyes, (unsigned)shown_fruit);
    printf("\n  elsewhere %u, %u the same", (unsigned)shown_kept[0], (unsigned)same[0]);
    if (shown_other) printf(" (and %u in slots 0 and 7)", (unsigned)shown_other);
    printf("\n  %u it leaves out placed: ghosts %u %u %u %u, Jr. %u, the fruit %u\n", (unsigned)left_out,
           (unsigned)by_who[0], (unsigned)by_who[1], (unsigned)by_who[2], (unsigned)by_who[3], (unsigned)by_who[4],
           (unsigned)by_who[5]);
    printf("  of them in a game: ghosts chasing %u, blue %u, at the house %u, eyes going home %u; the fruit %u\n",
           (unsigned)ghost_chasing, (unsigned)ghost_blue, (unsigned)ghost_home, (unsigned)ghost_eyes, (unsigned)fruit_play);
    for (int m = 0; m < 3; m++)
        printf("  %s: %u moves, the most %u pixels\n", move_name[m], (unsigned)moves[m], (unsigned)worst[m]);
    if (levels)
        printf("  %u levels cleared, %u intermissions, up to level %u\n", (unsigned)cleared, (unsigned)intermissions,
               (unsigned)most + 1);
    if (differ || jumps) {
        printf("actors: %u sprites differ, %u jumps\n", (unsigned)differ, (unsigned)jumps);
        return 1;
    }
    return 0;
}

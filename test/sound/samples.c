// SPDX-License-Identifier: MIT
// test/sound/samples.c -- the plugin's samples (src/jrgame.c, the cart's
// code) for an input script, as raw int16 at the lists' rate, for
// tools/samplecmp.py against MAME's -wavwrite (test/sound.sh). The inputs
// go in at the board's VBLANKs, as test/model/model.c and MAME's
// dump.lua put them, so the game is the same frame for frame.
//
//   samples JRPACMAN.ZIP OUT.s16 FRAMES [SCRIPT]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "jr.h"
#include "jrgame.h"
#include "jrpic.h"
#include "mame_compare.h"

static uint8_t zip[256 * 1024], list[16384];
static mc_script_t script;
static unsigned held1, held2;

static void at_vblank(void) {
    for (int i = 0; i < script.n; i++)
        if (script.ev[i].frame == jr.frames) {
            if (!strcmp(script.ev[i].name, "p1")) held1 = mc_apply(held1, 0x2f, script.ev[i].value);
            else if (!strcmp(script.ev[i].name, "p2")) held2 = mc_apply(held2, 0x60, script.ev[i].value);
        }
    jr_inputs((uint8_t)held1, (uint8_t)held2);
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: samples JRPACMAN.ZIP OUT.s16 FRAMES [SCRIPT]\n");
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) {
        perror(argv[1]);
        return 1;
    }
    const uint32_t size = (uint32_t)fread(zip, 1, sizeof zip, f);
    fclose(f);
    if (mc_script_load(argc > 4 ? argv[4] : NULL, &script) != 0) {
        perror(argv[4]);
        return 1;
    }
    jrg_screen_init();
    uint32_t room;
    uint8_t *scratch = jrpic_scratch(&room);
    jrg_roms_place(scratch);
    if (arc_roms_take_mem(zip, size, jrg_roms, JRG_NROMS, 0, scratch + JRG_SCRATCH_ROM, room - JRG_SCRATCH_ROM) !=
        ARC_ROMS_ALL(JRG_NROMS)) {
        fprintf(stderr, "samples: %s isn't MAME's jrpacman set\n", argv[1]);
        return 1;
    }
    jrg_frame_hook = at_vblank;
    jrg_start();
    FILE *out = fopen(argv[2], "wb");
    if (!out) {
        perror(argv[2]);
        return 1;
    }
    const uint32_t frames = (uint32_t)atoi(argv[3]);
    uint32_t lists = 0;
    while (jr.frames < frames) {
        jrg_list(list, (uint8_t)held1, (uint8_t)held2);
        fwrite(jrg_samples, sizeof jrg_samples[0], ARC_PCM_N, out);
        lists++;
    }
    fclose(out);
    fprintf(stderr, "samples: %u frames, %u lists, %u pictures, watchdog %u\n", (unsigned)jr.frames, (unsigned)lists,
            (unsigned)jrg_run.pictures, (unsigned)jr.wd_fired);
    return 0;
}

// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// jrgame.c -- the game a list at a time (jrgame.h).
#include "jrgame.h"

#include <string.h>

#include "jr.h"
#include "jrgfx.h"
#include "jrpic.h"

arc_screen_t jrg_screen;
arc_dac_t jrg_dac;
arc_run_t jrg_run;
uint32_t jrg_dropped;
uint8_t jrg_dsw = 0xc9;
static arc_sprites_t sprites;
static arc_heal_t heal;
static wsg_pcm_t pcm;

// The ROMs. 2c goes into the room of the sprites' decoded rows (it is
// decoded out of first), 2e into the scaled maze's (jrpic_scratch), so
// neither costs RAM of its own.
static uint8_t p9e[0x100], p9f[0x100], p9p[0x100], p7p[0x100];
#define G2C ((uint8_t *)jr_sprite_rows)
static uint8_t *g2e;
arc_rom_t jrg_roms[JRG_NROMS] = {
    {"jr.pac-man_8d_11-9-83.8d", 0x2000, 0xe3fa972e, jr_rom_lo},
    {"jr.pac-man_8e_11-9-83.8e", 0x2000, 0xec889e94, jr_rom_lo + 0x2000},
    {"jr.pac-man_8h_11-9-83.8h", 0x2000, 0x35f1fc6e, jr_rom_hi},
    {"jr.pac-man_8j_11-9-83.8j", 0x2000, 0x9737099e, jr_rom_hi + 0x2000},
    {"jr.pac-man_8k_11-9-83.8k", 0x2000, 0x5252dd97, jr_rom_hi + 0x4000},
    {"jr.pac-man_2c_11-9-83.2c", 0x2000, 0x0527ff9b, G2C},
    {"jr.pac-man_2e_11-9-83.2e", 0x2000, 0x73477193, NULL},
    {"a290-27axv-bxhd.9e", 0x100, 0x029d35c4, p9e},
    {"a290-27axv-cxhd.9f", 0x100, 0xeee34a79, p9f},
    {"a290-27axv-axhd.9p", 0x100, 0x9f6ea9d8, p9p},
    {"a290-27axv-dxhd.7p", 0x100, 0xa9cc86bf, p7p},
};
void jrg_roms_place(uint8_t *scratch) { jrg_roms[6].to = g2e = scratch; }

// ---- each VBLANK's picture, for the list it falls in ---------------------------------------------
void (*jrg_frame_hook)(void);
int16_t jrg_samples[ARC_PCM_N];
static jr_video_t keep[2];
static jr_video_t latest;               // the newest VBLANK's sprites, scroll and banks
static jr_actors_t actors, actors_next; // the game's actors at the VBLANK before latest's (its sprites), and at latest's
static void on_frame(void) {
    jr_video(&keep[arc_run_vblank(&jrg_run, jr_now())]);
    memcpy(latest.spr, jr.ram + 0xff0, sizeof latest.spr);
    memcpy(latest.spr2, jr.spr2, sizeof latest.spr2);
    latest.scroll = jr.scroll;
    latest.latch2 = jr.latch2;
    latest.flip = (uint8_t)((jr.latch1 >> 3) & 1);
    actors = actors_next;
    jra_take(&actors_next, jr.ram);
    if (jrg_frame_hook) jrg_frame_hook();
}

void jrg_screen_init(void) {
    arc_screen_init(&jrg_screen);
    arc_dac_init(&jrg_dac);
}

static bool screen_off;                 // R1 as the lists have sent it: the display off

void jrg_start(void) {
    jr_decrypt();
    jr_gfx_decode(G2C, g2e);            // (the tiles first: 2c is in the sprites' room)
    jr_palette_decode(p9e, p9f, p9p);
    jrg_restart();
}

// (the decoding above is done once: the program's XOR and the tiles are in place)
void jrg_restart(void) {
    jrpic_init();
    jrpic_forget();                     // (at the start, as it is already: nothing drawn)
    arc_screen_sprites(&jrg_screen, &sprites);
    arc_heal_init(&heal);
    memset(keep, 0, sizeof keep);
    memset(&latest, 0, sizeof latest);
    memset(&actors, 0, sizeof actors);
    memset(&actors_next, 0, sizeof actors_next);
    screen_off = false;
    jr_power_on(p7p, on_frame);
    jr.dsw = jrg_dsw;
    wsg_pcm_init(&pcm, (uint64_t)jr.snd.rate * ARC_PCM_PERIOD_T, (uint64_t)ARC_PCM_N * 3579545u,
                 (float)ARC_PCM_N * 3579545.0f / (float)ARC_PCM_PERIOD_T, 15.0f);
    arc_run_start(&jrg_run, jr_now(), ARC_CYCLES_Q16(JR_HZ), 2600, 4);
}

// The WSG's level on the DAC: MAME's route gain (1.0) x the DAC's levels
// for MAME's 1.0 x 64
#define JRG_GAIN (1.0f * 2000.0f * 64.0f)

#ifdef JRPIC_WHOLE
// The test builds with the whole maze (jrwhole.c): is the last picture
// still being sent? arc_heal_busy says so while a band's bit is set, and
// the bit stays set after the band's bytes have gone, until a list's
// search passes the band's start: in busy play that cost a picture in
// five. Here a band counts only with bytes in it still to send.
static bool busy(void) {
    if (!arc_heal_busy(&heal, &jrg_screen)) return false;
    const uint32_t m = jrg_screen.bands & ~(heal.forgot[0] | heal.forgot[1]);
    for (unsigned b = 0; b < 24; b++)
        if ((m >> b & 1) && (memcmp(jrg_screen.want_pat + b * 256, jrg_screen.vram_pat + b * 256, 256) ||
                             memcmp(jrg_screen.want_col + b * 256, jrg_screen.vram_col + b * 256, 256)))
            return true;
    return false;
}
#endif

size_t jrg_list(uint8_t *out, uint8_t p1, uint8_t p2) {
    static arc_sprite_t spr[ARC_SPR_MAX];
    jr_inputs(p1, p2);
    jr_run_to(arc_run_next(&jrg_run));
#ifdef JRPIC_WHOLE
    const int k = arc_run_picture(&jrg_run, busy());
#else
    const int k = arc_run_picture(&jrg_run, arc_heal_busy(&heal, &jrg_screen));
#endif
    if (k >= 0) jrpic_draw(&jrg_screen, &keep[k], 4);
    arc_sprites_set(&jrg_screen, spr, jrpic_sprites(&latest, &actors, jr.ram, spr, &jrg_dropped));
    int16_t *const s = jrg_samples;
    wsg_update(&jr.snd, jr_wsg_now());
    wsg_pcm(&jr.snd, &pcm, JRG_GAIN, s, ARC_PCM_N);
    // a jump to another view with the screen off: R1 without its display
    // bit, then with it, sent by the heal (which keeps them in heal.regs)
    // as its next register
    const bool off = jrpic_blank();
    if (off != screen_off) {
        heal.regs[1] = off ? 0xA0 : 0xE0;   // (the heal adds the 16x16 sprites' bit)
        heal.reg = 1;
    }
    arc_heal_tables(&heal, &jrg_screen, 32);
    const uint8_t reg_was = heal.reg;
    const size_t n = arc_heal_list(&heal, &jrg_screen, out, arc_screen_pcm_list(&jrg_screen, out, arc_dac_samples(&jrg_dac, s, ARC_PCM_N)));
    if (off != screen_off && heal.reg != reg_was && reg_was == 1) {
        screen_off = off;
        jrpic_blank_sent(&jrg_screen, off);
    }
    jrpic_sent(&jrg_screen, jrg_screen.dirty ? jrg_screen.bands : 0);
    return n;
}

// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// Jr. Pac-Man: the 1983 Bally Midway arcade game on a ColecoVision.
//
// The arcade board runs here as MAME 0.288 runs it (src/jr.c), a list at
// a time (lib/arcade, jrgame.c): its picture goes to the console through
// jrpic.c, its sound chip's output as samples through the console's sound
// chip. The game is the user's own MAME set, jrpacman.zip (NEEDS
// /ARCADE/jrpacman.zip), wherever the menu found it, or under an older
// menu /ARCADE, then /JRPACMAN and /JRPACMAN.ZIP.
//
// Keypad 3 on either controller (or a USB pad's Home) opens the settings
// page: the board's DIP switches by MAME's names (lib/dips,
// src/jrpacman_dips.h), kept in jrpacman.dip next to the set. A change
// starts the board again, as at power on. The file is made by the menu
// (firmware 1.14, USES dips): the plugin, short of RAM, only writes into it
// (DIPS_NO_CREATE, jrdips.c).
//
//   note "JRPAC 60/s 0L 8.7ms s0 h1"  pictures a second, lists run again since
//                                    the start, the slowest list, the bus loop's
//                                    refusals (with JRPIC_VIEWS, then " v3":
//                                    the jumps to another view so far)
//   note "JRPAC: 2 of 11 ROMs missing"      (the first one's name on the TV)
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"

#include "cvdiag.h"
#include "cvframes.h"
#include "cvinput.h"
#include "cvsd.h"
#include "cvusb.h"
#include "dips/dipsarc.h"
#include "dips/dipscard.h"
#include "font8.h"
#include "gbkernel.h"
#include "handoff.h"
#include "jr.h"
#include "jrgame.h"
#include "jrpacman_dips.h"
#include "jrpic.h"

static arc_coin_t coin;
static arc_late_t late;
static uint8_t list[CVF_LIST_MAX];
static fs_t fs;
static dips_t dips;                     // the settings page and the board's switches
static char folder_buf[FS_LNAME];
static const char *folder = "/";        // the set's folder: jrpacman.dip's

// ---- the console ---------------------------------------------------------------------------------
static void tick(void) { cvf_task(time_us_32()); }

static void send(size_t n) {
    while (!cvf_publish(list, n)) {
        cvf_task(time_us_32());
        cvusb_task();
    }
    arc_late_published(&late);
    cvf_task(time_us_32());
}

// a message in the menu's font, in plain lists until RESET
static void text(int col, int row, const char *s, uint8_t colour) {
    for (; *s; s++, col++)
        for (int r = 0; r < 8; r++) {
            const int c = *s >= 32 && *s < 96 ? *s : (*s >= 'a' && *s <= 'z' ? *s - 32 : '?');
            uint8_t px[8];
            for (int i = 0; i < 8; i++) px[i] = (font8[c - 32][r] >> (7 - i) & 1) ? colour : ARC_BLACK;
            arc_screen_span(&jrg_screen, (unsigned)(row * 256 + col * 8 + r), px);
        }
    arc_screen_band(&jrg_screen, (unsigned)row);
}
// l1..l3: what's wrong; h1, h2: what to do
static void __attribute__((noreturn)) stop(const char *l1, const char *l2, const char *l3, const char *h1,
                                           const char *h2, const char *note) {
    text(2, 2, "JR. PAC-MAN", 11);
    text(2, 5, l1, 15);
    text(2, 6, l2, 15);
    text(2, 7, l3, 15);
    text(2, 10, h1, 14);
    text(2, 11, h2, 14);
    text(2, 22, "RESET: BACK TO THE MENU", 14);
    cvf_note(note);
    uint8_t psg[10];
    const int np = arc_dac_silence(&jrg_dac, psg);
    for (;;) send(arc_screen_plain_list(&jrg_screen, list, psg, np));
}

// ---- the controls -----------------------------------------------------------------------------------
// Either controller's stick, or either USB pad's d-pad or left stick,
// moves Jr. (the upright cabinet has one stick for both players). Four
// ways, as MAME's 4-way stick: of the ways held, the one that came on last.
static uint8_t way, held_was;
static uint8_t four_way(uint8_t held) {
    const uint8_t now_on = held & (uint8_t)~held_was;
    held_was = held;
    if (now_on) {
        for (int b = 0; b < 4; b++)
            if (now_on >> b & 1) way = (uint8_t)(1u << b);
    } else if (!(held & way)) {
        way = 0;
        for (int b = 0; b < 4; b++)
            if (held >> b & 1) {
                way = (uint8_t)(1u << b);
                break;
            }
    }
    return held ? way : 0;
}

// *page: the settings page's keys (lib/dips): keypad 3 on either
// controller or a pad's Home, the stick, and a fire button or a pad's face
// button (the game has none of its own)
static void controls(uint8_t *p1, uint8_t *p2, unsigned *page) {
    uint8_t joy, fire, lines, joy2, fire2, lines2;
    cvf_input(&joy, &fire, &lines);
    cvf_input2(&joy2, &fire2, &lines2);
    const int key = cvin_decode_key(lines), key2 = cvin_decode_key(lines2);
    uint32_t dirs = 0, buttons = 0;
    gamepad_t p;
    for (int n = 0; n < 2; n++)
        if (cvusb_pad(n, &p)) {
            dirs |= cvusb_pad_dirs(&p);
            if (n == 0) buttons = p.buttons;
        }
    const uint8_t pressed = (uint8_t)~(joy & joy2);   // the console's: up 1, right 2, down 4, left 8, low = pressed
    uint8_t held = 0;
    if ((pressed & 1) || (dirs & GP_UP)) held |= JR_P1_UP;
    if ((pressed & 8) || (dirs & GP_LEFT)) held |= JR_P1_LEFT;
    if ((pressed & 2) || (dirs & GP_RIGHT)) held |= JR_P1_RIGHT;
    if ((pressed & 4) || (dirs & GP_DOWN)) held |= JR_P1_DOWN;
    const bool coin_key = key == CVIN_STAR || key == CVIN_HASH || (buttons & GP_MINUS);
    const bool start1 = key == 1 || (buttons & GP_PLUS);
    const bool start2 = key == 2;
#ifndef JRPIC_WHOLE
    // 0: the other way of jumping to another view (between jumps)
    static bool zero_done;
    if (key != 0) zero_done = false;
    else if (!zero_done) zero_done = jrpic_set_style(jrpic_switch_style == JRPIC_WIPE ? JRPIC_BLANK : JRPIC_WIPE);
#endif
    *p1 = (uint8_t)(four_way(held) | (arc_coin(&coin, coin_key) ? JR_P1_COIN : 0));
    *p2 = (uint8_t)((start1 ? JR_P2_START1 : 0) | (start2 ? JR_P2_START2 : 0));
    const bool fire_on = (fire & 3) != 3 || (fire2 & 3) != 3 || (buttons & (GP_SOUTH | GP_EAST | GP_WEST | GP_NORTH));
    *page = dips_keys(held & JR_P1_UP, held & JR_P1_DOWN, held & JR_P1_LEFT, held & JR_P1_RIGHT, fire_on, key, key2,
                      buttons & GP_HOME);
}

// ---- the settings page (lib/dips's dips_frame()) -----------------------------------------
// The board stops while it's up; the lists are plain ones, the page and silence.
static void page_open(void *ctx) {
    (void)ctx;
    dips_arc_open(&jrg_screen);
}

static void page_list(void *ctx) {
    (void)ctx;
    uint8_t psg[10];
    send(dips_arc_list(&dips, &jrg_screen, list, psg, arc_dac_silence(&jrg_dac, psg)));
}

// the page closed (a change is in jrpacman.dip already, written by
// dips_frame()). Changed: the board at power on with the switches.
// Either way the whole picture drawn again over the page (jrpic_forget()),
// the coin and the stick from new, and the late count started again.
static void page_back(void *ctx, bool changed) {
    (void)ctx;
    if (changed) {
        if (!dips.saved) cvf_note("JRPAC: settings not saved");
        jrg_dsw = dips_port(&dips, 0, jrg_dsw);
        jrg_restart();
    }
    jrpic_forget();
    coin = (arc_coin_t){0};
    way = held_was = 0;
    arc_late_start(&late, cvf_frames(), cvf_waiting());
}

static const dips_calls_t page_calls = {page_open, page_list, page_back};

int main(void) {
    static const cvf_config_t cfg = {gbkernel_bin, GBKERNEL_BIN_LEN, handoff_bin, HANDOFF_BIN_LEN};
    cvf_start(&cfg);
    cvd_start();
    jrg_screen_init();
    cvf_note("JRPAC");
    cvusb_start();
    if (!cvsd_card_in() || !cvsd_init() || fs_mount(&fs, cvsd_read) != FS_OK)
        stop("NO CARD", "", "", "PUT MAME'S JRPACMAN.ZIP", "IN /ARCADE ON THE CARD", "JRPAC: no card");
    uint32_t room;                      // 2e, then a zip's 8 KB ROM packed and unpacked, in the scaled maze's room
    uint8_t *scratch = jrpic_scratch(&room);
    jrg_roms_place(scratch);
    bool menu;
    const uint32_t found = arc_roms_need(&fs, 0, CVPLUGIN_NEED0, "/JRPACMAN", "/JRPACMAN.ZIP", jrg_roms, JRG_NROMS,
                                         scratch + JRG_SCRATCH_ROM, room - JRG_SCRATCH_ROM, tick, &menu);
    if (found != ARC_ROMS_ALL(JRG_NROMS)) {
        const char *first;
        const int missing = arc_roms_missing(jrg_roms, JRG_NROMS, found, &first);
        static char line[40], note[40];
        snprintf(line, sizeof line, "%d OF %d FILES MISSING, FIRST", missing, JRG_NROMS);
        snprintf(note, sizeof note, "JRPAC: %d of %d ROMs missing", missing, JRG_NROMS);
        if (menu) {                     // the set the menu gave: it asks for another next time
            cvsd_need_bad(0);
            stop("THAT ISN'T JR. PAC-MAN'S SET", line, first, "PICK IT AGAIN NEXT TIME", "", note);
        }
        stop("THE GAME ISN'T ON THE CARD", line, first, "PUT MAME'S JRPACMAN.ZIP", "IN /ARCADE ON THE CARD", note);
    }
    // the switches: MAME's, or jrpacman.dip's next to the set (the list's
    // room is free for a sector); the card kept mounted for the page's saving
    dips_init(&dips, &jrpacman_dips);
    folder = dips_folder(&fs, "/JRPACMAN", folder_buf);
    if (dips_load(&dips, &fs, folder, list)) jrg_dsw = dips_port(&dips, 0, jrg_dsw);
    fs_set_writer(&fs, cvsd_write);
    jrg_start();
    arc_late_start(&late, cvf_frames(), cvf_waiting());
    uint32_t pics = 0, t_note = time_us_32(), slowest = 0;
    for (;;) {
        cvusb_task();
        uint8_t p1, p2;
        unsigned page;
        controls(&p1, &p2, &page);
        if (dips_frame(&dips, page, &fs, folder, list, &page_calls, NULL)) {
            const uint32_t t0 = time_us_32();
            const size_t n = jrg_list(list, p1, p2);
            const uint32_t took = time_us_32() - t0;
            if (took > slowest) slowest = took;
            send(n);
        }
#ifdef JR_TRACE
        // (the Mac only, for test/strips.sh: each list's time, and the jumps begun and done)
        fprintf(stderr, "jr: %u ms %u %u\n", (unsigned)(time_us_32() / 1000), (unsigned)jrpic_stats.started,
                (unsigned)jrpic_stats.switches);
#endif
        if (time_us_32() - t_note >= 1000000) {
            // "JRPAC 60/s 0L 8.7ms s0 h1": pictures a second, lists run again
            // since the start, the slowest list this second, the bus loop's
            // refusals (and with the views, " v3": the jumps so far)
            static char note[48];
            uint32_t unsel, early, unhdr;
            cvf_bus_counts(&unsel, &early, &unhdr);
            const unsigned lt = (unsigned)arc_late(&late, cvf_frames(), cvf_waiting());
#ifdef JRPIC_WHOLE
            int len = snprintf(note, sizeof note, "JRPAC %u/s %uL %u.%ums s%u h%u", (unsigned)(jrg_run.pictures - pics), lt,
                               (unsigned)(slowest / 1000), (unsigned)(slowest / 100 % 10), (unsigned)unsel, (unsigned)unhdr);
#else
            int len = snprintf(note, sizeof note, "JRPAC %u/s %uL %u.%ums s%u h%u v%u", (unsigned)(jrg_run.pictures - pics), lt,
                               (unsigned)(slowest / 1000), (unsigned)(slowest / 100 % 10), (unsigned)unsel, (unsigned)unhdr,
                               (unsigned)jrpic_stats.switches);
#endif
            if (jr.wd_fired && len > 0 && len < (int)sizeof note)
                snprintf(note + len, sizeof note - (size_t)len, " WD%u", (unsigned)jr.wd_fired);
            cvf_note(note);
            pics = jrg_run.pictures;
            slowest = 0;
            t_note += 1000000;
        }
    }
}

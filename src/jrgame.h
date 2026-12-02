// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// jrgame.h -- the game a list at a time: the board run for the list's
// time, its picture and characters, and its sound as the list's samples.
// The plugin (main.c) and the bench (test/bench.c) run the same code.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "arcade/arcdac.h"
#include "arcade/arcroms.h"
#include "arcade/arcrun.h"
#include "arcade/arcscreen.h"

extern arc_screen_t jrg_screen;
extern arc_dac_t jrg_dac;
extern arc_run_t jrg_run;
extern uint32_t jrg_dropped;            // characters' main sprites left out for want of room on their lines

// The set's ROMs (MAME's names, sizes and CRC-32s) and where they go.
// jrg_roms_place points the sprites' ROM at scratch's start, so the
// loader's buffer is scratch + JRG_SCRATCH_ROM on.
#define JRG_NROMS 11
#define JRG_SCRATCH_ROM 0x2000
extern arc_rom_t jrg_roms[JRG_NROMS];
void jrg_roms_place(uint8_t *scratch);

// Before the first list: the screen's tables (call first, for messages)
void jrg_screen_init(void);
// once the ROMs are in: decode them and power the board on
void jrg_start(void);
// the board's DIP switches as MAME's DSW1 port reads them (MAME's
// defaults, 0xc9, until the plugin sets them), for jrg_start and jrg_restart
extern uint8_t jrg_dsw;
// the board at power on again, with jrg_dsw (the settings page's change):
// the sound, the lists' count and the picture from new, the ROMs as
// jrg_start decoded them
void jrg_restart(void);
// One list into out (CVF_LIST_MAX of room): the inputs as the board's
// ports have them pressed (jr_inputs). Returns its length.
size_t jrg_list(uint8_t *out, uint8_t p1, uint8_t p2);

// for the tests on the Mac: called at each of the board's VBLANKs, after
// jr.frames counts it (NULL on the cart)
extern void (*jrg_frame_hook)(void);
// for the tests: the list's samples, as they went to the DAC's levels
extern int16_t jrg_samples[];

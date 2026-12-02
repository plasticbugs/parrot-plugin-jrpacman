// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// jrpic.h -- Jr. Pac-Man's picture on the console.
//
// The arcade shows a window 224 pixels wide (28 tiles) of a maze 432 wide
// (54 tiles), and scrolls it sideways to follow Jr. Here the console shows
// the whole maze at once at half size (jrwhole.c, 0.1.2 on): nothing
// scrolls. Built with JRPIC_WHOLE=2, the maze is the screen's width
// instead (jrwhole.c too), and with JRPIC_VIEWS, 0.1.1's three fixed views
// (jrpic.c):
//
// JRPIC_VIEWS: one of three fixed views of the maze (its left, middle and
// right 224 pixels), at 3/4 of the size both ways (168 x 192 at x 48),
// and a jump to another view when Jr. comes near the shown one's edge.
// Between jumps the maze stays still. The maze is kept scaled in a copy of
// its own (all 54 tiles, at 324 x 192), so a view is that copy seen from
// its column. The status rows (the scores, lives, level and credits) go
// into the side margins at the arcade's own size, in cells. The characters
// are the console's own sprites over the bitmap: each one scaled to 12 x
// 12, its main colour one sprite and its second colour another, at most 4
// on a line, always placed against a view the console shows whole.
#pragma once

#if !defined(JRPIC_VIEWS) && !defined(JRPIC_WHOLE)
#define JRPIC_WHOLE 1                   // the whole maze at half size: the plugin's own picture
#endif
#include <stdbool.h>
#include <stdint.h>

#include "arcade/arcscreen.h"
#include "jr.h"
#include "jractors.h"

#define JRPIC_X     48                  // the window's left edge on the console
#define JRPIC_W     168                 // its width

// the colours (once the palette is decoded): TMS9918 colours for the 32 of the arcade's
void jrpic_init(void);
extern uint8_t jrpic_tms[32];

// The bitmap from a VBLANK's state: the maze's window and the margins.
// Returns false if the scaled maze isn't all up to date yet (a whole new
// maze is scaled over several calls, at most `rows` tile rows a call):
// call again with the next picture.
bool jrpic_draw(arc_screen_t *s, const jr_video_t *v, int rows);

// The characters as the console's sprites, from the sprites' state (the
// newest VBLANK's), placed against the view the console shows whole (none
// while a jump is on its way). act: the game's actors at the VBLANK before
// v's (jractors.h), for the ones the arcade's window leaves out (the whole
// maze only; NULL: none). vram is the tiles' state for the tiles in
// front of the sprites (the intro's bridge and house). Returns how many
// went into out (ARC_SPR_MAX at most); dropped counts the characters' main
// sprites that didn't fit on their lines.
int jrpic_sprites(const jr_video_t *v, const jr_actors_t *act, const uint8_t *vram, arc_sprite_t *out,
                  uint32_t *dropped);

// How a jump to another view looks. JRPIC_BLANK: the console's screen goes
// off, the whole view is sent, and the screen comes back on with it.
// JRPIC_WIPE: the new view is sent from the top down over the old one,
// with the characters hidden until it has all arrived.
enum { JRPIC_BLANK, JRPIC_WIPE };
extern int jrpic_switch_style;
// the other way, from the next jump on; false while a jump is on its way (try again)
bool jrpic_set_style(int style);

// the jumps so far: begun, done, and the lists the done ones took (all of them, and the longest)
typedef struct {
    uint32_t started, switches, lists, longest;
} jrpic_stats_t;
extern jrpic_stats_t jrpic_stats;

// JRPIC_BLANK: should the console's screen be off (R1 bit 6 clear) now?
bool jrpic_blank(void);
// after a list that turned the screen off (true) or on again (false)
void jrpic_blank_sent(arc_screen_t *s, bool off);

// After each list: the bands of 8 lines (bit b for lines 8b to 8b + 7)
// still to be sent, so a jump knows when its view has all arrived.
void jrpic_sent(arc_screen_t *s, uint32_t pending);

// for the tests: finish a jump on its way at once
void jrpic_settle(arc_screen_t *s);

// for the tests: forget what the bitmap and the scaled maze have, so the
// next jrpic_draw scales and draws everything again
void jrpic_forget(void);

// the scaled maze's room, free until the first jrpic_draw: the ROM loader's scratch
uint8_t *jrpic_scratch(uint32_t *size);

// the view the console shows or is jumping to: its first column at the
// arcade's size (0, 104 or 208)
int jrpic_window(void);

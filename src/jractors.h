// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// jractors.h -- where Jr. Pac-Man's characters are on the whole maze, from
// the game's own RAM, for the ones the arcade's window doesn't show.
//
// The arcade's sprites are placed on its 224-pixel window, each with an
// 8-bit x. The game keeps its actors' x the same way (4D01, 4D03, 4D05,
// 4D07 the ghosts, 4D09 Jr., 4DD3 the fruit, each after its y), moves them
// all when the window scrolls, and keeps a ninth bit for the ghosts and
// the fruit (4927, 4929, 492B, 492D, 492F, each with the quarter of 256 its
// x was last in the byte after): set while the actor is 256 pixels away,
// and then the interrupt gives its sprite colour 0. Those are the ghosts
// the arcade leaves out. Its own sprite table (4C02-4C1D: the codes and
// colours, then the places) is what the next VBLANK's interrupt copies to
// the sprites, with two swaps: the ghost being eaten trades with slot 2,
// and while the ghosts are blue slot 1 trades with Jr.'s slot 5.
//
// So the table taken at one VBLANK, with its ninth bits, is the next
// VBLANK's sprites with nothing hidden: slot for slot the same code,
// colour and place as the sprites the arcade shows (test/actors.c checks
// every frame), and a place on the whole maze for the ones it doesn't.
// Read from the game (MAME's disassembly of its code at 0095-018C, 1490,
// 9B3F, 9C29), not from MAME's driver: the board doesn't know about it.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t tbl[28];                    // 4C02-4C1D: slots 1-6's code and colour, then their x + 6 (7 from slot 3 on) and 8 - y
    uint8_t far[10];                    // 4927-4930: the ghosts' and the fruit's ninth bit, each with its last quarter
    uint8_t eaten, which, blue;         // 4DD1 (1: a ghost is being eaten), 4DA4 (which, 1-4), 4DA6 (the ghosts are blue)
    bool kept;                          // the maze is on, and the game keeps the ninth bits: in play, or the attract's demo
} jr_actors_t;

// the game's actors as they are now (ram: 4000-4FFF)
void jra_take(jr_actors_t *a, const uint8_t *ram);

typedef struct {
    int16_t mx, my;                     // its 16 x 16 box's top left on the maze (432 x 256), as the hardware's would be
    uint8_t code, colour;               // the sprite's two bytes (the code with its flips in bits 0-1, then the colour)
    uint8_t who;                        // 0-3 the ghosts, 4 Jr., 5 the fruit
    bool on;                            // the game has it on the maze: a colour, a place, the ninth bits kept
} jra_place_t;

// The sprites the interrupt makes from a, with nothing hidden: slots 1-6
// (0 and 7 never on). scroll: the window's (5080) at the VBLANK after a.
void jra_places(const jr_actors_t *a, uint8_t scroll, jra_place_t p[8]);

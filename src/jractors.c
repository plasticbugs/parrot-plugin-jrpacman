// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// jractors.c -- the game's actors on the whole maze (jractors.h).
#include "jractors.h"

#include <string.h>

void jra_take(jr_actors_t *a, const uint8_t *ram) {
    memcpy(a->tbl, ram + 0xc02, sizeof a->tbl);
    memcpy(a->far, ram + 0x927, sizeof a->far);
    a->eaten = ram[0xdd1];
    a->which = ram[0xda4];
    a->blue = ram[0xda6];
    // The interrupt keeps the ninth bits (9C29) while 4E04 is 3 or 4F00 is
    // 1. Here only on the maze: 4E00 3 (a game) or 1 (the attract's demo),
    // with 4E04 3 (playing), or 0 and 4F00 1 (the demo until Jr. is first
    // caught). Not in the intermissions (4E04 32, 4F00 1): their characters
    // walk off the window's edge and are gone, as in the arcade. (At power
    // on the RAM test's patterns are in all of them.)
    const uint8_t mode = ram[0xe00], sub = ram[0xe04];
    a->kept = (mode == 1 || mode == 3) && (sub == 3 || (sub == 0 && ram[0xf00] == 1));
}

// 9E63: does x going from one quarter of 256 to another (the old one's
// times 4 plus the new one) cross 0 and flip the ninth bit?
static const uint8_t crossed[16] = {0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0};

static inline uint8_t rl2(uint8_t v) { return (uint8_t)(v << 2 | v >> 6); }

// slot k's x on the sprites is the actor's x + 6, or + 7 from slot 3 on
static inline uint8_t slot_add(int k) { return k >= 3 ? 7 : 6; }

static void trade(uint8_t *u, uint8_t *far, uint8_t *who, int i, int j) {
    for (int o = 0; o < 2; o++) {
        uint8_t t = u[2 * i + o];
        u[2 * i + o] = u[2 * j + o];
        u[2 * j + o] = t;
        t = u[16 + 2 * i + o];
        u[16 + 2 * i + o] = u[16 + 2 * j + o];
        u[16 + 2 * j + o] = t;
    }
    uint8_t t = far[i];
    far[i] = far[j];
    far[j] = t;
    t = who[i];
    who[i] = who[j];
    who[j] = t;
}

void jra_places(const jr_actors_t *a, uint8_t scroll, jra_place_t p[8]) {
    uint8_t u[32] = {0};                // 4C20-4C3F as the interrupt makes it: slot k's code and colour at 2k, its place at 16 + 2k
    uint8_t far[8] = {0}, who[8] = {0};
    memcpy(u + 2, a->tbl, sizeof a->tbl);
    for (int k = 1; k <= 6; k++) {
        who[k] = (uint8_t)(k - 1);
        if (k == 5) continue;           // Jr.: the window follows him
        // the ninth bit as the interrupt would make it for this x (its
        // last quarter is from the x before)
        const int f = k == 6 ? 8 : 2 * (k - 1);
        const uint8_t x = (uint8_t)(u[16 + 2 * k] - slot_add(k));
        far[k] = (uint8_t)((a->far[f] & 1) ^ crossed[(a->far[f + 1] & 3) << 2 | x >> 6]);
    }
    for (int k = 1; k <= 6; k++) u[2 * k] = rl2(u[2 * k]);   // the flips from bits 6-7 to 0-1
    if (a->eaten == 1 && a->which >= 1 && a->which <= 4) {  // 0114 and 9800: the ghost being eaten in slot 2
        const int j = a->which, h = j >= 3 ? 1 : 0;
        trade(u, far, who, 2, j);
        u[16 + 2 * j] = (uint8_t)(u[16 + 2 * j] + h);
        u[16 + 4] = (uint8_t)(u[16 + 4] - h);
    }
    if (a->blue) {                      // 0153 and 9820: Jr. in slot 1 while the ghosts are blue
        trade(u, far, who, 1, 5);
        u[16 + 10] = (uint8_t)(u[16 + 10] + 1);
        u[16 + 2] = (uint8_t)(u[16 + 2] - 1);
    }
    int w = 208 - scroll;               // the window's left on the maze
    w = w < 0 ? 0 : w > 208 ? 208 : w;
    memset(p, 0, 8 * sizeof *p);
    for (int k = 1; k <= 6; k++) {
        jra_place_t *q = &p[k];
        // the hardware's place (jrwhole.c): X0 = 208 - (x + add - 31 + (k <= 2)) = 232 - x on the
        // window, and the window at w; here x has its ninth bit, and the
        // maze is less than 512 wide
        const int x = (uint8_t)(u[16 + 2 * k] - slot_add(k)) + 256 * far[k];
        const int mx = ((w + 232 - x + 40) & 511) - 40;
        int sx = 272 - u[17 + 2 * k];
        if (sx > 256 && sx - 256 + 15 >= 16) sx -= 256;
        q->mx = (int16_t)mx;
        q->my = (int16_t)(sx - 16);
        q->code = u[2 * k];
        q->colour = u[2 * k + 1];
        q->who = who[k];
        // a colour, and a box that starts on the maze's rows (a hidden
        // actor's place is 0, 0: above them)
        q->on = a->kept && (q->colour & 0x1f) && q->my >= 0 && q->my <= 240;
    }
}

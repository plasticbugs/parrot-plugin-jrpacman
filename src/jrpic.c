// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// jrpic.c -- Jr. Pac-Man's picture on the console as 0.1.1 had it, three
// fixed views, built with JRPIC_VIEWS (jrpic.h). The plugin's own build has
// the whole maze (jrwhole.c).
#include "jrpic.h"
#ifndef JRPIC_WHOLE

#include <stdlib.h>
#include <string.h>

#include "cvscale.h"
#include "jrgfx.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define PIC_HOT __attribute__((section(".time_critical.jrpic")))
#else
#define PIC_HOT
#endif

uint8_t jrpic_tms[32];

static int16_t band_s[24];              // the first scaled column each band of 8 lines is drawn with (-1: none yet)

// ---- the colours --------------------------------------------------------------------------------
void jrpic_init(void) {
    memset(band_s, 0xff, sizeof band_s);
    for (int i = 0; i < 32; i++) jrpic_tms[i] = jr_rgb[i] ? arc_nearest(jr_rgb[i], 0) : ARC_BLACK;
    jrpic_tms[7] = 10;                  // orange (Clyde, the maze's edges): dark yellow, as in the cart's other Pac-Man games
    jrpic_tms[22] = 10;                 // the darker orange
    jrpic_tms[3] = jrpic_tms[30] = 13;  // pink (Pinky): magenta
    jrpic_tms[11] = 4;                  // the maze's blue: dark blue
    jrpic_tms[28] = 4;
    jrpic_tms[26] = 14;                 // the clouds' dark grey: grey (the nearest is dark red)
}

// the colour of pen p (1-3) of attr as the scaled maze keeps it: 0 for black
static inline uint8_t pen_tms(unsigned attr, unsigned p) {
    const uint8_t c = jrpic_tms[jr_colour(attr, p)];
    return p && c != ARC_BLACK ? c : 0;
}

// ---- the scaled maze ------------------------------------------------------------------------------
// The playfield's 32 tile rows (2-33) by the maze's 54 tile columns: 256 x
// 432 pixels as shown, kept at 3/4 (192 x 324), two pixels a byte, the
// left one high. 0 is black.
#define MAZE_W 432
#define SC_W   324
#define SC_H   192
static uint8_t sc[SC_H + 1][SC_W / 2];   // (a line more: the window's last run reads a few bytes past its line)
static arc_black_t bw;                  // the window's runs drawn black (arcscreen.h)
static uint8_t made_vram[0x800];        // the tiles the scaled maze is being brought to
static uint8_t made_banks = 0xff;       // with these banks (0xff: none yet)
static uint32_t row_dirty;              // tile rows 2-33 (bit ty - 2) with tiles to scale again
static uint8_t row_lo[32], row_hi[32];  // their tile columns, first and last
static uint32_t line_changed[SC_H / 32];   // scaled lines changed since the bitmap was drawn
static int shown_s = -1;                // the view the console shows whole: its first scaled column (-1: none)
static uint8_t lines[4][MAZE_W];        // a group of 4 lines' pens, to scale
static uint8_t out3[3][SC_W];

uint8_t *jrpic_scratch(uint32_t *size) {
    *size = sizeof sc;
    return &sc[0][0];
}

static inline void mark(int row, int tx) {
    if (!(row_dirty >> row & 1)) {
        row_dirty |= 1u << row;
        row_lo[row] = row_hi[row] = (uint8_t)tx;
    } else {
        if (tx < row_lo[row]) row_lo[row] = (uint8_t)tx;
        if (tx > row_hi[row]) row_hi[row] = (uint8_t)tx;
    }
}

// the tiles that changed since the last picture
static PIC_HOT void find_changes(const jr_video_t *v) {
    const uint8_t banks = v->latch2 & (JR_CHARBANK | JR_CTBANK | JR_PALBANK);
    if (banks != made_banks) {
        made_banks = banks;
        memcpy(made_vram, v->vram, sizeof made_vram);
        row_dirty = 0xffffffffu;
        memset(row_lo, 0, sizeof row_lo);
        memset(row_hi, 53, sizeof row_hi);
        return;
    }
    // a row's colour: vram[0-31], tile rows 2-33
    for (int i = 0; i < 32; i++)
        if ((v->vram[i] ^ made_vram[i]) & 0x1f) {
            made_vram[i] = v->vram[i];
            row_dirty |= 1u << i;
            row_lo[i] = 0;
            row_hi[i] = 53;
        }
    // the tiles: 32 bytes a column of the maze, from vram 0x40 (tile column 53) to 0x6ff (column 0)
    for (int rp = 2; rp < 56; rp++) {
        uint32_t d = 0;
        for (int k = 0; k < 32; k += 4) {
            uint32_t a, b;
            memcpy(&a, v->vram + rp * 32 + k, 4);
            memcpy(&b, made_vram + rp * 32 + k, 4);
            d |= a ^ b;
        }
        if (!d) continue;
        const int tx = 55 - rp;
        for (int i = 0; i < 32; i++)
            if (v->vram[rp * 32 + i] != made_vram[rp * 32 + i]) {
                made_vram[rp * 32 + i] = v->vram[rp * 32 + i];
                mark(i, tx);
            }
    }
}

// scale tile row ty's tile columns lo-hi again (and a group either side)
static PIC_HOT void scale_row(const jr_video_t *v, int row, int lo, int hi) {
    const unsigned cb = v->latch2 & JR_CHARBANK ? 0x100u : 0u;
    const unsigned banks = (v->latch2 & JR_CTBANK ? 0x20u : 0u) | (v->latch2 & JR_PALBANK ? 0x40u : 0u);
    const unsigned attr = (made_vram[row] & 0x1fu) | banks;
    const uint8_t pc[4] = {0, pen_tms(attr, 1), pen_tms(attr, 2), pen_tms(attr, 3)};
    int cx0 = lo * 8 - 4, cx1 = hi * 8 + 12;
    if (cx0 < 0) cx0 = 0;
    if (cx1 > MAZE_W) cx1 = MAZE_W;
    const int t0 = (cx0 - 4 < 0 ? 0 : cx0 - 4) >> 3, t1 = (cx1 + 4 > MAZE_W ? MAZE_W : cx1 + 4) - 1;
    for (int g = 0; g < 2; g++) {
        for (int l = 0; l < 4; l++) {
            const int dy = g * 4 + l;
            for (int tx = t0; tx <= t1 >> 3; tx++) {
                const unsigned code = made_vram[row + ((55 - tx) << 5)] | cb;
                const unsigned bits = jr_tile_rows[code][dy];
                uint8_t *o = &lines[l][tx * 8];
                for (int i = 0; i < 8; i++) o[i] = pc[(bits >> (14 - 2 * i)) & 3];
            }
        }
        cvscale34(&lines[0][0], MAZE_W, MAZE_W, 4, cx0, cx1, &out3[0][0], SC_W);
        const int s0 = cx0 * 3 / 4, s1 = cx1 * 3 / 4;
        for (int k = 0; k < 3; k++) {
            const int y = row * 6 + g * 3 + k;
            uint8_t *d = sc[y];
            for (int x = s0; x < s1; x++) {
                const uint8_t c = out3[k][x] & 15;
                d[x >> 1] = (uint8_t)(x & 1 ? (d[x >> 1] & 0xf0) | c : (d[x >> 1] & 0x0f) | c << 4);
            }
            line_changed[y >> 5] |= 1u << (y & 31);
        }
    }
}

// ---- the margins ----------------------------------------------------------------------------------
// The status rows' tiles go into a grid of 8x8 places: 6 columns on the
// left (x 0-47) and 5 on the right (x 216-255), 24 rows. A cell is a run
// of a status row's tiles (row 0, 1, 34 or 35 as the arcade shows them,
// its columns 0-27) and the place its first tile goes.
typedef struct {
    uint8_t r, c0, n, gx, gy;
} cell_t;
static const cell_t cells_top[] = {
    {0, 3, 3, 1, 1},   {1, 1, 6, 0, 2},   // 1UP and its score
    {0, 9, 4, 1, 4},   {0, 14, 5, 1, 5}, {1, 11, 6, 0, 6},   // HIGH SCORE and the high score
    {0, 22, 3, 1, 8},  {1, 20, 6, 0, 9},  // 2UP and its score
};
static const cell_t cells_bottom[] = {
    // Jr.'s lives, or CREDIT and the count
    {34, 2, 6, 0, 20},  {35, 2, 6, 0, 21}, {34, 8, 6, 0, 22},  {35, 8, 6, 0, 23},
    // the levels' prizes, from the first (columns 24-25) up
    {34, 22, 2, 6, 22}, {35, 22, 2, 6, 23}, {34, 24, 2, 8, 22}, {35, 24, 2, 8, 23},
    {34, 18, 2, 6, 20}, {35, 18, 2, 6, 21}, {34, 20, 2, 8, 20}, {35, 20, 2, 8, 21},
    {34, 14, 2, 6, 18}, {35, 14, 2, 6, 19}, {34, 16, 2, 8, 18}, {35, 16, 2, 8, 19},
};
static const cell_t cells_logo[] = {   // the title's JR PACMAN, as JR / PAC / MAN on the left
    {34, 5, 4, 1, 16}, {35, 5, 4, 1, 17}, {34, 11, 6, 0, 18}, {35, 11, 6, 0, 19}, {34, 17, 6, 0, 20}, {35, 17, 6, 0, 21},
};
#define GX 11
#define GY 24
static uint32_t grid_want[GY][GX], grid_drawn[GY][GX];   // code << 8 | attr, bit 31 set; 0 is empty
static bool grid_known;

// a status row's tile: R 0, 1, 34 or 35, C 0-27 as shown
static uint32_t status_tile(const jr_video_t *v, int R, int C) {
    const int rp = 29 - C, cp = R - 2;
    const int idx = rp + ((((unsigned)cp & 3u) | 0x38) << 5);
    const unsigned code = v->vram[idx] | (v->latch2 & JR_CHARBANK ? 0x100u : 0u);
    const unsigned attr = (v->vram[idx + 0x80] & 0x1fu) | (v->latch2 & JR_CTBANK ? 0x20u : 0u) | (v->latch2 & JR_PALBANK ? 0x40u : 0u);
    return 0x80000000u | code << 8 | attr;
}

static void put_cells(const jr_video_t *v, const cell_t *c, int n) {
    for (int i = 0; i < n; i++)
        for (int k = 0; k < c[i].n; k++) grid_want[c[i].gy][c[i].gx + k] = status_tile(v, c[i].r, c[i].c0 + k);
}

static void draw_margins(arc_screen_t *s, const jr_video_t *v) {
    memset(grid_want, 0, sizeof grid_want);
    put_cells(v, cells_top, (int)(sizeof cells_top / sizeof cells_top[0]));
    const bool logo = (status_tile(v, 34, 11) >> 8 & 0xff) == 0xa0 && (status_tile(v, 34, 12) >> 8 & 0xff) == 0xa1;
    if (logo) put_cells(v, cells_logo, (int)(sizeof cells_logo / sizeof cells_logo[0]));
    else put_cells(v, cells_bottom, (int)(sizeof cells_bottom / sizeof cells_bottom[0]));
    for (int gy = 0; gy < GY; gy++) {
        bool band = false;
        for (int gx = 0; gx < GX; gx++) {
            const uint32_t w = grid_want[gy][gx];
            if (grid_known && w == grid_drawn[gy][gx]) continue;
            grid_drawn[gy][gx] = w;
            const unsigned col = gx < 6 ? (unsigned)gx : 27u + (unsigned)(gx - 6);
            const unsigned code = w >> 8 & 0x1ff, attr = w & 0xff;
            uint8_t pc[4] = {ARC_BLACK, ARC_BLACK, ARC_BLACK, ARC_BLACK};
            for (unsigned p = 1; p < 4 && w; p++) pc[p] = jrpic_tms[jr_colour(attr, p)];
            for (unsigned r = 0; r < 8; r++) {
                uint8_t c[8];
                const unsigned bits = w ? jr_tile_rows[code][r] : 0;
                for (int i = 0; i < 8; i++) c[i] = pc[(bits >> (14 - 2 * i)) & 3];
                arc_screen_span(s, (unsigned)gy * 256 + col * 8 + r, c);
            }
            band = true;
        }
        if (band) arc_screen_band(s, (unsigned)gy);
    }
    grid_known = true;
}

// ---- the views ------------------------------------------------------------------------------------
// The window doesn't follow the arcade's scroll: it stays on one of three
// views of the maze (left, middle, right: the arcade's columns 0-223,
// 104-327 and 208-431) and jumps to another when Jr. comes within
// VIEW_MARGIN of the shown view's edge, to the one whose middle is nearest
// him. That puts him 80 pixels or more from the new view's edges, so he
// never jumps straight back: he has to go 40 pixels back the way he came
// first. When he appears after 8 pictures or more without him (a new life
// or level), the view is the one he's in at once. With no Jr. on the
// screen (the intro, the intermissions) the middle of the arcade's own
// window stands for him.
#define VIEWS       3
#define VIEW_MARGIN 40
static const int view_w[VIEWS] = {0, 104, 208};
#define VIEW_S(i) (view_w[i] * 3 / 4)   // its first scaled column

#ifdef JRPIC_STYLE
int jrpic_switch_style = JRPIC_STYLE;   // (test/strips.sh: the other one)
#else
int jrpic_switch_style = JRPIC_WIPE;
#endif
jrpic_stats_t jrpic_stats;

static int view = -1;                   // the view wanted (-1: none yet)
static enum {
    SW_NONE,
    SW_FILL,                            // the first view, being sent
    SW_BLANKING,                        // JRPIC_BLANK: waiting for the list that turns the screen off
    SW_DRAWING,                         // the screen is off; the new view is being sent
    SW_PLACING,                         // it's all there: the characters on it, the screen still off
    SW_UNBLANKING,                      // it's all there: waiting for the list that turns the screen on
    SW_WIPE,                            // JRPIC_WIPE: the new view being sent from the top down
} sw;
static int wipe_band;                   // the wipe: the bands above it have the new view
static uint32_t sw_bands;               // the bands drawn with the new view that may not all be on the console yet
static uint32_t sw_lists;               // lists since the switch began
static bool settling;                   // jrpic_settle: everything sent at once

static inline int window_of(const jr_video_t *v) {
    const int w = 208 - v->scroll;
    return w < 0 ? 0 : w > 208 ? 208 : w;
}
int jrpic_window(void) { return view < 0 ? 0 : view_w[view]; }

// Jr.'s middle in the maze (0-431) if he's on the screen: sprite 5 in his colours
static bool jr_place(const jr_video_t *v, int *x) {
    const int sx = 272 - v->spr2[11], sy = v->spr2[10] - 31;
    const int X0 = 208 - sy;            // his left as the arcade shows it
    if ((v->spr[11] & 0x1f) != 9 || X0 + 15 < 0 || X0 > 223 || sx + 15 < 16 || sx > 271) return false;
    *x = window_of(v) + X0 + 8;
    return true;
}

static int best_view(int x) {
    int b = 0;
    for (int i = 1; i < VIEWS; i++)
        if (abs(x - (view_w[i] + 112)) < abs(x - (view_w[b] + 112))) b = i;
    return b;
}

static int choose_view(const jr_video_t *v) {
    static int unseen = 1000;           // pictures since Jr. was last on the screen
    int x;
    const bool seen = jr_place(v, &x);
    if (!seen) x = window_of(v) + 112;
    const bool appeared = seen && unseen >= 8;
    unseen = seen ? 0 : unseen < 1000 ? unseen + 1 : unseen;
    if (view < 0 || appeared) return best_view(x);
    const int L = view_w[view];
    if ((x < L + VIEW_MARGIN && L > 0) || (x > L + 224 - VIEW_MARGIN && L < 208)) return best_view(x);
    return view;
}

// ---- the bitmap -----------------------------------------------------------------------------------
// 8 pixels of the scaled maze (a nibble each, the left one high; 0 black)
// as TMS9918 colours, two at most: the console shows two in a run. With
// more, black and the most used other colour stay and the rest go black,
// so a dot beside a wall loses a pixel instead of turning the wall's blue,
// and a wall's edge beside a dot goes.
static inline void two_colours(uint32_t px, uint8_t c[8]) {
    unsigned a = px >> 28, b = 16;
    bool more = false;
    for (int i = 0; i < 8; i++) {
        const unsigned n = px >> (28 - 4 * i) & 15;
        c[i] = (uint8_t)n;
        if (n == a) continue;
        if (b == 16) b = n;
        else if (n != b) more = true;
    }
    if (more) {
        uint8_t cnt[16] = {0};
        for (int i = 0; i < 8; i++) cnt[c[i]]++;
        unsigned keep = 0;
        for (unsigned k = 1; k < 16; k++)
            if (cnt[k] > cnt[keep] || (!keep && cnt[k])) keep = k;
        if (cnt[0])
            for (int i = 0; i < 8; i++)
                if (c[i] != keep) c[i] = 0;
        // (no black among three or more: arc_screen_span picks the two)
    }
    for (int i = 0; i < 8; i++)
        if (!c[i]) c[i] = ARC_BLACK;
}

// line y of the window, from scaled column sx
static PIC_HOT void draw_line(arc_screen_t *s, int y, int sx) {
    const uint8_t *src = sc[y];
    for (int j = 0; j < JRPIC_W / 8; j++) {
        const int x0 = sx + 8 * j;
        const uint8_t *b = src + (x0 >> 1);   // 8 pixels from 5 bytes: a nibble each, the left one high
        const uint64_t v40 = (uint64_t)b[0] << 32 | (uint32_t)b[1] << 24 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 8 | b[4];
        const uint32_t px = (uint32_t)(v40 >> (x0 & 1 ? 4 : 8));
        const unsigned a = (unsigned)(y >> 3) * 256 + (unsigned)(JRPIC_X / 8 + j) * 8 + (unsigned)(y & 7);
        if (arc_black_skip(&bw, a, px == 0)) continue;
        uint8_t c[8];
        two_colours(px, c);
        arc_screen_span(s, a, c);
    }
}

// band b (lines 8b to 8b + 7) of the window, all of it, from scaled column sx
static void draw_band(arc_screen_t *s, int b, int sx) {
    for (int y = b * 8; y < b * 8 + 8; y++) draw_line(s, y, sx);
    band_s[b] = (int16_t)sx;
    arc_screen_band(s, (unsigned)b);
}

static void switch_done(void) {
    shown_s = VIEW_S(view);
    sw = SW_NONE;
    jrpic_stats.switches++;
    jrpic_stats.lists += sw_lists;
    if (sw_lists > jrpic_stats.longest) jrpic_stats.longest = sw_lists;
}

bool PIC_HOT jrpic_draw(arc_screen_t *s, const jr_video_t *v, int rows) {
    find_changes(v);
    for (int row = 0; row < 32 && row_dirty && rows > 0; row++)
        if (row_dirty >> row & 1) {
            scale_row(v, row, row_lo[row], row_hi[row]);
            row_dirty &= ~(1u << row);
            rows--;
        }
    const int t = choose_view(v);
    if (view < 0) {                     // the first picture: this view, the characters once it's there
        view = t;
        sw = SW_FILL;
        sw_bands = 0xffffff;
        shown_s = -1;
    } else if (t != view && sw == SW_NONE) {
        view = t;
        sw_lists = 0;
        jrpic_stats.started++;
        shown_s = -1;                   // no characters until the new view is all there
        if (jrpic_switch_style == JRPIC_WIPE) {
            sw = SW_WIPE;
            wipe_band = 0;
            sw_bands = 0;
        } else {
            sw = SW_BLANKING;           // (drawn once the console's screen is off: jrpic_blank_sent)
        }
    }
    // the lines that changed, each with its band's view; a band not drawn
    // yet (the first picture, or after jrpic_forget), all of it
    for (int b = 0; b < 24; b++) {
        if (band_s[b] < 0) {
            if (sw == SW_NONE || sw == SW_FILL) draw_band(s, b, VIEW_S(view));
            continue;
        }
        bool any = false;
        for (int y = b * 8; y < b * 8 + 8; y++)
            if (line_changed[y >> 5] >> (y & 31) & 1) {
                draw_line(s, y, band_s[b]);
                any = true;
            }
        if (any) arc_screen_band(s, (unsigned)b);
    }
    memset(line_changed, 0, sizeof line_changed);
    draw_margins(s, v);
    arc_screen_done(s);
    return row_dirty == 0;
}

bool jrpic_set_style(int style) {
    if (sw != SW_NONE) return false;
    jrpic_switch_style = style;
    return true;
}

bool jrpic_blank(void) { return sw == SW_BLANKING || sw == SW_DRAWING || sw == SW_PLACING; }

// has the console all of the characters' sprites as they are now?
static bool sprites_sent(const arc_screen_t *s) {
    const arc_sprites_t *p = s->spr;
    return !p || (!p->pat_dirty && !memcmp(p->want_sat, p->vram_sat, sizeof p->want_sat));
}

void jrpic_blank_sent(arc_screen_t *s, bool off) {
    if (off && sw == SW_BLANKING) {
        for (int b = 0; b < 24; b++) draw_band(s, b, VIEW_S(view));
        sw_bands = 0xffffff;
        sw = SW_DRAWING;
    } else if (!off && sw == SW_UNBLANKING) {
        switch_done();
    }
}

void jrpic_sent(arc_screen_t *s, uint32_t pending) {
    if (sw == SW_NONE) return;
    sw_bands &= pending;                // (a band with nothing left to send has all of the new view)
    if (sw == SW_FILL) {
        if (!sw_bands) {
            shown_s = VIEW_S(view);
            sw = SW_NONE;
        }
        return;
    }
    sw_lists++;
    if (sw == SW_DRAWING && !sw_bands) {
        shown_s = VIEW_S(view);
        sw = SW_PLACING;
    } else if (sw == SW_PLACING && (settling || sprites_sent(s))) {
        sw = SW_UNBLANKING;
    }
    if (sw == SW_WIPE) {
        if (wipe_band == 24 && !sw_bands) {
            switch_done();
            return;
        }
        // once the characters are off the screen, all of it, and the lists
        // send it from the top down
        if (wipe_band < 24 && (settling || sprites_sent(s))) {
            for (int b = 0; b < 24; b++) draw_band(s, b, VIEW_S(view));
            sw_bands = 0xffffff;
            wipe_band = 24;
            s->cursor = 0;
        }
    }
}

void jrpic_settle(arc_screen_t *s) {
    settling = true;
    for (int i = 0; i < 64 && sw != SW_NONE; i++) {
        if (sw == SW_BLANKING) jrpic_blank_sent(s, true);
        else if (sw == SW_UNBLANKING) jrpic_blank_sent(s, false);
        else jrpic_sent(s, 0);
    }
    settling = false;
}

void jrpic_forget(void) {
    made_banks = 0xff;
    memset(band_s, 0xff, sizeof band_s);
    grid_known = false;
    memset(&bw, 0, sizeof bw);
}

// ---- the characters ------------------------------------------------------------------------------
static inline int floor34(int x) { return x >= 0 ? x * 3 / 4 : -((-x * 3 + 3) / 4); }

// is the tile pixel at (X, Y) of the window (Y from the top of the screen) drawn (pen 1-3)?
static bool tile_drawn(const jr_video_t *v, const uint8_t *vram, int w, int X, int Y) {
    if (Y < 16 || Y >= 272 || X < 0 || X >= 224) return false;
    const int mx = w + X, ty = Y >> 3, tx = mx >> 3;
    const unsigned code = vram[(ty - 2) + ((55 - tx) << 5)] | (v->latch2 & JR_CHARBANK ? 0x100u : 0u);
    return jr_tile_px(code, (unsigned)(mx & 7), (unsigned)(Y & 7)) != 0;
}

int jrpic_sprites(const jr_video_t *v, const jr_actors_t *act, const uint8_t *vram, arc_sprite_t *out,
                  uint32_t *dropped) {
    (void)act;                          // (the views draw only the arcade's own sprites)
    static uint8_t rot;
    if (shown_s < 0) return 0;
    const int w = window_of(v);
    const unsigned banks = (v->latch2 & JR_CTBANK ? 0x20u : 0u) | (v->latch2 & JR_PALBANK ? 0x40u : 0u);
    const bool bgpri = v->latch2 & JR_BGPRI;
    arc_sprite_t body[8], detail[8];
    bool has_detail[8] = {false};
    int vis[8], nvis = 0;
    for (int k = 0; k < 8; k++) {
        const int offs = 2 * k;
        int sx = 272 - v->spr2[offs + 1];
        const int sy = v->spr2[offs] - 31 + (k <= 2 ? 1 : 0);
        if (sx > 256 && sx - 256 + 15 >= 16) sx -= 256; // the copy MAME also draws 256 to the left
        if (sx + 15 < 16 || sx > 271 || sy + 15 < 0 || sy > 223) continue;
        const unsigned code = (v->spr[offs] >> 2) | (v->latch2 & JR_SPRBANK ? 0x40u : 0u);
        const unsigned color = (v->spr[offs + 1] & 0x1fu) | banks;
        const bool fx = v->spr[offs] & 1, fy = v->spr[offs] & 2;
        const int X0 = 208 - sy, Y0 = sx;       // its top left as shown
        uint8_t px[16][16], sc12[12][12];
        bool any = false;
        for (int dy = 0; dy < 16; dy++)
            for (int dx = 0; dx < 16; dx++) {
                const unsigned p = jr_sprite_px(code, (unsigned)(fy ? 15 - dx : dx), (unsigned)(fx ? 15 - dy : dy));
                uint8_t c = 0;
                const int Y = Y0 + dy;
                if (p && (jr_lut[((color & 0x3f) * 4 + p) & 255] & 15) && Y >= 16 && Y < 272 &&
                    !(bgpri && tile_drawn(v, vram, w, X0 + dx, Y)))
                    c = jrpic_tms[jr_colour(color, p)];
                px[dy][dx] = c;
                any |= c != 0;
            }
        if (!any) continue;
        cvscale34(&px[0][0], 16, 16, 16, 0, 16, &sc12[0][0], 12);
        unsigned count[16] = {0};
        for (int y = 0; y < 12; y++)
            for (int x = 0; x < 12; x++) count[sc12[y][x] & 15]++;
        int c1 = 0, c2 = 0;
        for (int c = 1; c < 16; c++)
            if (count[c] > count[c1] || (!c1 && count[c])) c1 = c;
        for (int c = 1; c < 16; c++)
            if (c != c1 && count[c] && (!c2 || count[c] > count[c2])) c2 = c;
        if (!c1) continue;
        const int cy = floor34(Y0 - 16), cx = JRPIC_X + floor34(w + X0) - shown_s;
        arc_sprite_t *b = &body[k], *d = &detail[k];
        memset(b, 0, sizeof *b);
        memset(d, 0, sizeof *d);
        b->x = d->x = (int16_t)cx;
        b->y = d->y = (int16_t)cy;
        b->colour = (uint8_t)c1;
        d->colour = (uint8_t)c2;
        bool bany = false, dany = false;
        for (int y = 0; y < 12; y++)
            for (int x = 0; x < 12; x++) {
                const int X = cx + x;
                if (X < JRPIC_X || X >= JRPIC_X + JRPIC_W || cy + y < 0 || cy + y >= 192) continue;
                const uint8_t c = sc12[y][x];
                if (c && c == c1) b->rows[y] |= (uint16_t)(0x8000u >> x), bany = true;
                else if (c && c == c2) d->rows[y] |= (uint16_t)(0x8000u >> x), dany = true;
            }
        has_detail[k] = dany && c2;
        if (bany) vis[nvis++] = k;
    }
    // at most 4 on a line: the bodies first, in turn when they don't all fit, then the details
    uint8_t on_line[192] = {0};
    bool take_b[8] = {false}, take_d[8] = {false};
    bool short_of = false;
    for (int i = 0; i < nvis; i++) {
        const int k = vis[(i + rot) % nvis];
        const int y0 = body[k].y < 0 ? 0 : body[k].y, y1 = body[k].y + 16 > 192 ? 192 : body[k].y + 16;
        bool fits = true;
        for (int y = y0; y < y1; y++) fits &= on_line[y] < 4;
        if (!fits) {
            short_of = true;
            if (dropped) (*dropped)++;
            continue;
        }
        for (int y = y0; y < y1; y++) on_line[y]++;
        take_b[k] = true;
    }
    if (short_of) rot++;
    for (int k = 0; k < 8; k++) {
        if (!has_detail[k] || !take_b[k]) continue;
        const int y0 = detail[k].y < 0 ? 0 : detail[k].y, y1 = detail[k].y + 16 > 192 ? 192 : detail[k].y + 16;
        bool fits = true;
        for (int y = y0; y < y1; y++) fits &= on_line[y] < 4;
        if (!fits) continue;
        for (int y = y0; y < y1; y++) on_line[y]++;
        take_d[k] = true;
    }
    for (int k = 0; k < 8; k++)                 // a second colour with no room: in the main one's, not holes
        if (take_b[k] && has_detail[k] && !take_d[k])
            for (int y = 0; y < 16; y++) body[k].rows[y] |= detail[k].rows[y];
    int n = 0;
    for (int k = 0; k < 8; k++) {               // slot 0 in front, as the arcade draws it last
        if (take_d[k]) out[n++] = detail[k];
        if (take_b[k]) out[n++] = body[k];
    }
    return n;
}
#endif

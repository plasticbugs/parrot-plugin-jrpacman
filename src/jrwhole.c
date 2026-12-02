// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Parrot Cart contributors
//
// jrwhole.c -- Jr. Pac-Man's picture with the whole maze on the screen at
// once (jrpic.h): at half size, the plugin's own picture (JRPIC_WHOLE=1,
// unless built otherwise), or the screen's width (JRPIC_WHOLE=2, a test
// build). jrpic.c has 0.1.1's views instead (JRPIC_VIEWS).
//
// JRPIC_WHOLE=1: the maze's 432 x 256 at half size, 216 x 128 at x 20, y
// 32: every two columns and every two lines made one. (At x 20 the
// energizers and dots by the maze's left and right edges have runs of 8
// pixels without the outer wall in them.)
// JRPIC_WHOLE=2: the maze at the screen's width, 432 to 256 across and
// 256 to 152 down at y 20, the pairs made one spread evenly by
// lib/scalen's maps.
//
// Both: of the pixels made one, lit beats black (no dot, energizer or
// thin wall goes) and a wall's fill beats its edge. Only what changed is
// drawn again. Where a run of 8 pixels has black and two other colours,
// the others all take the commonest one's colour instead of going black,
// and a dot's colour never wins: a dot beside a wall stays, in the wall's
// colour. The status rows (scores above, lives and prizes below) are at
// the arcade's size above and below the maze, 224 wide at x 16. The
// characters are the console's sprites, each one scaled the maze's way
// (8 x 8, or 10 x 10 wide), its main colour one 16 x 16 sprite and its
// second colour another; characters of one colour close enough share a
// sprite, and no line has more than 4. The ghosts and the fruit the
// arcade's window leaves out are drawn too, where the game has them
// (jractors.h).
#include "jrpic.h"
#ifdef JRPIC_WHOLE
#include <stdlib.h>
#include <string.h>

#include "jrgfx.h"
#include "scalen/scalen.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define PIC_HOT __attribute__((section(".time_critical.jrpic")))
#else
#define PIC_HOT
#endif

#define MAZE_W 432                      // the maze, as the arcade shows it
#define MAZE_H 256
#if JRPIC_WHOLE == 2
#define OUT_W  256                      // on the console
#define OUT_H  152
#define OUT_X  0
#define OUT_Y  20
#define TOP_Y  4                        // the status rows 0-1
#define BOT_Y  172                      // and 34-35
#define CHAR   10                       // a character's size
#else
#define OUT_W  216
#define OUT_H  128
#define OUT_X  20
#define OUT_Y  32
#define TOP_Y  16
#define BOT_Y  160
#define CHAR   8
#endif
#define STATUS_X 16

uint8_t jrpic_tms[32];
int jrpic_switch_style = JRPIC_WIPE;    // (no views to jump between here)
jrpic_stats_t jrpic_stats;

// ---- the colours --------------------------------------------------------------------------------
static void maps(void);
static void pic_clear(void);

void jrpic_init(void) {
    for (int i = 0; i < 32; i++) jrpic_tms[i] = jr_rgb[i] ? arc_nearest(jr_rgb[i], 0) : ARC_BLACK;
    jrpic_tms[7] = 10;                  // orange (Clyde, the maze's edges): dark yellow, as in the cart's other Pac-Man games
    jrpic_tms[22] = 10;                 // the darker orange
    jrpic_tms[3] = jrpic_tms[30] = 13;  // pink (Pinky): magenta
    jrpic_tms[11] = 4;                  // the maze's blue: dark blue
    jrpic_tms[28] = 4;
    jrpic_tms[26] = 14;                 // the clouds' dark grey: grey (the nearest is dark red)
    maps();
    pic_clear();
}

// the colour of pen p (0-3) of attr as the scaled maze keeps it: 0 for black
static inline uint8_t pen_tms(unsigned attr, unsigned p) {
    const uint8_t c = jrpic_tms[jr_colour(attr, p)];
    return p && c != ARC_BLACK ? c : 0;
}

// ---- the scaled maze ------------------------------------------------------------------------------
// OUT_H lines of the console's 256 pixels, two a byte (the left one high;
// 0 is black), with the bitmap's runs of 8 to draw again
static union {
    uint8_t pic[OUT_H][128];
    uint8_t room[0x2000 + 2 * 0x2000 + 0x1000];   // (the ROM loader's scratch: 2e, and an 8 KB ROM packed and unpacked)
} store;
#define pic store.pic
static uint32_t line_runs[OUT_H];       // bit j: the run at x 8j to draw again
static arc_black_t bw;                  // the maze's runs drawn black (arcscreen.h)
static uint8_t made_vram[0x800];        // the tiles the scaled maze is being brought to
static uint8_t made_banks = 0xff;       // with these banks (0xff: none yet)
static uint32_t row_dirty;              // tile rows 2-33 (bit ty - 2) with tiles to scale again
static uint8_t row_lo[32], row_hi[32];  // their tile columns, first and last

// The scaled maze's room was the ROM loader's scratch until jrpic_init.
// The maze never covers its columns beside the maze (x 16-19 and 236-239
// at half size, in the runs of 8 at the maze's edges), so they must start
// black, not with the loader's last bytes in them.
static void pic_clear(void) { memset(pic, 0, sizeof pic); }

uint8_t *jrpic_scratch(uint32_t *size) {
    *size = sizeof store;
    return store.room;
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

// pixel x of line y of the scaled maze (console x, 0-255): colour c
static inline void put(int y, int x, uint8_t c) {
    uint8_t *const d = &pic[y][x >> 1];
    *d = (uint8_t)(x & 1 ? (*d & 0xf0) | c : (*d & 0x0f) | c << 4);
}
static inline void runs(int y, int x0, int x1) {   // the runs over x0 to x1 (console x) to draw again
    const int j0 = x0 >> 3, j1 = x1 >> 3;
    line_runs[y] |= (j1 >= 31 ? 0xffffffffu : (2u << j1) - 1u) & ~((1u << j0) - 1u);
}

// Which columns and lines are made one: scalen's maps, every pair at half
// size. Each tile row's output lines (the ones made from its lines).
static scalen_map_t cols, rows;
static uint8_t rfirst[32], rlast[32];
static uint8_t src[2][MAZE_W];          // two source lines, each pixel its rank << 4 | its colour

static void maps(void) {
    scalen_map(&cols, MAZE_W, OUT_W);
    scalen_map(&rows, MAZE_H, OUT_H);
    memset(rfirst, 255, sizeof rfirst);
    memset(rlast, 0, sizeof rlast);
    for (int r = 0; r < OUT_H; r++)
        for (int y = rows.pos[r]; y <= rows.pos[r] + rows.pair[r]; y++) {
            const int ty = y >> 3;
            if (r < rfirst[ty]) rfirst[ty] = (uint8_t)r;
            if (r > rlast[ty]) rlast[ty] = (uint8_t)r;
        }
}

// source line y (0-255), its tiles over columns x0 to x1, into d: a
// pixel's rank (black 0, a dot 1, a wall's edge 2, its fill 3) << 4 | its
// colour, so of two pixels made one the greater wins
static PIC_HOT void source_line(const jr_video_t *v, int y, int x0, int x1, uint8_t *d) {
    const int row = y >> 3;
    const unsigned cb = v->latch2 & JR_CHARBANK ? 0x100u : 0u;
    const unsigned banks = (v->latch2 & JR_CTBANK ? 0x20u : 0u) | (v->latch2 & JR_PALBANK ? 0x40u : 0u);
    const unsigned attr = (made_vram[row] & 0x1fu) | banks;
    uint8_t pc[4] = {0, pen_tms(attr, 1), pen_tms(attr, 2), pen_tms(attr, 3)};
    static const uint8_t rank[4] = {0, 0x10, 0x30, 0x20};
    for (int p = 1; p < 4; p++)
        if (pc[p]) pc[p] |= rank[p];
    for (int tx = x0 >> 3; tx <= x1 >> 3; tx++) {
        const unsigned bits = jr_tile_rows[made_vram[row + ((55 - tx) << 5)] | cb][y & 7];
        uint8_t *o = d + tx * 8;
        for (int i = 0; i < 8; i++) o[i] = pc[(bits >> (14 - 2 * i)) & 3];
    }
}

// tile row `row`'s tile columns lo-hi again: the output lines made from them
static PIC_HOT void scale_row(const jr_video_t *v, int row, int lo, int hi) {
    const int a = lo * 8, b = hi * 8 + 7;
    int k0 = 0, k1 = OUT_W;             // the output columns made from source columns a to b
    while (k0 < OUT_W && cols.pos[k0] + cols.pair[k0] < a) k0++;
    while (k1 > k0 && cols.pos[k1 - 1] > b) k1--;
    if (k0 >= k1) return;
    const int s0 = cols.pos[k0], s1 = cols.pos[k1 - 1] + cols.pair[k1 - 1];
    for (int r = rfirst[row]; r <= rlast[row]; r++) {
        const int y = rows.pos[r];
        source_line(v, y, s0, s1, src[0]);
        if (rows.pair[r]) {
            source_line(v, y + 1, s0, s1, src[1]);
            for (int x = s0 & ~7; x <= (s1 | 7); x++)
                if (src[1][x] > src[0][x]) src[0][x] = src[1][x];
        }
        for (int k = k0; k < k1; k++) {
            const int x = cols.pos[k];
            uint8_t c = src[0][x];
            if (cols.pair[k] && src[0][x + 1] > c) c = src[0][x + 1];
            put(r, OUT_X + k, c & 15);
        }
        runs(r, OUT_X + k0, OUT_X + k1 - 1);
    }
}

// ---- the bitmap -----------------------------------------------------------------------------------
// 8 pixels of the scaled maze (a nibble each, the left one high; 0 black)
// as TMS9918 colours, two at most: the console shows two in a run. With
// black and two or more others, black and the commonest other stay (never
// the dots' colour, dot: it's the walls' that stays), and the rest take
// its colour: a dot beside a wall stays, in the wall's colour, and a
// wall's edge beside its fill is the fill.
static inline void two_colours(uint32_t px, unsigned dot, uint8_t c[8]) {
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
        if (cnt[0]) {
            unsigned keep = 0;
            for (unsigned k = 1; k < 16; k++)
                if (k != dot && cnt[k] && (!keep || cnt[k] > cnt[keep])) keep = k;
            for (int i = 0; i < 8; i++)
                if (c[i]) c[i] = (uint8_t)keep;
        }
        // (no black among three or more: arc_screen_span picks the two)
    }
    for (int i = 0; i < 8; i++)
        if (!c[i]) c[i] = ARC_BLACK;
}

// The runs of 8 at the maze's left and right edges, partly beside the
// maze (at half size x 16-23 and 232-239; -1: none). Their black is always
// the background: pattern bits 0, the colour byte's low half. The pattern
// and colour bytes of a run can go in different lists, and with the
// background black in both the old and the new colour byte, the pixels
// beside the maze stay black in between.
#define EDGE_L (OUT_X & 7 ? OUT_X >> 3 : -1)
#define EDGE_R ((OUT_X + OUT_W) & 7 ? (OUT_X + OUT_W) >> 3 : -1)
static void edge_span(arc_screen_t *s, unsigned a, const uint8_t c[8]) {
    uint8_t fg = ARC_BLACK, pat = 0;    // (two_colours left black and one other at most)
    for (int i = 0; i < 8; i++)
        if (c[i] != ARC_BLACK) {
            fg = c[i];
            pat |= (uint8_t)(0x80u >> i);
        }
    // as arc_screen_span: a byte wanted again as the console's copy has it goes anyway
    const uint8_t was = s->want_pat[a], vp = s->vram_pat[a];
    s->want_pat[a] = pat;
    s->want_col[a] = (uint8_t)(fg << 4 | ARC_BLACK);
    if (was != vp && pat == vp) s->vram_pat[a] = (uint8_t)~vp;
}

static PIC_HOT void draw_runs(arc_screen_t *s, unsigned dot) {
    for (int y = 0; y < OUT_H; y++) {
        uint32_t m = line_runs[y];
        if (!m) continue;
        line_runs[y] = 0;
        const int sy = OUT_Y + y;
        bool any = false;
        while (m) {
            const int j = __builtin_ctz(m);
            m &= m - 1;
            const uint8_t *b = &pic[y][j * 4];
            const uint32_t px = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
            const unsigned a = (unsigned)(sy >> 3) * 256 + (unsigned)j * 8 + (unsigned)(sy & 7);
            if (arc_black_skip(&bw, a, px == 0)) continue;
            uint8_t c[8];
            two_colours(px, dot, c);
            if (j == EDGE_L || j == EDGE_R) edge_span(s, a, c);
            else arc_screen_span(s, a, c);
            any = true;
        }
        if (any) arc_screen_band(s, (unsigned)(sy >> 3));
    }
}

// ---- the status rows ------------------------------------------------------------------------------
// rows 0 and 1 (the scores) above the maze, 34 and 35 (lives, prizes,
// credits) below it, 28 tiles each at x 16, as the arcade has them
static uint32_t status_drawn[4][28];    // code << 8 | attr, bit 31 set
static bool status_known;
static bool frame_known;                // everything else on the screen drawn black

// Every place of the bitmap that neither the maze nor the status rows
// draw, drawn black: once, and again after jrpic_forget. So the first
// lists clear them, and the heal puts them right too: it forgets a place
// by taking the console's colour byte there as 0, so a place never drawn,
// wanted as 0 as well, would never go again.
static void draw_frame(arc_screen_t *s) {
    static const uint8_t black[8] = {ARC_BLACK, ARC_BLACK, ARC_BLACK, ARC_BLACK, ARC_BLACK, ARC_BLACK, ARC_BLACK, ARC_BLACK};
    const int mj0 = OUT_X >> 3, mj1 = (OUT_X + OUT_W - 1) >> 3, sj0 = STATUS_X >> 3, sj1 = sj0 + 27;
    for (int y = 0; y < 192; y++) {
        const bool maze = y >= OUT_Y && y < OUT_Y + OUT_H;
        const bool status = (y >= TOP_Y && y < TOP_Y + 16) || (y >= BOT_Y && y < BOT_Y + 16);
        for (int j = 0; j < 32; j++) {
            if ((maze && j >= mj0 && j <= mj1) || (status && j >= sj0 && j <= sj1)) continue;
            arc_screen_span(s, (unsigned)(y >> 3) * 256 + (unsigned)j * 8 + (unsigned)(y & 7), black);
        }
        if ((y & 7) == 7) arc_screen_band(s, (unsigned)(y >> 3));
    }
    frame_known = true;
}

// a status row's tile: R 0, 1, 34 or 35, C 0-27 as shown
static uint32_t status_tile(const jr_video_t *v, int R, int C) {
    const int rp = 29 - C, cp = R - 2;
    const int idx = rp + ((((unsigned)cp & 3u) | 0x38) << 5);
    const unsigned code = v->vram[idx] | (v->latch2 & JR_CHARBANK ? 0x100u : 0u);
    const unsigned attr = (v->vram[idx + 0x80] & 0x1fu) | (v->latch2 & JR_CTBANK ? 0x20u : 0u) | (v->latch2 & JR_PALBANK ? 0x40u : 0u);
    return 0x80000000u | code << 8 | attr;
}

static void draw_status(arc_screen_t *s, const jr_video_t *v) {
    static const uint8_t R[4] = {0, 1, 34, 35};
    for (int i = 0; i < 4; i++) {
        const int y0 = (i < 2 ? TOP_Y : BOT_Y - 16) + 8 * i;
        for (int C = 0; C < 28; C++) {
            const uint32_t w = status_tile(v, R[i], C);
            if (status_known && w == status_drawn[i][C]) continue;
            status_drawn[i][C] = w;
            const unsigned code = w >> 8 & 0x1ff, attr = w & 0xff;
            uint8_t pc[4] = {ARC_BLACK, ARC_BLACK, ARC_BLACK, ARC_BLACK};
            for (unsigned p = 1; p < 4; p++) pc[p] = jrpic_tms[jr_colour(attr, p)];
            for (int r = 0; r < 8; r++) {
                uint8_t c[8];
                const unsigned bits = jr_tile_rows[code][r];
                for (int k = 0; k < 8; k++) c[k] = pc[(bits >> (14 - 2 * k)) & 3];
                const int y = y0 + r;
                arc_screen_span(s, (unsigned)(y >> 3) * 256 + (unsigned)(STATUS_X / 8 + C) * 8 + (unsigned)(y & 7), c);
            }
            arc_screen_band(s, (unsigned)(y0 >> 3));
            arc_screen_band(s, (unsigned)((y0 + 7) >> 3));
        }
    }
    status_known = true;
}

bool PIC_HOT jrpic_draw(arc_screen_t *s, const jr_video_t *v, int nrows) {
    find_changes(v);
    for (int row = 0; row < 32 && row_dirty && nrows > 0; row++)
        if (row_dirty >> row & 1) {
            scale_row(v, row, row_lo[row], row_hi[row]);
            row_dirty &= ~(1u << row);
            nrows--;
        }
    // the dots' colour: pen 1 of the maze's rows (the middle one's)
    const unsigned banks = (v->latch2 & JR_CTBANK ? 0x20u : 0u) | (v->latch2 & JR_PALBANK ? 0x40u : 0u);
    draw_runs(s, pen_tms((made_vram[16] & 0x1fu) | banks, 1));
    draw_status(s, v);
    if (!frame_known) draw_frame(s);
    arc_screen_done(s);
    return row_dirty == 0;
}

// ---- no views here ------------------------------------------------------------------------------
bool jrpic_set_style(int style) {
    (void)style;
    return true;
}
bool jrpic_blank(void) { return false; }
void jrpic_blank_sent(arc_screen_t *s, bool off) {
    (void)s;
    (void)off;
}
void jrpic_sent(arc_screen_t *s, uint32_t pending) {
    (void)s;
    (void)pending;
}
void jrpic_settle(arc_screen_t *s) { (void)s; }
int jrpic_window(void) { return 0; }

void jrpic_forget(void) {
    made_banks = 0xff;
    status_known = false;
    frame_known = false;
    memset(&bw, 0, sizeof bw);
}

// ---- the characters ------------------------------------------------------------------------------
static inline int window_of(const jr_video_t *v) {
    const int w = 208 - v->scroll;
    return w < 0 ? 0 : w > 208 ? 208 : w;
}

// is the maze's tile pixel at mx, Y (Y from the top of the screen) drawn
// (pen 1-3)? Only from lo to hi - 1 on the maze: the arcade's window for
// its sprites, the whole maze for the ones it leaves out.
static bool tile_drawn(const jr_video_t *v, const uint8_t *vram, int lo, int hi, int mx, int Y) {
    if (Y < 16 || Y >= 272 || mx < lo || mx >= hi) return false;
    const int ty = Y >> 3, tx = mx >> 3;
    const unsigned code = vram[(ty - 2) + ((55 - tx) << 5)] | (v->latch2 & JR_CHARBANK ? 0x100u : 0u);
    return jr_tile_px(code, (unsigned)(mx & 7), (unsigned)(Y & 7)) != 0;
}

static inline int floor_div(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

// A character as drawn: its box's top left on the console, its two
// colours, and their pixels in the box (bit 15 its left column)
typedef struct {
    int16_t x, y;
    uint8_t c1, c2;
    uint16_t body[CHAR], detail[CHAR];
    bool has_detail;
} chr_t;

// a 16 x 16 sprite's colours (0: none) scaled to CHAR x CHAR, the maze's
// way: pairs of columns and lines made one (scalen's map), lit beating
// black, then the commonest of them, then the one the sprite has least of
static void shrink(uint8_t px[16][16], uint8_t out[CHAR][CHAR]) {
    static scalen_map_t m;
    if (!m.m) scalen_map(&m, 16, CHAR);
    unsigned count[16] = {0};
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) count[px[y][x] & 15]++;
    for (int y = 0; y < CHAR; y++)
        for (int x = 0; x < CHAR; x++) {
            uint8_t q[4];
            int n = 0;
            for (int dy = 0; dy <= m.pair[y]; dy++)
                for (int dx = 0; dx <= m.pair[x]; dx++) q[n++] = px[m.pos[y] + dy][m.pos[x] + dx];
            uint8_t best = 0;
            int bn = 0;
            for (int i = 0; i < n; i++) {
                if (!q[i]) continue;
                int same = 0;
                for (int k = 0; k < n; k++) same += q[k] == q[i];
                if (same > bn || (same == bn && count[q[i]] < count[best])) best = q[i], bn = same;
            }
            out[y][x] = best;
        }
}

// A sprite being made: characters of one colour whose boxes fit in 16 x 16 together
typedef struct {
    int16_t x0, y0, x1, y1;             // the boxes' union (x1, y1 past the end)
    int16_t sy;                         // the sprite's top line: its 16 take the 8 or 10 of the boxes and more
    uint8_t colour;
    uint8_t who;                        // its characters (bit k: chr k)
    bool detail;                        // their second colours
} group_t;

static int group(group_t *g, int n, const chr_t *c, int k, bool detail) {
    const uint8_t colour = detail ? c->c2 : c->c1;
    const int x0 = c->x, y0 = c->y, x1 = c->x + CHAR, y1 = c->y + CHAR;
    for (int i = 0; i < n; i++) {
        if (g[i].colour != colour || g[i].detail != detail) continue;
        const int ux0 = x0 < g[i].x0 ? x0 : g[i].x0, uy0 = y0 < g[i].y0 ? y0 : g[i].y0;
        const int ux1 = x1 > g[i].x1 ? x1 : g[i].x1, uy1 = y1 > g[i].y1 ? y1 : g[i].y1;
        if (ux1 - ux0 > 16 || uy1 - uy0 > 16) continue;
        g[i].x0 = (int16_t)ux0, g[i].y0 = g[i].sy = (int16_t)uy0, g[i].x1 = (int16_t)ux1, g[i].y1 = (int16_t)uy1;
        g[i].who |= (uint8_t)(1u << k);
        return n;
    }
    g[n] = (group_t){(int16_t)x0, (int16_t)y0, (int16_t)x1, (int16_t)y1, (int16_t)y0, colour, (uint8_t)(1u << k), detail};
    return n + 1;
}

// group g's sprite: its characters' pixels of its colour (and, with also, their second colours too)
static void make(const group_t *g, const chr_t *ch, uint8_t also, arc_sprite_t *o) {
    memset(o, 0, sizeof *o);
    o->x = g->x0;
    o->y = g->sy;
    o->colour = g->colour;
    for (int k = 0; k < 8; k++) {
        if (!(g->who >> k & 1)) continue;
        const chr_t *c = &ch[k];
        const int dx = c->x - g->x0, dy = c->y - g->sy;
        for (int y = 0; y < CHAR; y++) {
            uint16_t bits = g->detail ? c->detail[y] : c->body[y];
            if (also >> k & 1) bits |= c->detail[y];
            if (bits && dy + y >= 0 && dy + y < 16) o->rows[dy + y] |= (uint16_t)(bits >> dx);
        }
    }
}

// does sprite o fit: fewer than 4 sprites before it on each line it has pixels on?
static bool fits(const arc_sprite_t *o, const uint8_t *on_line) {
    for (int r = 0; r < 16; r++) {
        const int y = o->y + r;
        if (o->rows[r] && y >= 0 && y < 192 && on_line[y] >= 4) return false;
    }
    return true;
}
static void take(const arc_sprite_t *o, uint8_t *on_line) {
    for (int r = 0; r < 16; r++) {
        const int y = o->y + r;
        if (y >= 0 && y < 192) on_line[y]++;
    }
}

int jrpic_sprites(const jr_video_t *v, const jr_actors_t *act, const uint8_t *vram, arc_sprite_t *out,
                  uint32_t *dropped) {
    static uint8_t rot;
    const int w = window_of(v);
    const unsigned banks = (v->latch2 & JR_CTBANK ? 0x20u : 0u) | (v->latch2 & JR_PALBANK ? 0x40u : 0u);
    const bool bgpri = v->latch2 & JR_BGPRI;
    jra_place_t game[8];                // the game's own places for them (an upright cabinet's: never flipped)
    const bool have = act && !v->flip;
    if (have) jra_places(act, v->scroll, game);
    chr_t ch[8];
    int vis[8], nvis = 0;
    for (int k = 0; k < 8; k++) {
        const int offs = 2 * k;
        int sx = 272 - v->spr2[offs + 1];
        const int sy = v->spr2[offs] - 31 + (k <= 2 ? 1 : 0);
        if (sx > 256 && sx - 256 + 15 >= 16) sx -= 256; // the copy MAME also draws 256 to the left
        uint8_t b0 = v->spr[offs], b1 = v->spr[offs + 1];
        int mx, my, lo, hi;             // its top left on the maze; the tiles that can be over it
        if (!(sx + 15 < 16 || sx > 271 || sy + 15 < 0 || sy > 223) && (b1 & 0x1f)) {
            mx = w + 208 - sy;          // on the arcade's window: its sprite
            my = sx - 16;
            lo = w;
            hi = w + 224;
        } else if (have && game[k].on) {
            b0 = game[k].code;          // one the arcade leaves out (colour 0 is see-through in every bank)
            b1 = game[k].colour;
            mx = game[k].mx;
            my = game[k].my;
            lo = 0;
            hi = MAZE_W;
        } else
            continue;
        const unsigned code = (b0 >> 2) | (v->latch2 & JR_SPRBANK ? 0x40u : 0u);
        const unsigned color = (b1 & 0x1fu) | banks;
        const bool fx = b0 & 1, fy = b0 & 2;
        const int Y0 = my + 16;         // its top as the arcade shows it
        uint8_t px[16][16], sc[CHAR][CHAR];
        bool any = false;
        for (int dy = 0; dy < 16; dy++)
            for (int dx = 0; dx < 16; dx++) {
                const unsigned p = jr_sprite_px(code, (unsigned)(fy ? 15 - dx : dx), (unsigned)(fx ? 15 - dy : dy));
                uint8_t c = 0;
                const int Y = Y0 + dy;
                if (p && (jr_lut[((color & 0x3f) * 4 + p) & 255] & 15) && Y >= 16 && Y < 272 &&
                    !(bgpri && tile_drawn(v, vram, lo, hi, mx + dx, Y)))
                    c = jrpic_tms[jr_colour(color, p)];
                px[dy][dx] = c;
                any |= c != 0;
            }
        if (!any) continue;
        shrink(px, sc);
        unsigned count[16] = {0};
        for (int y = 0; y < CHAR; y++)
            for (int x = 0; x < CHAR; x++) count[sc[y][x] & 15]++;
        int c1 = 0, c2 = 0;
        for (int c = 1; c < 16; c++)
            if (count[c] > count[c1] || (!c1 && count[c])) c1 = c;
        for (int c = 1; c < 16; c++)
            if (c != c1 && count[c] && (!c2 || count[c] > count[c2])) c2 = c;
        if (!c1) continue;
        // its place: the maze's own scaling of its top left (half size), or of its middle (wide)
#if JRPIC_WHOLE == 2
        const int cx = OUT_X + floor_div((mx + 8) * OUT_W, MAZE_W) - CHAR / 2;
        const int cy = OUT_Y + floor_div((my + 8) * OUT_H, MAZE_H) - CHAR / 2;
#else
        const int cx = OUT_X + floor_div(mx, 2), cy = OUT_Y + floor_div(my, 2);
#endif
        chr_t *c = &ch[k];
        memset(c, 0, sizeof *c);
        c->x = (int16_t)cx;
        c->y = (int16_t)cy;
        c->c1 = (uint8_t)c1;
        c->c2 = (uint8_t)c2;
        bool bany = false, dany = false;
        for (int y = 0; y < CHAR; y++)
            for (int x = 0; x < CHAR; x++) {
                const int X = cx + x, Y = cy + y;
                if (X < OUT_X || X >= OUT_X + OUT_W || Y < OUT_Y || Y >= OUT_Y + OUT_H) continue;   // the maze's edges
                const uint8_t q = sc[y][x];
                if (q && q == c1) c->body[y] |= (uint16_t)(0x8000u >> x), bany = true;
                else if (q && q == c2) c->detail[y] |= (uint16_t)(0x8000u >> x), dany = true;
            }
        c->has_detail = dany && c2;
        if (bany) vis[nvis++] = k;
    }
    // the main colours' sprites, in turn when they don't all fit, then the
    // second colours'; a sprite's place in the table is the order taken,
    // so one with 4 before it on a line it shows nothing on can still go
    group_t g[16];
    int ng = 0;
    for (int i = 0; i < nvis; i++) ng = group(g, ng, &ch[vis[(i + rot) % nvis]], vis[(i + rot) % nvis], false);
    const int nb = ng;
    for (int i = 0; i < nvis; i++)
        if (ch[vis[i]].has_detail) ng = group(g, ng, &ch[vis[i]], vis[i], true);
    // Each sprite takes 16 lines and its pixels only 8 or 10 of them: the
    // spare lines go on the side with fewer of the other sprites' pixels
    // (Pinky's above the ghost house, up; the ghosts' in it, down), as
    // they count toward the 4 a line too.
    arc_sprite_t made[16];
    int16_t top[16], bot[16];           // each one's lines with pixels (a main colour's with its second colour's)
    for (int i = 0; i < ng; i++) {
        make(&g[i], ch, i < nb ? g[i].who : 0, &made[i]);
        int t = 0, b = 15;
        while (t < 15 && !made[i].rows[t]) t++;
        while (b > t && !made[i].rows[b]) b--;
        top[i] = (int16_t)(g[i].sy + t);
        bot[i] = (int16_t)(g[i].sy + b);
    }
    for (int i = 0; i < ng; i++) {
        int down = 0, up = 0;           // the others' pixel lines among the spare ones below, or above
        for (int j = 0; j < ng; j++) {
            if (j == i) continue;
            for (int y = top[j]; y <= bot[j]; y++) {
                down += y > bot[i] && y <= top[i] + 15;
                up += y < top[i] && y >= bot[i] - 15;
            }
        }
        g[i].sy = up < down ? (int16_t)(bot[i] - 15) : top[i];
    }
    uint8_t on_line[192] = {0};
    bool took[16] = {false};
    uint8_t shown = 0;                  // characters whose main colour is on
    bool short_of = false;
    for (int i = 0; i < nb; i++) {
        make(&g[i], ch, g[i].who, &made[i]);   // (its lines with the second colours in it: they may have to go in)
        const bool ok = fits(&made[i], on_line);
        make(&g[i], ch, 0, &made[i]);
        if (!ok) {
            short_of = true;
            if (dropped) *dropped += (uint32_t)__builtin_popcount(g[i].who);
            continue;
        }
        take(&made[i], on_line);
        took[i] = true;
        shown |= g[i].who;
    }
    if (short_of) rot++;
    uint8_t in_body = 0;                // second colours that go in the main colour's sprite instead
    for (int i = nb; i < ng; i++) {
        g[i].who &= shown;
        if (!g[i].who) continue;
        make(&g[i], ch, 0, &made[i]);
        if (fits(&made[i], on_line)) {
            take(&made[i], on_line);
            took[i] = true;
        } else {
            in_body |= g[i].who;
        }
    }
    int n = 0;
    for (int i = 0; i < ng; i++) {
        if (!took[i]) continue;
        if (i < nb && (g[i].who & in_body)) make(&g[i], ch, in_body, &made[i]);
        out[n++] = made[i];
    }
    return n;
}
#endif

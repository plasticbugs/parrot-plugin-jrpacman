// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
//
// jrgfx.c -- Jr. Pac-Man's tiles, sprites and colours (jrgfx.h).
//
// Ported by the Parrot Cart contributors. MAME's license is BSD-3-Clause.
#include "jrgfx.h"

#include "resnet/resnet.h"

uint16_t jr_tile_rows[512][8];
uint32_t jr_sprite_rows[128][16];
uint32_t jr_rgb[32];
uint8_t jr_lut[256];

// a bit of a gfx_layout: bit `b` of the element at `base`, MSB first
static unsigned bit_at(const uint8_t *rom, unsigned base, unsigned b) { return (rom[base + (b >> 3)] >> (7 - (b & 7))) & 1u; }

// a pixel of an element as MAME decodes it: planes { 0, 4 }, the first the high bit
static unsigned px_at(const uint8_t *rom, unsigned base, unsigned b) {
    return bit_at(rom, base, b) << 1 | bit_at(rom, base, b + 4);
}

void jr_gfx_decode(const uint8_t *tiles, const uint8_t *sprites) {
    // tilelayout: 8x8, x STEP4(8*8,1), STEP4(0,1); y STEP8(0,8); 16 bytes a tile
    static const uint8_t tx[8] = {64, 65, 66, 67, 0, 1, 2, 3};
    for (unsigned c = 0; c < 512; c++)
        for (unsigned dy = 0; dy < 8; dy++) {
            uint16_t row = 0;
            for (unsigned dx = 0; dx < 8; dx++) {
                const unsigned rx = dy, ry = 7 - dx;     // ROT90: shown (dx, dy) is the raw (dy, 7 - dx)
                row = (uint16_t)(row << 2 | px_at(tiles, c * 16, ry * 8 + tx[rx]));
            }
            jr_tile_rows[c][dy] = row;
        }
    // spritelayout: 16x16, x STEP4(64), STEP4(128), STEP4(192), STEP4(0); y STEP8(0,8), STEP8(256,8); 64 bytes
    static const uint8_t sx[16] = {64, 65, 66, 67, 128, 129, 130, 131, 192, 193, 194, 195, 0, 1, 2, 3};
    for (unsigned c = 0; c < 128; c++)
        for (unsigned dy = 0; dy < 16; dy++) {
            uint32_t row = 0;
            for (unsigned dx = 0; dx < 16; dx++) {
                const unsigned rx = dy, ry = 15 - dx;
                const unsigned yo = ry < 8 ? ry * 8 : 256 + (ry - 8) * 8;
                row = row << 2 | px_at(sprites, c * 64, yo + sx[rx]);
            }
            jr_sprite_rows[c][dy] = row;
        }
}

void jr_palette_decode(const uint8_t *p9e, const uint8_t *p9f, const uint8_t *p9p) {
    static const int res[3] = {1000, 470, 220};
    double rw[3], gw[3], bw[2];
    compute_resistor_weights(0, 255, -1.0, 3, &res[0], rw, 0, 0, 3, &res[0], gw, 0, 0, 2, &res[1], bw, 0, 0);
    for (int i = 0; i < 32; i++) {
        const unsigned c = (p9e[i] & 15u) | (unsigned)(p9f[i] & 15u) << 4;
        const int r = combine_weights(rw, (int)(c & 1), (int)(c >> 1 & 1), (int)(c >> 2 & 1));
        const int g = combine_weights(gw, (int)(c >> 3 & 1), (int)(c >> 4 & 1), (int)(c >> 5 & 1));
        const int b = combine_weights(bw, (int)(c >> 6 & 1), (int)(c >> 7 & 1));
        jr_rgb[i] = (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
    }
    for (int i = 0; i < 256; i++) jr_lut[i] = p9p[i];
}

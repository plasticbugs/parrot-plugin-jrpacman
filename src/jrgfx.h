// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
//
// jrgfx.h -- Jr. Pac-Man's tiles, sprites and colours from its ROMs, as
// MAME 0.288 decodes them (jrpacman.cpp's gfx layouts, pacman_v.cpp's
// pacman_palette), turned as the arcade's monitor shows them (ROT90).
//
// Ported by the Parrot Cart contributors. MAME's license is BSD-3-Clause.
#pragma once
#include <stdint.h>

// Each tile's 8 rows as shown, 2 bits a pixel, the left pixel in bits
// 15-14 (code 0-511, the tile bank its top bit); each sprite's 16 rows the
// same way in 32 bits (code 0-127, the sprite bank its top bit).
extern uint16_t jr_tile_rows[512][8];
extern uint32_t jr_sprite_rows[128][16];
// The palette: 32 colours (0xRRGGBB), and the colour lookup PROM
extern uint32_t jr_rgb[32];
extern uint8_t jr_lut[256];

// tiles: 2c (8 KB), sprites: 2e (8 KB). tiles may be jr_sprite_rows'
// room: the tiles are decoded first.
void jr_gfx_decode(const uint8_t *tiles, const uint8_t *sprites);
// 9e and 9f (the palette's low and high nibbles, 32 bytes of each used), 9p (256)
void jr_palette_decode(const uint8_t *p9e, const uint8_t *p9f, const uint8_t *p9p);

// A pen's colour (0-31): attr is the tile's or sprite's colour with the
// banks in it (colour | ctbank << 5 | palbank << 6), p its pixel (0-3)
static inline unsigned jr_colour(unsigned attr, unsigned p) {
    const unsigned i = attr * 4 + p;
    return (jr_lut[i & 255] & 15u) | (i >= 256 ? 16u : 0u);
}

// a tile pixel as shown: dx, dy 0-7
static inline unsigned jr_tile_px(unsigned code, unsigned dx, unsigned dy) {
    return (jr_tile_rows[code][dy] >> (14 - 2 * dx)) & 3u;
}
// a sprite pixel as shown, unflipped: dx, dy 0-15
static inline unsigned jr_sprite_px(unsigned code, unsigned dx, unsigned dy) {
    return (jr_sprite_rows[code][dy] >> (30 - 2 * dx)) & 3u;
}

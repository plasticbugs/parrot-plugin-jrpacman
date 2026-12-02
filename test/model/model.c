// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
//
// test/model/model.c -- the board (src/jr.c) on the Mac against MAME 0.288,
// through tools/mame-compare (test/compare.sh runs both). It writes what
// dump.lua writes in MAME with test/jr.desc: a record each frame, the
// screen's picture every Nth frame as MAME draws it (screen_update_pacman
// with the Jr. Pac-Man tilemap: pacman_v.cpp), and the writes to the I/O
// page with their machine times. Not for the cart.
//
//   model ROMDIR OUT [-frames N] [-script FILE] [-pixevery N] [-wav FILE] [-console] [-dsw HEX]
//
// ROMDIR holds the set's files, loose (found by CRC-32, whatever their
// names). OUT gets model.dump, model.pix (and model.rot), model.taps, and
// with -wav the WSG's output as MAME makes it at 96 kHz x 2, mono 16-bit.
// -console adds OUT/console.pix: the console's picture (256 x 192, the
// plugin's src/jrpic.c, the sprites as the TMS9918 shows them) of the
// same VBLANK as each of model.pix's, all drawn at once, for
// tools/png256.py side by side with MAME's. -dsw HEX: the DIP switches as
// MAME's DSW1 port reads them (its defaults c9), as the settings page sets them.
//
// Ported by the Parrot Cart contributors. MAME's license is BSD-3-Clause.
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "arcade/arcscreen.h"
#include "jr.h"
#include "jrgfx.h"
#include "jrpic.h"
#include "mame_compare.h"
#include "sched/sched.h"
#include "z80/z80.h"

// ---- the ROMs, by CRC-32 ------------------------------------------------------------------------
static uint8_t g2c[0x2000], g2e[0x2000], p9e[0x100], p9f[0x100], p9p[0x100], p7p[0x100], p5s[0x100];
static const struct {
    uint32_t crc;
    uint32_t size;
    uint8_t *to;
    const char *name;
} roms[] = {
    {0xe3fa972e, 0x2000, jr_rom_lo, "8d"},          {0xec889e94, 0x2000, jr_rom_lo + 0x2000, "8e"},
    {0x35f1fc6e, 0x2000, jr_rom_hi, "8h"},          {0x9737099e, 0x2000, jr_rom_hi + 0x2000, "8j"},
    {0x5252dd97, 0x2000, jr_rom_hi + 0x4000, "8k"}, {0x0527ff9b, 0x2000, g2c, "2c"},
    {0x73477193, 0x2000, g2e, "2e"},                {0x029d35c4, 0x100, p9e, "9e"},
    {0xeee34a79, 0x100, p9f, "9f"},                 {0x9f6ea9d8, 0x100, p9p, "9p"},
    {0xa9cc86bf, 0x100, p7p, "7p"},                 {0x77245b66, 0x100, p5s, "5s"},
};
#define NROMS (sizeof roms / sizeof roms[0])

static uint32_t crc32(const uint8_t *p, size_t n) {
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xedb88320u & -(c & 1));
    }
    return ~c;
}
static int load_set(const char *dir) {
    unsigned found = 0;
    DIR *d = opendir(dir);
    if (!d) {
        perror(dir);
        return -1;
    }
    static uint8_t buf[0x10000];
    struct dirent *e;
    while ((e = readdir(d))) {
        char path[2048];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        const size_t n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        const uint32_t c = crc32(buf, n);
        for (size_t i = 0; i < NROMS; i++)
            if (roms[i].crc == c && roms[i].size == n) {
                memcpy(roms[i].to, buf, n);
                found |= 1u << i;
            }
    }
    closedir(d);
    int bad = 0;
    for (size_t i = 0; i < NROMS; i++)
        if (!(found >> i & 1)) {
            fprintf(stderr, "model: no %s (CRC %08x) in %s\n", roms[i].name, (unsigned)roms[i].crc, dir);
            bad = 1;
        }
    return bad ? -1 : 0;
}

// ---- the screen as MAME draws it: 288 x 224, before ROT90 -------------------------------------
#define RW 288
#define RH 224
static uint16_t pens[2][RW * RH];       // attr * 4 + pen, as MAME's bitmap_ind16 has them
static int cur;                         // the bitmap drawn last

// a raw tilemap pixel at raw (x, y) of the 288 x 432 map: its pen (attr * 4 + p) and p
static unsigned tile_pen(const jr_video_t *v, int x, int y, unsigned *p_out) {
    const int col = x >> 3, row = y >> 3;
    int rp = row + 2, cp = col - 2, idx;
    if (cp & 0x20) {
        if (rp & 0x20) idx = 0x77f;     // outside: MAME's mapper gives 0x77f
        else idx = rp + (((cp & 3) | 0x38) << 5);
    } else idx = (cp & 0x1f) + (rp << 5);
    const int ci = idx < 1792 ? (idx & 0x1f) : idx + 0x80;
    const unsigned code = v->vram[idx] | (v->latch2 & JR_CHARBANK ? 0x100u : 0u);
    const unsigned attr = (v->vram[ci & 0x7ff] & 0x1fu) | (v->latch2 & JR_CTBANK ? 0x20u : 0u) | (v->latch2 & JR_PALBANK ? 0x40u : 0u);
    // the raw tile pixel (rx, ry) is the shown (7 - ry, rx)
    const unsigned p = jr_tile_px(code, 7 - (unsigned)(y & 7), (unsigned)(x & 7));
    *p_out = p;
    return attr * 4 + p;
}

static void draw_sprite(uint16_t *bm, const jr_video_t *v, int offs, int hack) {
    const int sx = 272 - v->spr2[offs + 1], sy = v->spr2[offs] - 31 + hack;
    const unsigned fx = v->spr[offs] & 1, fy = (v->spr[offs] >> 1) & 1;
    const unsigned code = (v->spr[offs] >> 2) | (v->latch2 & JR_SPRBANK ? 0x40u : 0u);
    const unsigned color = (v->spr[offs + 1] & 0x1fu) | (v->latch2 & JR_CTBANK ? 0x20u : 0u) | (v->latch2 & JR_PALBANK ? 0x40u : 0u);
    for (int pass = 0; pass < 2; pass++) {
        const int x0 = pass ? sx - 256 : sx;
        for (int ry = 0; ry < 16; ry++)
            for (int rx = 0; rx < 16; rx++) {
                const int x = x0 + rx, y = sy + ry;
                if (x < 16 || x > 271 || y < 0 || y >= RH) continue;
                const unsigned gx = fx ? 15u - (unsigned)rx : (unsigned)rx, gy = fy ? 15u - (unsigned)ry : (unsigned)ry;
                const unsigned p = jr_sprite_px(code, 15 - gy, gx);
                if ((jr_lut[((color & 0x3f) * 4 + p) & 255] & 15) == 0) continue;   // transpen_mask
                bm[y * RW + x] = (uint16_t)(color * 4 + p);
            }
    }
}

static void draw(uint16_t *bm, const jr_video_t *v) {
    const bool bgpri = v->latch2 & JR_BGPRI;
    for (int y = 0; y < RH; y++)
        for (int x = 0; x < RW; x++) {
            const int col = x >> 3;
            const int ty = col >= 2 && col < 34 ? (y + v->scroll) % 432 : y;
            unsigned p;
            const unsigned pen = tile_pen(v, x, ty, &p);
            bm[y * RW + x] = (uint16_t)(bgpri ? 0 : pen);
        }
    for (int offs = 14; offs > 4; offs -= 2) draw_sprite(bm, v, offs, 0);
    for (int offs = 4; offs >= 0; offs -= 2) draw_sprite(bm, v, offs, 1);   // m_xoffsethack
    if (bgpri)
        for (int y = 0; y < RH; y++)
            for (int x = 0; x < RW; x++) {
                const int col = x >> 3;
                const int ty = col >= 2 && col < 34 ? (y + v->scroll) % 432 : y;
                unsigned p;
                const unsigned pen = tile_pen(v, x, ty, &p);
                if (p) bm[y * RW + x] = (uint16_t)pen;
            }
}

// ---- the record, the writes, the inputs -------------------------------------------------------------
static FILE *dump, *pix, *taps, *console;
static uint32_t nframes = 3600, pixevery = 30;
static mc_script_t script;
static unsigned held1, held2;
static uint32_t rgb[RW * RH];

static void on_write(unsigned a, unsigned d) {
    if (!taps || a > 0xffff) return;
    const char *name = a == 0x5080 ? "scroll" : a <= 0x5007 ? "latch" : a >= 0x5040 && a <= 0x505f ? "snd"
                     : a >= 0x5060 && a <= 0x506f ? "spr2" : a >= 0x5070 && a <= 0x5077 ? "latch2" : NULL;
    if (name) mc_tap_at(taps, name, jr.frames, a, d, sched_epoch(), sched_now());
}

// ---- the console's picture, as the plugin draws it -------------------------------------------------
// Each VBLANK's state drawn as the cart draws a picture (jrpic_draw, 4 tile
// rows of a new maze at a time, then jrpic_sprites), and every Nth written
// out. There, the same state is also drawn again from nothing
// (jrpic_forget): the two must show the same once the scaled maze has
// caught up, or the picture drawn bit by bit has missed a change.
static arc_screen_t cscreen;
static arc_sprites_t csprites;
static uint32_t crgb[256 * 192];
static uint32_t console_differ, console_checked;
static void console_frame(uint32_t n, const jr_video_t *v, const jr_actors_t *act, bool out) {
    const bool caught_up = jrpic_draw(&cscreen, v, 4);
    jrpic_settle(&cscreen);            // (no lists here: a jump to another view arrives at once)
    static arc_sprite_t spr[ARC_SPR_MAX];
    uint32_t dropped = 0;
    arc_sprites_set(&cscreen, spr, jrpic_sprites(v, act, v->vram, spr, &dropped));
    if (!out) return;
    static uint8_t px[256 * 192], again[256 * 192];
    static arc_screen_t fresh;
    arc_screen_wanted(&cscreen, px);
    fresh = cscreen;
    jrpic_forget();
    if (jrpic_draw(&fresh, v, 36) && caught_up) {   // (a new maze still being scaled bit by bit: not yet)
        arc_screen_wanted(&fresh, again);
        console_checked++;
        if (memcmp(px, again, sizeof px)) {
            int k = 0, nd = 0;
            while (px[k] == again[k]) k++;
            for (int i = 0; i < 256 * 192; i++) nd += px[i] != again[i];
            if (console_differ++ < 8)
                fprintf(stderr, "model: the console's picture of frame %u isn't the one drawn from nothing (%d pixels, the first at %d,%d)\n",
                        (unsigned)n, nd, k % 256, k / 256);
        }
    }
    cscreen = fresh;
    for (int i = 0; i < 256 * 192; i++) crgb[i] = arc_tms_rgb[px[i] & 15];
    mc_pix(console, n, 256, 192, crgb);
}

static jr_video_t was;                  // the state at the VBLANK before
static jr_actors_t act_was, act_now;    // the game's actors at the VBLANK before was's (its sprites), and at was's
static void on_frame(void) {
    const uint32_t n = jr.frames;
    if (n > nframes) return;
    if (pix && n % pixevery == 0) {     // screen:pixels(): the bitmap drawn at the VBLANK before
        for (int i = 0; i < RW * RH; i++) rgb[i] = jr_rgb[jr_colour(pens[cur][i] >> 2, pens[cur][i] & 3)];
        mc_pix(pix, n, RW, RH, rgb);
    }
    if (console && n > 1) console_frame(n, &was, &act_was, pix && n % pixevery == 0);
    jr_video_t v;
    jr_video(&v);
    was = v;
    act_was = act_now;
    jra_take(&act_now, jr.ram);
    cur ^= 1;
    draw(pens[cur], &v);
    mc_begin(dump, "JRFR", n);
    mc_bytes(dump, jr.ram, 0x800);
    mc_bytes(dump, jr.ram + 0x800, 0x800);
    z80_regs_t r;
    z80_regs(0, &r);
    const uint16_t regs[8] = {r.pc, r.sp, r.af, r.bc, r.de, r.hl, r.ix, r.iy};
    for (int i = 0; i < 8; i++) mc_u16(dump, regs[i]);
    for (int i = 0; i < script.n; i++)
        if (script.ev[i].frame == n) {
            const char *nm = script.ev[i].name;
            if (!strcmp(nm, "p1")) held1 = mc_apply(held1, 0x2f, script.ev[i].value);
            else if (!strcmp(nm, "p2")) held2 = mc_apply(held2, 0x60, script.ev[i].value);
            else fprintf(stderr, "model: input %s?\n", nm);
        }
    jr_inputs((uint8_t)held1, (uint8_t)held2);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: model ROMDIR OUT [-frames N] [-script FILE] [-pixevery N] [-wav FILE] [-console] [-dsw HEX]\n");
        return 2;
    }
    const char *dir = argv[1], *out = argv[2], *script_path = NULL, *wav_path = NULL;
    int dsw = -1;
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "-frames") && i + 1 < argc) nframes = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "-script") && i + 1 < argc) script_path = argv[++i];
        else if (!strcmp(argv[i], "-pixevery") && i + 1 < argc) pixevery = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "-wav") && i + 1 < argc) wav_path = argv[++i];
        else if (!strcmp(argv[i], "-console")) console = stdout;     // (opened below)
        else if (!strcmp(argv[i], "-dsw") && i + 1 < argc) dsw = (int)strtol(argv[++i], NULL, 16);
        else {
            fprintf(stderr, "model: %s?\n", argv[i]);
            return 2;
        }
    }
    if (load_set(dir)) return 1;
    jr_decrypt();
    jr_gfx_decode(g2c, g2e);
    jr_palette_decode(p9e, p9f, p9p);
    if (mc_script_load(script_path, &script) != 0) {
        perror(script_path);
        return 1;
    }
    char path[2048];
    snprintf(path, sizeof path, "%s/model.dump", out);
    dump = fopen(path, "wb");
    snprintf(path, sizeof path, "%s/model.pix", out);
    pix = fopen(path, "wb");
    mc_pix_rot(path, 90, 0, 0);
    if (console) {
        snprintf(path, sizeof path, "%s/console.pix", out);
        console = fopen(path, "wb");
        if (!console) {
            perror(path);
            return 1;
        }
        {   // the picture's room as the cart leaves it: the ROM loader's scratch, 2e at its start
            uint32_t room;
            uint8_t *const sc = jrpic_scratch(&room);
            memset(sc, 0xA5, room);
            memcpy(sc, g2e, sizeof g2e);
        }
        jrpic_init();
        arc_screen_init(&cscreen);
        arc_screen_sprites(&cscreen, &csprites);
    }
    snprintf(path, sizeof path, "%s/model.taps", out);
    taps = fopen(path, "w");
    if (!dump || !pix || !taps) {
        perror(out);
        return 1;
    }
    FILE *wav = wav_path ? fopen(wav_path, "wb") : NULL;
    if (wav) fwrite("RIFF\0\0\0\0WAVEfmt \x10\0\0\0\x01\0\x01\0\0\xee\x02\0\0\xdc\x05\0\x02\0\x10\0data\0\0\0\0", 1, 44, wav);
    uint32_t wav_n = 0;
    jr_write_hook = on_write;
    jr_power_on(p7p, on_frame);
    if (dsw >= 0) jr.dsw = (uint8_t)dsw;    // (as the plugin's jrg_restart)
    uint64_t t = 0;
    while (jr.frames < nframes) {
        t += 3072;                      // a millisecond at a time
        jr_run_to(t);
        while (jr.snd.pos < jr.snd.synced) {   // the sound up to MAME's last update: its samples (sum / 384 at 192 kHz)
            int32_t s[2];
            wsg_run(&jr.snd, 1, s);
            if (!wav) continue;
            const int v = s[0] * 32767 / 384;
            const int16_t o = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            fwrite(&o, 2, 1, wav);
            wav_n++;
        }
    }
    fclose(dump);
    fclose(pix);
    fclose(taps);
    if (console) fclose(console);
    if (wav) {                          // (192,000 a second: the header's rate)
        uint32_t v = 36 + wav_n * 2;
        fseek(wav, 4, SEEK_SET);
        fwrite(&v, 4, 1, wav);
        v = wav_n * 2;
        fseek(wav, 40, SEEK_SET);
        fwrite(&v, 4, 1, wav);
        fclose(wav);
    }
    fprintf(stderr, "model: %u frames; watchdog %u; WSG late %u dropped %u\n", (unsigned)jr.frames, (unsigned)jr.wd_fired,
            (unsigned)jr.snd.late, (unsigned)jr.snd.dropped);
    if (console) {
        fprintf(stderr, "model: the console's picture drawn bit by bit is the one drawn from nothing in %u of %u\n",
                (unsigned)(console_checked - console_differ), (unsigned)console_checked);
        if (console_differ) return 1;
    }
    return 0;
}

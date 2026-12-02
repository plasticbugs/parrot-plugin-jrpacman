// restart.c -- jr_power_on() again is the board at power on: the settings
// page (keypad 3) starts the board again with its DIP switches changed
// (jrgame.c's jrg_restart), and a restart must leave nothing of the run
// before it. Not for the cart.
//
//   restart jrpacman.zip fresh|again OUT
//
// "fresh" powers the board on with DSW1 8d (5 lives, hard) and plays a
// coin, a start and the stick turned round; "again" powers it on with
// MAME's c9, plays a game for a while, then powers it on again with 8d
// and plays the same. Each writes a line a frame (the board's state's
// hash, the Z80's registers, the time, the sound's hash) to OUT: the two
// files must be the same.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "arcade/arcroms.h"
#include "jr.h"
#include "z80/z80.h"

static uint8_t p7p[0x100];

static uint32_t fnv(uint32_t h, const void *v, size_t n) {
    const uint8_t *p = v;
    while (n--) h = (h ^ *p++) * 16777619u;
    return h;
}

static void on_frame(void) {}

// a coin at 100, a start at 200, then the stick round the four ways
static void inputs(uint32_t n) {
    uint8_t p1 = 0, p2 = 0;
    if (n >= 100 && n < 106) p1 |= JR_P1_COIN;
    if (n >= 200 && n < 206) p2 |= JR_P2_START1;
    if (n >= 300) p1 |= (uint8_t)(1u << ((n / 70) & 3));
    jr_inputs(p1, p2);
}

static void play(FILE *out, uint32_t frames) {
    uint64_t t = 0;
    uint32_t snd = 2166136261u;
    for (uint32_t n = 1; n <= frames; n++) {
        inputs(n);
        while (jr.frames < n) {
            t += 3072;                  // a millisecond at a time, as test/model's
            jr_run_to(t);
            while (jr.snd.pos < jr.snd.synced) {
                int32_t s[2];
                wsg_run(&jr.snd, 1, s);
                snd = fnv(snd, s, sizeof s);
            }
        }
        uint32_t h = fnv(2166136261u, jr.ram, sizeof jr.ram);
        h = fnv(h, jr.spr2, sizeof jr.spr2);
        const uint8_t misc[] = {jr.scroll, jr.latch1, jr.latch2, jr.vector, jr.irq_mask, jr.wd_counter};
        h = fnv(h, misc, sizeof misc);
        z80_regs_t r;
        memset(&r, 0, sizeof r);        // (the hash takes its padding too)
        z80_regs(0, &r);
        h = fnv(h, &r, sizeof r);
        if (out) fprintf(out, "%u %08x %08x %llu\n", n, h, snd, (unsigned long long)jr_now());
    }
}

int main(int argc, char **argv) {
    if (argc != 4 || (strcmp(argv[2], "fresh") && strcmp(argv[2], "again"))) {
        fprintf(stderr, "usage: restart jrpacman.zip fresh|again OUT\n");
        return 2;
    }
    FILE *z = fopen(argv[1], "rb");
    if (!z) { perror(argv[1]); return 2; }
    static uint8_t zip[0x40000];
    const uint32_t zn = (uint32_t)fread(zip, 1, sizeof zip, z);
    fclose(z);
    // the program and the waveforms (jrgame.c's list; the rest is the picture's)
    arc_rom_t roms[] = {
        {"jr.pac-man_8d_11-9-83.8d", 0x2000, 0xe3fa972e, jr_rom_lo},
        {"jr.pac-man_8e_11-9-83.8e", 0x2000, 0xec889e94, jr_rom_lo + 0x2000},
        {"jr.pac-man_8h_11-9-83.8h", 0x2000, 0x35f1fc6e, jr_rom_hi},
        {"jr.pac-man_8j_11-9-83.8j", 0x2000, 0x9737099e, jr_rom_hi + 0x2000},
        {"jr.pac-man_8k_11-9-83.8k", 0x2000, 0x5252dd97, jr_rom_hi + 0x4000},
        {"a290-27axv-dxhd.7p", 0x100, 0xa9cc86bf, p7p},
    };
    const int nroms = (int)(sizeof roms / sizeof roms[0]);
    static uint8_t buf[0x10000];
    if (arc_roms_take_mem(zip, zn, roms, nroms, 0, buf, sizeof buf) != ARC_ROMS_ALL(nroms)) {
        fprintf(stderr, "restart: ROMs missing from %s\n", argv[1]);
        return 2;
    }
    jr_decrypt();                       // once, as jrg_start: the restart keeps the program as it is
    FILE *out = fopen(argv[3], "w");
    if (!out) { perror(argv[3]); return 2; }
    jr_inputs(0, 0);
    if (!strcmp(argv[2], "fresh")) {
        jr_power_on(p7p, on_frame);
        jr.dsw = 0x8d;
    } else {
        jr_power_on(p7p, on_frame);     // (jr_power_on's own: MAME's c9)
        play(NULL, 3000);               // a game, under way
        jr_inputs(0, 0);
        jr_power_on(p7p, on_frame);     // (the plugin's page_back: jrg_restart)
        jr.dsw = 0x8d;
    }
    play(out, 3600);
    fclose(out);
    printf("restart %s: 3600 frames, the board at %llu cycles\n", argv[2], (unsigned long long)jr_now());
    return 0;
}

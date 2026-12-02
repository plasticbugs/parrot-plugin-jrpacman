// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
//
// jr.c -- Jr. Pac-Man's board as MAME 0.288 runs it (jr.h). From MAME's
// src/mame/pacman/jrpacman.cpp (the map, the latches, the decryption
// table by David Caldwell) and pacman.cpp (the machine: the Z80's clock,
// the VBLANK interrupt and its mask, the vector from OUT (0), the
// watchdog of 16 VBLANKs, the screen, the WSG).
//
// Ported by the Parrot Cart contributors. MAME's license is BSD-3-Clause.
#include <string.h>

#include "jr.h"
#include "sched/sched.h"
#include "z80/z80.h"

jr_t jr;
uint8_t jr_rom_lo[0x4000], jr_rom_hi[0x6000];
static uint8_t zero_page[256], sink_page[256];   // unmapped reads give 0; ROM and unmapped writes go nowhere
#ifdef JR_WRITE_HOOK
void (*jr_write_hook)(unsigned addr, unsigned data);
#endif

static uint8_t jr_rd(uint16_t a);
static void jr_wr(uint16_t a, uint8_t d);
static void jr_out(uint16_t port, uint8_t d);
static int jr_irq_vector(void);

#define Z80_CPUS 1
#define Z80_RD(cpu, a) jr_rd(a)
#define Z80_WR(cpu, a, d) jr_wr(a, d)
#define Z80_OUT(cpu, port, d) jr_out(port, d)
#define Z80_IRQ_VECTOR(cpu) jr_irq_vector()
#include "z80/z80.c"

enum { D_MAIN, D_N };
enum { L_IRQ, L_N };
#define SCHED_CPUS D_N
#define SCHED_LINES L_N
#define SCHED_TIMERS 8
#define SCHED_RUN(d, n) z80_run(0, (n))
#define SCHED_ABORT(d) z80_abort(0)
#define SCHED_DONE(d) z80_done(0)
#define SCHED_RESET(d) z80_reset(0)
#include "sched/sched.c"

static sched_screen_t screen;
static int tm_snd;
static void (*frame_cb)(void);

uint64_t jr_wsg_now(void) {
    const sched_time_t t = sched_now();
    return t == 0 && sched_epoch() == 0 ? WSG_TIME_ZERO : sched_ticks(t, jr.snd.rate);
}
uint64_t jr_now(void) { return sched_ticks(sched_now(), JR_HZ); }

// ---- the latches: write_d0, a callback when a bit changes ------------------------------------
static void latch1_out(int bit, int state) {
    switch (bit) {
    case 0:                             // irq_mask_w
        jr.irq_mask = state;
        if (!state) sched_set_input(L_IRQ, SCHED_CLEAR_LINE);
        break;
    case 1: wsg_enable(&jr.snd, state); break;   // sound_enable_w
    default: break;                     // Q3 flip screen (kept in latch1), Q7 the coin counter
    }
}
static void latch1_write(int bit, int d) {
    if (((jr.latch1 >> bit) & 1) == d) return;
    jr.latch1 = (uint8_t)((jr.latch1 & ~(1u << bit)) | ((unsigned)d << bit));
    latch1_out(bit, d);
}
static void latch2_write(int bit, int d) {   // the banks and the priority: the picture reads them
    jr.latch2 = (uint8_t)((jr.latch2 & ~(1u << bit)) | ((unsigned)d << bit));
}

// ---- the bus -------------------------------------------------------------------------------------
static uint8_t jr_rd(uint16_t a) {
    if ((a >> 8) != 0x50) return 0;
    const unsigned o = a & 0xff;
    return o < 0x40 ? jr.in_p1 : o < 0x80 ? jr.in_p2 : o < 0xc0 ? jr.dsw : 0;
}
static void jr_wr(uint16_t a, uint8_t d) {
    if ((a >> 8) != 0x50) return;
#ifdef JR_WRITE_HOOK
    if (jr_write_hook) jr_write_hook(a, d);
#endif
    const unsigned o = a & 0xff;
    if (o < 0x08) latch1_write((int)o, d & 1);
    else if (o < 0x40) return;
    else if (o < 0x60) wsg_write(&jr.snd, jr_wsg_now(), (int)(o - 0x40), d);   // pacman_sound_w
    else if (o < 0x70) jr.spr2[o - 0x60] = d;
    else if (o < 0x78) latch2_write((int)(o - 0x70), d & 1);
    else if (o == 0x80) jr.scroll = d;
    else if (o == 0xc0) jr.wd_counter = 16;     // the watchdog's reset_w
}
static void jr_out(uint16_t port, uint8_t d) {
#ifdef JR_WRITE_HOOK
    if (jr_write_hook) jr_write_hook(0x10000u | (port & 0xff), d);
#endif
    if ((port & 0xff) == 0) jr.vector = d;      // pacman_interrupt_vector_w
}
static int jr_irq_vector(void) {        // interrupt_vector_r; the line stays asserted
    sched_irq_ack(L_IRQ);
    return jr.vector;
}
static void set_irq(int state) { z80_set_irq(0, state); }

// ---- the timers --------------------------------------------------------------------------------
static void tm_snd_cb(int param) {      // the sound manager's update, every 1/50 s
    (void)param;
    wsg_update(&jr.snd, jr_wsg_now());
}
static void on_frame(void) {
    jr.frames++;
    if (frame_cb) frame_cb();
}
static void on_vblank(int state) {
    if (!state) return;
    if (--jr.wd_counter == 0) {         // the watchdog's VBLANK callback first (MAME would reset)
        jr.wd_fired++;
        jr.wd_counter = 16;
    }
    if (jr.irq_mask) sched_set_input(L_IRQ, SCHED_ASSERT_LINE);   // vblank_irq
}

// ---- power on ----------------------------------------------------------------------------------
void jr_decrypt(void) {
    static const struct { uint16_t count; uint8_t value; } table[] = {
        {0x00C1, 0x00}, {0x0002, 0x80}, {0x0004, 0x00}, {0x0006, 0x80}, {0x0003, 0x00}, {0x0002, 0x80}, {0x0009, 0x00},
        {0x0004, 0x80}, {0x9968, 0x00}, {0x0001, 0x80}, {0x0002, 0x00}, {0x0001, 0x80}, {0x0009, 0x00}, {0x0002, 0x80},
        {0x0009, 0x00}, {0x0001, 0x80}, {0x00AF, 0x00}, {0x000E, 0x04}, {0x0002, 0x00}, {0x0004, 0x04}, {0x001E, 0x00},
        {0x0001, 0x80}, {0x0002, 0x00}, {0x0001, 0x80}, {0x0002, 0x00}, {0x0002, 0x80}, {0x0009, 0x00}, {0x0002, 0x80},
        {0x0009, 0x00}, {0x0002, 0x80}, {0x0083, 0x00}, {0x0001, 0x04}, {0x0001, 0x01}, {0x0001, 0x00}, {0x0002, 0x05},
        {0x0001, 0x00}, {0x0003, 0x04}, {0x0003, 0x01}, {0x0002, 0x00}, {0x0001, 0x04}, {0x0003, 0x01}, {0x0003, 0x00},
        {0x0003, 0x04}, {0x0001, 0x01}, {0x002E, 0x00}, {0x0078, 0x01}, {0x0001, 0x04}, {0x0001, 0x05}, {0x0001, 0x00},
        {0x0001, 0x01}, {0x0001, 0x04}, {0x0002, 0x00}, {0x0001, 0x01}, {0x0001, 0x04}, {0x0002, 0x00}, {0x0001, 0x01},
        {0x0001, 0x04}, {0x0002, 0x00}, {0x0001, 0x01}, {0x0001, 0x04}, {0x0001, 0x05}, {0x0001, 0x00}, {0x0001, 0x01},
        {0x0001, 0x04}, {0x0002, 0x00}, {0x0001, 0x01}, {0x0001, 0x04}, {0x0002, 0x00}, {0x0001, 0x01}, {0x0001, 0x04},
        {0x0001, 0x05}, {0x0001, 0x00}, {0x01B0, 0x01}, {0x0001, 0x00}, {0x0002, 0x01}, {0x00AD, 0x00}, {0x0031, 0x01},
        {0x005C, 0x00}, {0x0005, 0x01}, {0x604E, 0x00},
    };
    uint32_t a = 0;
    for (size_t i = 0; i < sizeof table / sizeof table[0]; i++)
        for (unsigned j = 0; j < table[i].count; j++, a++) {
            if (!table[i].value) continue;
            if (a < 0x4000) jr_rom_lo[a] ^= table[i].value;
            else if (a >= 0x8000 && a < 0xe000) jr_rom_hi[a - 0x8000] ^= table[i].value;
        }
}

void jr_power_on(const uint8_t *wave_prom, void (*frame)(void)) {
    const uint8_t ip1 = jr.in_p1, ip2 = jr.in_p2;
    memset(&jr, 0, sizeof jr);
    jr.in_p1 = ip1 ? ip1 : 0xff;
    jr.in_p2 = ip2 ? ip2 : 0xff;
    jr.dsw = 0xc9;                      // MAME's defaults (jr.h)
    frame_cb = frame;
    sched_init();
    for (int p = 0; p < 256; p++) {
        z80_rd_page[0][p] = zero_page;
        z80_wr_page[0][p] = sink_page;
    }
    for (int p = 0; p < 0x40; p++) z80_rd_page[0][p] = jr_rom_lo + (p << 8);
    for (int p = 0; p < 0x60; p++) z80_rd_page[0][0x80 + p] = jr_rom_hi + (p << 8);
    for (int p = 0; p < 0x10; p++) z80_rd_page[0][0x40 + p] = z80_wr_page[0][0x40 + p] = jr.ram + (p << 8);
    z80_rd_page[0][0x50] = z80_wr_page[0][0x50] = NULL;
    z80_start(0);
    sched_cpu(D_MAIN, JR_HZ, 1, 1);
    sched_line(L_IRQ, D_MAIN, SCHED_LINE_NORMAL, 0xff, set_irq);
    wsg_init(&jr.snd, WSG_3VOICE, 96000, wave_prom);

    // the timers in MAME's order: the sound manager's, then the screen's
    tm_snd = sched_timer_alloc(tm_snd_cb);
    sched_timer_adjust(tm_snd, SCHED_HZ(50), 0, SCHED_HZ(50));
    sched_screen_raw(&screen, 18432000 / 3, 384, 0, 288, 264, 0, 224);
    sched_screen_start(&screen, on_frame, on_vblank);

    // the machine's reset in device order: the Z80, the watchdog, then the
    // two latches (each output from 1 to 0: the IRQ masked, the sound off)
    sched_reset_cpu(D_MAIN);
    z80_reset(0);
    jr.wd_counter = 16;
    jr.latch1 = 0xff;
    for (int b = 0; b < 8; b++) {
        jr.latch1 &= (uint8_t)~(1u << b);
        latch1_out(b, 0);
    }
    jr.latch2 = 0;
}

void jr_run_to(uint64_t cycle) { sched_run_to(cycle, JR_HZ); }

void jr_video(jr_video_t *v) {
    memcpy(v->vram, jr.ram, sizeof v->vram);
    memcpy(v->spr, jr.ram + 0xff0, sizeof v->spr);
    memcpy(v->spr2, jr.spr2, sizeof v->spr2);
    v->scroll = jr.scroll;
    v->latch2 = jr.latch2;
    v->flip = (uint8_t)((jr.latch1 >> 3) & 1);
}

void jr_inputs(uint8_t p1, uint8_t p2) {
    jr.in_p1 = (uint8_t)~(p1 & 0x2f);   // the rack test switch off, coins 2 and 3 never
    jr.in_p2 = (uint8_t)~(p2 & 0x60);   // the service switch off, an upright cabinet
}

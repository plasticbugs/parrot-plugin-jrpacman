// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
//
// jr.h -- Jr. Pac-Man's board as MAME 0.288 runs it (src/mame/pacman/
// jrpacman.cpp and pacman.cpp, by Nicola Salmoria): the Z80 on lib/z80,
// MAME's scheduler and screen timing on lib/sched, the 3-voice WSG on
// lib/wsg, the two 74LS259 latches, the watchdog and the inputs. It builds
// for the cart and for the Mac (test/model), which compares it with MAME.
//
// Ported by the Parrot Cart contributors. MAME's license is BSD-3-Clause.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "wsg/wsg.h"

#define JR_HZ 3072000u                  // the Z80: 18.432 MHz / 6

// What the picture is made from, as the board has it at a VBLANK's start
// (MAME draws the whole screen then).
typedef struct {
    uint8_t vram[0x800];                // 4000-47FF: tiles, and the rows' colours
    uint8_t spr[16];                    // 4FF0-4FFF: each sprite's code and flips, then its colour
    uint8_t spr2[16];                   // 5060-506F: each sprite's place
    uint8_t scroll;                     // 5080
    uint8_t latch2;                     // 5070-5077: Q0 palette bank, Q1 colour table bank, Q3 the tiles over the sprites, Q4 tile bank, Q5 sprite bank
    uint8_t flip;                       // latch 1's Q3
} jr_video_t;

// latch2's outputs
#define JR_PALBANK   0x01
#define JR_CTBANK    0x02
#define JR_BGPRI     0x08
#define JR_CHARBANK  0x10
#define JR_SPRBANK   0x20

typedef struct {
    uint8_t ram[0x1000];                // 4000-4FFF: video RAM, work RAM, sprite RAM
    uint8_t spr2[16];
    uint8_t scroll;
    uint8_t latch1, latch2;             // the LS259s' outputs
    uint8_t vector;                     // OUT (0): the interrupt vector
    bool irq_mask;
    uint8_t wd_counter;                 // the watchdog: 16 VBLANKs
    uint32_t wd_fired;                  // times it would have reset the board (should stay 0)
    uint8_t in_p1, in_p2, dsw;          // the ports as the game reads them (active low)
    uint32_t frames;                    // VBLANKs since power on
    wsg_t snd;
} jr_t;

extern jr_t jr;
// the decrypted program: 0000-3FFF and 8000-DFFF
extern uint8_t jr_rom_lo[0x4000], jr_rom_hi[0x6000];

// After the ROMs are in jr_rom_lo and jr_rom_hi as the chips have them:
// the encryption PALs' XOR, as MAME's init_jrpacman applies it.
void jr_decrypt(void);

// Power on (the waveform PROM, 256 bytes), then MAME's reset. frame() is
// called at each VBLANK's start, where MAME draws the screen and runs its
// frame_done hooks, after jr.frames has counted it.
void jr_power_on(const uint8_t *wave_prom, void (*frame)(void));

// Run the board until its time is `cycle` Z80 cycles from power on.
void jr_run_to(uint64_t cycle);
// the board's time now, in Z80 cycles from power on
uint64_t jr_now(void);
// MAME's sample index at the board's time now, for the WSG (lib/wsg)
uint64_t jr_wsg_now(void);

// The picture's state now (at a VBLANK's start: what MAME draws).
void jr_video(jr_video_t *v);

// Inputs, as MAME's ports have them (pressed = 0): the stick, the coins and
// the starts. MAME's default DIP switches: 1 coin 1 credit, 3 lives, a
// bonus at 10,000, normal difficulty, an upright cabinet.
#define JR_P1_UP     0x01
#define JR_P1_LEFT   0x02
#define JR_P1_RIGHT  0x04
#define JR_P1_DOWN   0x08
#define JR_P1_COIN   0x20
#define JR_P2_START1 0x20
#define JR_P2_START2 0x40
void jr_inputs(uint8_t p1_pressed, uint8_t p2_pressed);

// For the Mac's tests: every write to the I/O page (5000-50FF) and OUT,
// with MAME's time for it (sched's epoch seconds and attoseconds).
#ifdef JR_WRITE_HOOK
extern void (*jr_write_hook)(unsigned addr, unsigned data);
#endif

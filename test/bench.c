// SPDX-License-Identifier: MIT
// test/bench.c -- the cart's time for each list of Jr. Pac-Man, with
// tools/armcount (docs/testing.md, "Fast enough on the cart"). The same
// code as the plugin's (src/jrgame.c) and the same build flags: the board,
// the picture and the sound chip -O3 -fno-data-sections, the rest -O2.
// The inputs are test/game.script's (below). Needs MAME's jrpacman.zip.
//
//   tools/armcount/build.sh $TMPDIR/bench.elf test/bench.c src/jrgame.c src/jrgfx.c src/jractors.c \
//       lib/resnet/resnet.c lib/scalen/scalen.c lib/arcade/arc*.c sdk/firmware/revc/sdk/swzip.c \
//       sdk/firmware/revc/sdk/cvscale.c --hot src/jr.c src/jrpic.c src/jrwhole.c lib/wsg/wsg.c -- -Isrc \
//       -DZ80_NO_TRACE -DARC_ROMS_NO_CARD
// (one command, on four lines here; add -DJRPIC_VIEWS=1 for 0.1.1's views)
//   ~/armcount-venv/bin/python3 tools/armcount/armcount.py $TMPDIR/bench.elf \
//       --load bench_data=jrpacman.zip --lists 2400 --from 2
#include <stdint.h>
#include <string.h>

#include "benchclock.h"
#include "jr.h"
#include "jrgame.h"
#include "jrpic.h"

uint8_t bench_data[64 * 1024];
static uint8_t list[16384];
static uint32_t lists;
volatile uint32_t bench_sink;

// test/game.script's inputs (test/run.sh's jrpacman-roms), by the list:
// a coin at 8 s, 1 PLAYER at 9 s, then the stick turned every 1.7 s from
// 14 s, which has Jr. run across the maze and the view jump
static void bench_list(void) {
    static const uint8_t dirs[] = {JR_P1_LEFT, JR_P1_UP, JR_P1_LEFT, JR_P1_DOWN, JR_P1_RIGHT, JR_P1_DOWN, JR_P1_RIGHT, JR_P1_UP,
                                   JR_P1_LEFT, JR_P1_UP, JR_P1_RIGHT, JR_P1_DOWN, JR_P1_LEFT, JR_P1_UP, JR_P1_RIGHT};
    lists++;
    const uint32_t ms = (uint32_t)((uint64_t)lists * 1000u * 100u / 5992u);   // 59.92 lists a second
    uint8_t p1 = 0, p2 = 0;
    if (ms >= 8000 && ms < 8150) p1 |= JR_P1_COIN;
    if (ms >= 9000 && ms < 9150) p2 |= JR_P2_START1;
    if (ms >= 14000) {
        uint32_t k = (ms - 14000) / 1700;
        p1 |= dirs[k < 14 ? k : 14];
    }
    bench_sink += (uint32_t)jrg_list(list, p1, p2);
}

#ifdef BENCH_HOST
#include <stdio.h>
#include <stdlib.h>
void bench_mark(void) {
    static uint32_t limit, t0;
    if (!limit) {
        const char *n = getenv("BENCH_LISTS");
        limit = n && atoi(n) > 0 ? (uint32_t)atoi(n) : 600;
        t0 = bench_us();
    }
    if (lists >= limit) {
        printf("%u lists in %u ms on this computer, %u pictures, %u dropped, watchdog %u\n", (unsigned)lists,
               (unsigned)((bench_us() - t0) / 1000), (unsigned)jrg_run.pictures, (unsigned)jrg_dropped, (unsigned)jr.wd_fired);
        exit(0);
    }
}
#else
void __attribute__((noinline)) bench_mark(void) { __asm volatile("" ::: "memory"); }
#endif

int main(void) {
    bench_load(bench_data, sizeof bench_data);
    jrg_screen_init();
    uint32_t room;
    uint8_t *scratch = jrpic_scratch(&room);
    jrg_roms_place(scratch);
    const uint32_t size = arc_zip_size(bench_data, sizeof bench_data);
    const uint32_t found = arc_roms_take_mem(bench_data, size, jrg_roms, JRG_NROMS, 0, scratch + JRG_SCRATCH_ROM,
                                             room - JRG_SCRATCH_ROM);
    if (found != ARC_ROMS_ALL(JRG_NROMS)) for (;;) {}
    jrg_start();
    for (;;) {
        bench_list();
        bench_mark();
    }
}

#ifndef BENCH_HOST
extern uint32_t __stack_top;
void __attribute__((naked, noreturn)) _start(void) {
    __asm volatile("ldr sp, =__stack_top\n bl main\n b .");
}
void *_sbrk(int n) { (void)n; return (void *)-1; }
#endif

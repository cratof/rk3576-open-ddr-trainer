/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * Time base of the payload: timer_ticks() and udelay(), on the ARM generic counter (CNTPCT_EL0).
 *
 * On this SoC that counter does not run by itself: it shows the count of the HPTIMER block (TRM part 1
 * chapter 16, base 0x27400000; soc.h has it as STIMER_BASE, U-Boot's name), which firmware must start.
 * timer_init() does that right after the console is up. timer_ticks() and udelay() must not be used before
 * it: with the counter stopped udelay() would never return. For the same reason trainer_main() calls
 * timer_runs() before anything waits on the counter, and gives up if the counter does not count.
 *
 * The counter is taken to run at 24 MHz (TICKS_PER_S and its relatives in io.h). The TRM's reset values
 * agree: PMU1CRU_CLKSEL_CON11 has the oscillator as clk_hptimer_src, divided by 1, and the payload does not
 * change that register. The rate is not measured.
 */
#include "io.h"
#include "soc.h"

/* Register offsets from STIMER_BASE, with the TRM's names. */
#define HPTIMER_CTRL		0x04	/* write-mask. [2:1] timer_mode and bit 3 count_mode are not written */
#define  HPTIMER_CTRL_TIMER_EN		(1u << 0)
#define HPTIMER_LOAD_COUNT0	0x14	/* the count at which the timer starts again from 0: low word */
#define HPTIMER_LOAD_COUNT1	0x18	/* high word */

/*
 * Start the counter unless it already runs, and tell later software its rate.
 *
 * These are the steps of rockchip_stimer_init() in U-Boot's arch/arm/mach-rockchip/rk3576/rk3576.c: load
 * the largest count, then enable. The flow in TRM 16.5.2 has two steps before them, disabling the timer and
 * choosing its modes; they are left out, so the modes are whatever HPTIMER_CTRL holds, which after reset is
 * 0: the normal timer, free-running.
 *
 * CNTFRQ_EL0 does not set anything in hardware. It is a register that only EL3 can write and in which later
 * software can read how fast the counter runs.
 */
void timer_init(void)
{
	if (!(rd32(STIMER_BASE + HPTIMER_CTRL) & HPTIMER_CTRL_TIMER_EN)) {
		wr32(STIMER_BASE + HPTIMER_LOAD_COUNT0, 0xffffffff);
		wr32(STIMER_BASE + HPTIMER_LOAD_COUNT1, 0xffffffff);
		wr_masked(STIMER_BASE + HPTIMER_CTRL, HPTIMER_CTRL_TIMER_EN, HPTIMER_CTRL_TIMER_EN);
	}
	sysreg_wr(cntfrq_el0, TICKS_PER_S);
}

/* The counter: TICKS_PER_S ticks in a second. With the count loaded above it does not wrap in practice. */
uint64_t timer_ticks(void)
{
	return sysreg_rd(cntpct_el0);
}

/*
 * How many more reads after its first one timer_runs() allows the counter for a step. The counter need not
 * count from the moment of the enable: with HPTIMER_CTRL.hp_init_mode = 0, the reset value, which
 * timer_init() leaves alone, the fast counter starts together with the slow one, and that one counts the
 * 32 kHz clock (TRM part 1, HPTIMER_CTRL and 16.5.1). One period of that clock is about 31 us. The bound is
 * far above that: with the instruction cache off, as it is at the call on the boards tested, the similar
 * loop of speed_test() in main.c runs about 1200 times per millisecond, which puts the bound near one
 * second. With the cache on the reads come faster, by how much is not measured; even at one read per CPU
 * cycle a million of them would last several periods of the 32 kHz clock.
 */
#define TIMER_START_READS	1000000

/*
 * Check that the counter counts: read it once, then again until the value differs from that first one.
 * Returns which of the later reads saw the difference, counted from 1, or 0 if the value is still the same
 * after TIMER_START_READS of them. On a counter that already runs the result is 1 as long as two reads are
 * more than one tick (42 ns) apart, which they are with the instruction cache off; with faster reads it can
 * be a few more. The loop is bounded by a number of reads and not by a time, so it also ends when the
 * counter stands still, which is the case it is for. It says nothing about the rate of the counter.
 */
uint32_t timer_runs(void)
{
	uint64_t first = timer_ticks();

	for (uint32_t n = 1; n <= TIMER_START_READS; n++)
		if (timer_ticks() != first)
			return n;
	return 0;
}

/* Busy-wait for at least us microseconds. */
void udelay(uint32_t us)
{
	uint64_t end = timer_ticks() + (uint64_t)us * TICKS_PER_US;

	while (timer_ticks() < end)
		;
}

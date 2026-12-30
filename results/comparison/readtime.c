/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * Read-time test: how long does one read from the DRAM take after a DDR trainer has finished, and how much of
 * that comes from the power-saving settings the trainer left on?
 *
 * It is a second loader stage, built like the retention check: put this file in place of
 * tools/rock4d/ret472/main.c, `make ret472`, and pack build/ret472.bin behind a trainer with tools/mkldr.py.
 * It switches the instruction cache on; the data cache and the MMU stay off. So every data read goes to the
 * DRAM and the code does not. The measuring loop keeps everything in registers, because the stack is DRAM too.
 *
 * A series times 20000 rounds of "wait, then read one word at a pseudo-random address in 256 MB", once with
 * the read and once without, for three lengths of the wait. The difference is the time of the reads.
 * The series is run with the settings as the trainer left them. If automatic power-down is on (PWRCTL is not
 * 0, as after the vendor trainer), it is repeated with power-down off, then also with the automatic gating of
 * the controller's AXI clocks off, then with the other clock gates of DDR_GRF_CHx_CON1 off, and last with
 * power-down on again and the gates off. Every line starts with PD472; README.md explains the numbers.
 */
#include "io.h"
#include "soc.h"
#include "ddrctl.h"

#define BASE	(DRAM_BASE + 0x10000000ul)
#define N	20000

/* N rounds of: SPIN empty iterations, then one read at a pseudo-random address in 256 MB (or none). Ticks. */
static uint64_t run(uint32_t spin, int do_read)
{
	uint32_t l = 0xace1u;
	uint64_t sum = 0, t0 = timer_ticks();

	for (uint32_t i = 0; i < N; i++) {
		l = l * 1664525u + 1013904223u;
		uint64_t a = BASE + ((l >> 4) & 0x0ffffff8u);
		for (uint32_t k = 0; k < spin; k++)
			__asm__ volatile("nop");
		if (do_read)
			sum += *(volatile uint64_t *)a;
		else
			sum += a;
		__asm__ volatile("" : : "r"(sum));
	}
	return timer_ticks() - t0;
}

static void series(const char *what)
{
	static const uint32_t spins[] = { 0, 64, 1024 };

	print("PD472 %s: PWRCTL %x %x\n", what, rd32(DDRCTL0_BASE + PWRCTL), rd32(DDRCTL1_BASE + PWRCTL));
	for (unsigned s = 0; s < sizeof(spins) / sizeof(spins[0]); s++)
		for (int rep = 0; rep < 3; rep++) {
			uint32_t base = (uint32_t)run(spins[s], 0), rd = (uint32_t)run(spins[s], 1);

			print("PD472 %s spin %u: ticks without read %u, with read %u\n", what, spins[s], base, rd);
		}
}

void main472(void)
{
	uint32_t p0, p1;

	/* instruction cache on (SCTLR_EL3.I); the vendor trainer returns with it off */
	__asm__ volatile("ic iallu; isb");
	sysreg_wr(sctlr_el3, sysreg_rd(sctlr_el3) | 1u << 12);
	print("PD472 sctlr_el3 %x, HWLPCTL %x, DFILPCFG0 %x\n", (uint32_t)sysreg_rd(sctlr_el3),
	      rd32(DDRCTL0_BASE + HWLPCTL), rd32(DDRCTL0_BASE + DFILPCFG0));
	p0 = rd32(DDRCTL0_BASE + PWRCTL);
	p1 = rd32(DDRCTL1_BASE + PWRCTL);
	series("as-left");
	if (p0 | p1) {
		wr32(DDRCTL0_BASE + PWRCTL, 0);
		wr32(DDRCTL1_BASE + PWRCTL, 0);
		udelay(1000);
		series("pd-off");
		/* DDR_GRF_CHx_CON0 [12:8] ddrctl_axi_cg_en: automatic gating of the controller's AXI port clocks */
		print("PD472 GRF CON0 %x %x, CON1 %x %x\n", rd32(DDR_GRF_BASE), rd32(DDR_GRF_BASE + 0x100),
		      rd32(DDR_GRF_BASE + 4), rd32(DDR_GRF_BASE + 0x104));
		wr32(DDR_GRF_BASE + 0x000, 0x1f000000);
		wr32(DDR_GRF_BASE + 0x100, 0x1f000000);
		udelay(1000);
		series("pd-off-axi-gate-off");
		/* DDR_GRF_CHx_CON1 bits 6, 5, 2, 1: further clock gate enables */
		wr32(DDR_GRF_BASE + 0x004, 0x00660000);
		wr32(DDR_GRF_BASE + 0x104, 0x00660000);
		udelay(1000);
		series("pd-off-all-gates-off");
		/* and power-down back on, with the gates off */
		wr32(DDRCTL0_BASE + PWRCTL, p0);
		wr32(DDRCTL1_BASE + PWRCTL, p1);
		udelay(1000);
		series("pd-on-all-gates-off");
	} else {
		series("again");
	}
	print("PD472 done\n");
	uart_flush();
}

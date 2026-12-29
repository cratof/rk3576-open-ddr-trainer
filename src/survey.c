/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * Read-only survey: prints the first words of every DDR-related block as the boot ROM leaves them.
 *
 * trainer_main() calls it once the console and the timer work and before lp5_init() writes the first
 * register, so every log starts with the state the trainer found. Nothing is written. The reads go through
 * probe_rd32() (exc.c): a block that does not answer shows as "fault" in its line and the run goes on.
 * The base addresses are in soc.h.
 */
#include "io.h"
#include "soc.h"

static const struct {
	const char *name;
	uint32_t base;
} blocks[] = {
	/* PMU1_GRF_OS_REG0..7: OS_REG2 and OS_REG3 get the description of the memory at the hand-over */
	{ "pmu1_grf os_reg", PMU1_GRF_OS_REG(0) },
	{ "ddr_grf", DDR_GRF_BASE },
	{ "ddr0_cru", DDR0_CRU_BASE },
	{ "ddr1_cru", DDR1_CRU_BASE },
	{ "ddr_firewall", DDR_FIREWALL_BASE },
	{ "ddrctl0", DDRCTL0_BASE },
	{ "ddrctl1", DDRCTL1_BASE },
	{ "ddrphy0", DDRPHY0_BASE },
	{ "ddrphy1", DDRPHY1_BASE },
};

#define WORDS 8		/* 32-bit words read from the start of each block */

/* Print the first WORDS words of every block in blocks[], or "fault" where a block does not answer. */
void survey(void)
{
	print("survey: first %u words of each block, read-only\n", WORDS);
	for (unsigned b = 0; b < sizeof(blocks) / sizeof(blocks[0]); b++) {
		print("  %s @%08x:", blocks[b].name, blocks[b].base);
		uart_flush();		/* if a read hangs the bus, the log shows where */
		for (unsigned i = 0; i < WORDS; i++) {
			uint32_t v;

			/* After a fault the rest of the block is skipped. */
			if (probe_rd32(blocks[b].base + 4 * i, &v)) {
				print(" fault");
				break;
			}
			print(" %08x", v);
		}
		print("\n");
	}
}

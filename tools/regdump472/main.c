/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * Register dump without a debug probe: what `tools/run.py --dump` reads over SWD, printed on the console.
 *
 * It is the second stage of a loader. The boot ROM loads it into the DRAM and starts it after the first
 * stage, the trainer, has returned; the trainer can be ours or Rockchip's. It prints every documented DDR
 * register (the list of tools/trm.py, as tables in the generated regs.h): one line
 *     REG <instance> <offset> <value>
 * each, all hex but the instance, which counts the instances in the order of regs.h. Then the two words the
 * trainer handed over in PMU1_GRF OS_REG2 and OS_REG3, and "REGDUMP done". parse.py turns a console log
 * into the regs.json of `tools/run.py --dump`.
 *
 * Start code and link script are those of tools/rock4d/ret472; print() is the payload's (src/uart.c), used
 * as the first stage left the console. `make regdump472` builds it; the comment at that rule in the Makefile
 * says how it gets into a loader.
 */
#include "io.h"
#include "soc.h"
#include "regs.h"

void main472(void)
{
	print("REGDUMP start\n");
	for (uint32_t i = 0; i < sizeof(insts) / sizeof(insts[0]); i++)
		for (uint32_t k = 0; k < insts[i].n; k++)
			print("REG %u %x %x\n", i, insts[i].off[k], rd32(insts[i].base + insts[i].off[k]));
	print("OSREG %x %x\n", rd32(PMU1_GRF_OS_REG(2)), rd32(PMU1_GRF_OS_REG(3)));
	print("REGDUMP done\n");
	uart_flush();
}

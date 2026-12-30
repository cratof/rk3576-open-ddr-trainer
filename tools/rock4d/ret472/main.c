/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * Stand-alone retention check: does the memory keep its data for 30 s after a DDR trainer has finished?
 *
 * It is the second stage of a loader. The boot ROM loads it into the DRAM and starts it (link.ld, start.S)
 * after the first stage, the trainer, has returned; the trainer can be ours or Rockchip's. It writes a
 * pattern to 256 MB, verifies it, waits 30 s without touching the memory and verifies again. Each verify
 * prints one line that starts with RET472; tools/rock4d/xplant.py shows these lines and waits for
 * "RET472 done".
 *
 * print() and udelay() are those of the payload (src/uart.c, src/timer.c). Their init functions are not
 * called: the console and the timer are used as the first stage left them.
 *
 * `make ret472` builds it; the comment at that rule in the Makefile says how it gets into a loader. Built
 * with EXTRA=-DRET472_WAIT_S=0 it does not wait: a quick check of the memory behind a trainer.
 */
#include "io.h"
#include "soc.h"
#include "ddrphy.h"

/* The tested region: 256 MB, starting 256 MB above the start of the DRAM, clear of this program and its stack */
#define TEST_BASE	(DRAM_BASE + 0x10000000ul)
#define TEST_END	(DRAM_BASE + 0x20000000ul)
/* Seconds the memory is left alone between the two verifies */
#ifndef RET472_WAIT_S
#define RET472_WAIT_S	30
#endif
/* A different value in every 64-bit word, made from the word's own address */
#define PATTERN(a)	((a) ^ (a) << 29 ^ 0x5a5aa5a5f00f0ff0ull)

/*
 * The check: write, verify, wait 30 s, verify again. Called by _start (start.S), which loops when it returns.
 */
void main472(void)
{
	for (int round = 0; round < 2; round++) {
		int n = 0;

		if (!round)
			for (uint64_t a = TEST_BASE; a < TEST_END; a += 8)
				*(volatile uint64_t *)a = PATTERN(a);
		else
			for (int i = 0; i < RET472_WAIT_S * 1000; i++)
				udelay(1000);
		for (uint64_t a = TEST_BASE; a < TEST_END; a += 8)
			n += *(volatile uint64_t *)a != PATTERN(a);
		/*
		 * Also printed, both of channel 0: the bank the controller refreshes next
		 * (DDR_GRF_CHA_STATUS19, st_hif_refresh_req_bank) and the PHY's CAL_CON0.
		 */
		print("RET472 verify %d: %d wrong words, refresh bank %x, CAL_CON0 %x\n", round, n,
		      rd32(DDR_GRF_CHA_STATUS19), rd32(DDRPHY0_BASE + CAL_CON0));
	}
	print("RET472 done\n");
	uart_flush();
}

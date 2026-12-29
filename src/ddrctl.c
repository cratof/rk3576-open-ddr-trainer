/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * DDR controller helper: the programming window for quasi-dynamic registers. It is not a step of the
 * bring-up; lp5init.c and train.c call it around every change of such a register, from the first controller
 * setup to the hand-over. The register names and the list of the programming modes are in ddrctl.h.
 */
#include "io.h"
#include "ddrctl.h"

/*
 * Open (done = 0) or close (done = 1) the programming window of the controller at base.
 *
 * TRM 7.6.1: quasi-dynamic registers may be written outside reset only after SWCTL.sw_done was set to 0, and
 * the writes count only after sw_done is 1 again and SWSTAT.sw_done_ack has followed it. Only the
 * acknowledge is waited for here: the condition of the register's group (no traffic, self-refresh, ports off)
 * is the caller's business.
 *
 * Returns 0 when sw_done_ack equals done, -1 if it does not within 1000 polls 10 us apart (10 ms).
 */
int ddrctl_sw_done(uint32_t base, int done)
{
	wr32(base + SWCTL, done);
	for (int i = 0; i < 1000; i++) {
		if ((rd32(base + SWSTAT) & SWSTAT_SW_DONE_ACK) == (uint32_t)done)
			return 0;
		udelay(10);
	}
	return -1;
}

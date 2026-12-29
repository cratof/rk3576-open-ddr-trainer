/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * DDR controller helper: mode register write. It is not a step of the bring-up; lp5init.c uses it for the
 * mode registers at memory start and train.c for the reference voltage registers MR14 and MR15 during tuning.
 * The register names are in ddrctl.h.
 */
#include "io.h"
#include "ddrctl.h"

/*
 * Write the value op to mode register mr of the ranks in rank_mask (bit 0 rank 0, bit 1 rank 1) through the
 * controller at ctl.
 *
 * The sequence is the one TRM DDRCTL_MRCTRL0 and DDRCTL_MRSTAT ask for:
 *   - a request may be made only while MRSTAT.mr_wr_busy is 0;
 *   - the other fields of MRCTRL0 must be written in an access of their own before the one that sets mr_wr:
 *     that is why MRCTRL0 is written twice;
 *   - MRCTRL1 takes the LPDDR5 form: mode register number in [15:8], value in [7:0].
 * MRCTRL0 is written as a whole. Its other bits, sw_init_int among them, become 0 unless they are passed in
 * keep; every caller passes 0.
 *
 * "Done" is mr_wr back at 0 and mr_wr_busy at 0, which means the command has gone out to the memory. The time
 * the memory needs to act on it is not waited for here. The TRM advises against setting mr_wr while
 * STAT.operating_mode is Init.
 *
 * Returns 0 when the command has gone out, -1 if an earlier request was still busy after 10 ms, -2 if this
 * one did not finish within 10 ms.
 */
int ddrctl_mrw(uint32_t ctl, unsigned rank_mask, unsigned mr, unsigned op, uint32_t keep)
{
	uint64_t t0 = timer_ticks();

	while (rd32(ctl + MRSTAT) & MRSTAT_MR_WR_BUSY)
		if (timer_ticks() - t0 > 10 * TICKS_PER_MS)
			return -1;
	wr32(ctl + MRCTRL0, MRCTRL0_MR_RANK(rank_mask) | keep);
	wr32(ctl + MRCTRL1, mr << MRCTRL1_MR_ADDR_SHIFT | op);
	wr32(ctl + MRCTRL0, MRCTRL0_MR_RANK(rank_mask) | keep | MRCTRL0_MR_WR);
	t0 = timer_ticks();
	while (rd32(ctl + MRCTRL0) & MRCTRL0_MR_WR || rd32(ctl + MRSTAT) & MRSTAT_MR_WR_BUSY)
		if (timer_ticks() - t0 > 10 * TICKS_PER_MS)
			return -2;
	return 0;
}

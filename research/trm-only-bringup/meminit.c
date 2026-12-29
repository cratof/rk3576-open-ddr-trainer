/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * TRM-only bring-up, part 4 of 4: start the memory. RK3576 TRM part 2, 7.6.3 steps 28 to 30.
 * Power-down exit by a CS pulse, first mode register write, then the controller's own init
 * until it reports normal operating mode.
 * Reference only, not built: see README.md. It runs after dfi_init() (dfiinit.c) and uses ddrctl_mrw()
 * from src/meminit.c.
 */
#include "io.h"
#include "soc.h"
#include "ddrctl.h"

#define CTL_STAT		0x10014
#define CTL_MRCTRL0		0x10080
#define  MRCTRL0_RANK(m)	((uint32_t)(m) << 4)
#define  MRCTRL0_SW_INIT_INT	(1u << 3)
#define CTL_MRSTAT		0x10090

static const uint32_t ctl_base[2] = { DDRCTL0_BASE, DDRCTL1_BASE };
static const uint32_t grf_con2[2] = { DDR_GRF_BASE + 0x008, DDR_GRF_BASE + 0x108 };

int mem_start(void)
{
	int err = 0;

	/* The controller's reset pulse and tINIT3 (2 ms) run from its own timers after step 27. */
	udelay(5000);
	for (int ch = 0; ch < 2; ch++)
		print("mem ch%d: stat %x before the CS pulse\n", ch, rd32(ctl_base[ch] + CTL_STAT));

	/* 28: CS high then low on both ranks and all four DFI phases: power-down exit */
	for (int ch = 0; ch < 2; ch++) {
		wr_masked(grf_con2[ch], 0xff, 0xff);
		udelay(2);
		wr_masked(grf_con2[ch], 0xff, 0x00);
	}
	udelay(20);	/* tINIT5 2 us, tXP */

	for (int ch = 0; ch < 2; ch++) {
		uint32_t ctl = ctl_base[ch];
		uint64_t t0;
		int r, normal = 0;

		/* 29: MR18 = 0: WCK:CK ratio 4:1 to match the PHY's 1:1:4 mode, everything else default */
		r = ddrctl_mrw(ctl, 3, 18, 0x00, MRCTRL0_SW_INIT_INT);
		print("mem ch%d: MRW MR18 -> %d, stat %x, mrstat %x\n", ch, r, rd32(ctl + CTL_STAT), rd32(ctl + CTL_MRSTAT));
		if (r)
			err = -1;
		/* let the controller's init routine run */
		wr32(ctl + CTL_MRCTRL0, MRCTRL0_RANK(3));
		/* 30 */
		t0 = timer_ticks();
		while (timer_ticks() - t0 < 24000 * 500) {
			if ((rd32(ctl + CTL_STAT) & 7) == 1) {
				normal = 1;
				break;
			}
		}
		print("mem ch%d: operating mode %u after %lu us\n", ch, rd32(ctl + CTL_STAT) & 7, (timer_ticks() - t0) / 24);
		if (!normal)
			err = -1;
	}
	if (err)
		print("FAIL memory start\n");
	return err;
}

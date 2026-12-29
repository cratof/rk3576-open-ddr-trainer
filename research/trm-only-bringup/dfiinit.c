/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * TRM-only bring-up, part 3 of 4: PHY low-frequency setup and the DFI init handshake.
 * RK3576 TRM part 2, 7.6.3 steps 24 to 27. Drive strength, ODT and Vref stay at reset values.
 * Reference only, not built: see README.md. It runs after ddrctl_config() (ddrctl.c) and before
 * mem_start() (meminit.c), and uses ddrctl_sw_done() from src/ddrctl.c.
 */
#include "io.h"
#include "soc.h"
#include "ddrctl.h"

#define PHY_CAL_CON0		0x004
#define  CAL_FREQ_OFFSET_EN	(1u << 23)	/* must be 0 while the DLL is off */
#define PHY_MDLL_CON0		0x0b0
#define  MDLL_FORCE_MASK	(0x7ffu << 8)
#define  MDLL_FORCE_LOWFREQ	(0x2efu << 8)	/* TRM value for below 100 MHz */
#define  MDLL_DLL_ON		(1u << 5)
#define PHY_MDLL_CON1		0x0b4
#define PHY_MON_CON0		0x700

#define CTL_STAT		0x10014
#define CTL_MRCTRL0		0x10080
#define  MRCTRL0_SW_INIT_INT	(1u << 3)
#define CTL_DFIMISC		0x10510
#define  DFIMISC_INIT_COMPLETE_EN	(1u << 0)
#define  DFIMISC_INIT_START	(1u << 5)
#define CTL_DFISTAT		0x10514

static const uint32_t ctl_base[2] = { DDRCTL0_BASE, DDRCTL1_BASE };
static const uint32_t phy_base[2] = { DDRPHY0_BASE, DDRPHY1_BASE };
static const uint32_t grf_stat[2] = { DDR_GRF_BASE + 0x538, DDR_GRF_BASE + 0x53c };

static int dfimisc(uint32_t ctl, uint32_t clear, uint32_t set)
{
	if (ddrctl_sw_done(ctl, 0))
		return -1;
	wr32(ctl + CTL_DFIMISC, (rd32(ctl + CTL_DFIMISC) & ~clear) | set);
	return ddrctl_sw_done(ctl, 1);
}

int dfi_init(void)
{
	int err = 0;

	for (int ch = 0; ch < 2; ch++) {
		uint32_t ctl = ctl_base[ch], phy = phy_base[ch];
		uint64_t t0;
		int done = 0;

		/* 24: master DLL off, fixed lock value */
		wr32(phy + PHY_CAL_CON0, rd32(phy + PHY_CAL_CON0) & ~CAL_FREQ_OFFSET_EN);
		wr32(phy + PHY_MDLL_CON0,
		     (rd32(phy + PHY_MDLL_CON0) & ~(MDLL_FORCE_MASK | MDLL_DLL_ON)) | MDLL_FORCE_LOWFREQ);

		/* 25: dfi_init_start low to high, wait for dfi_init_complete */
		if (dfimisc(ctl, 0, DFIMISC_INIT_START))
			err = -1;
		t0 = timer_ticks();
		while (timer_ticks() - t0 < 24000 * 200) {	/* 200 ms */
			if (rd32(ctl + CTL_DFISTAT) & 1) {
				done = 1;
				break;
			}
		}
		print("dfi ch%d: init_complete %d after %lu us, mdll %08x/%08x, grf stat %x, phy mon %08x\n",
		      ch, done, (timer_ticks() - t0) / 24, rd32(phy + PHY_MDLL_CON0), rd32(phy + PHY_MDLL_CON1),
		      rd32(grf_stat[ch]), rd32(phy + PHY_MON_CON0));
		if (!done) {
			err = -1;
			continue;
		}
		/* 26: let software send mode register commands before the controller's own init */
		wr32(ctl + CTL_MRCTRL0, MRCTRL0_SW_INIT_INT);
		/* 27 */
		if (dfimisc(ctl, DFIMISC_INIT_START, DFIMISC_INIT_COMPLETE_EN))
			err = -1;
		udelay(1000);
		print("dfi ch%d: stat %x, dfimisc %x, dfistat %x, mrctrl0 %x\n", ch, rd32(ctl + CTL_STAT),
		      rd32(ctl + CTL_DFIMISC), rd32(ctl + CTL_DFISTAT), rd32(ctl + CTL_MRCTRL0));
	}
	if (err)
		print("FAIL dfi init\n");
	return err;
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * TRM-only bring-up, part 2 of 4: static configuration of both DDR controllers for the 24 MHz point.
 * RK3576 TRM part 2, 7.6.3 steps 15 to 21. The values come from gen_ddrctl.py in this folder.
 * Reference only, not built: see README.md. It runs after clkrst_init() (clkrst.c) and before dfi_init()
 * (dfiinit.c), and uses ddrctl_sw_done() from src/ddrctl.c.
 */
#include "io.h"
#include "soc.h"
#include "ddrctl.h"

static const struct { uint32_t off, val; } cfg_p24[] = {
#include "ddrctl_p24.inc"
};

#define CTL_STAT		0x10014
#define CTL_PWRCTL		0x10180
#define CTL_RFSHCTL0		0x10208
#define CTL_DFIMISC		0x10510
#define  DFIMISC_INIT_COMPLETE_EN	1u
#define CTL_DFISTAT		0x10514
#define CTL_SWSTAT		0x10c84
#define CTL_PCTRL(n)		(0x20090 + 0x1000 * (n))
#define CTL_VER_NUMBER		0x10ff8

static const uint32_t ctl_base[2] = { DDRCTL0_BASE, DDRCTL1_BASE };
static const uint32_t ctl_rst[2] = { CRU_SOFTRST_CON(25), CRU_SOFTRST_CON(26) };

int ddrctl_config(void)
{
	int err = 0;

	for (int ch = 0; ch < 2; ch++) {
		uint32_t b = ctl_base[ch];
		int bad = 0;

		/* 15: all registers, while the controller core is in reset */
		for (unsigned i = 0; i < sizeof(cfg_p24) / sizeof(cfg_p24[0]); i++)
			wr32(b + cfg_p24[i].off, cfg_p24[i].val);
		for (unsigned i = 0; i < sizeof(cfg_p24) / sizeof(cfg_p24[0]); i++) {
			uint32_t v = rd32(b + cfg_p24[i].off);

			if (v != cfg_p24[i].val) {
				print("  ctl%d %05x: wrote %08x, reads %08x\n", ch, cfg_p24[i].off, cfg_p24[i].val, v);
				bad++;
			}
		}
		/* 16: release the core and the five AXI ports */
		wr_masked(ctl_rst[ch], 0x7e, 0);
		udelay(10);
		/* 17: no refresh, no low-power entry */
		wr32(b + CTL_RFSHCTL0, RFSHCTL0_DIS_AUTO_REFRESH);
		wr32(b + CTL_PWRCTL, 0);
		/* 18-20: do not start memory init when the PHY reports ready */
		if (ddrctl_sw_done(b, 0))
			bad += 100;
		wr32(b + CTL_DFIMISC, rd32(b + CTL_DFIMISC) & ~DFIMISC_INIT_COMPLETE_EN);
		if (ddrctl_sw_done(b, 1))
			bad += 100;
		/* 21 */
		for (int p = 0; p < 5; p++)
			wr32(b + CTL_PCTRL(p), 1);

		print("ddrctl ch%d: version %08x, %d bad, stat %x, dfimisc %x, dfistat %x, swstat %x\n", ch,
		      rd32(b + CTL_VER_NUMBER), bad, rd32(b + CTL_STAT), rd32(b + CTL_DFIMISC),
		      rd32(b + CTL_DFISTAT), rd32(b + CTL_SWSTAT));
		if (bad)
			err = -1;
	}
	if (err)
		print("FAIL ddrctl: readback mismatch (count) or no sw_done acknowledge (100 each)\n");
	return err;
}

/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * LPDDR4X initialisation of both memory channels. Work in progress (docs/lpddr4.md): the detection pass at
 * CK 528 MHz and the final pass at 2112 MHz, with register values that are not computed yet.
 *
 * trainer_main() comes here when lp5_detect() got no answer on channel 0. The frame is the one of lp5init.c,
 * and the steps that are the same for both memory types are its functions (init.h). What differs is in this
 * file, and all of it is taken from the vendor trainer's sequence on an LPDDR4X board
 * (research/lpddr4/first-look.md, and the write trace named there):
 *   - The PHY runs in clock mode 1 (clk_dfi : CK : DQS = 1:2:2) and the controller with MSTR0.lpddr4.
 *   - The controller does the memory init itself, with the mode registers 1, 2, 3 and 13 from INITMR0 and
 *     INITMR1: MRCTRL0.sw_init_int is not set, and there is no chip select pulse from the GRF.
 *   - Software then writes MR11, MR12, MR14 and MR22 into frequency set point 0 while the memory works from
 *     set point 1 (MR13 OP[7] = 1), and moves the memory to set point 0 (MR13 = 0) after the switch to the
 *     PLL. That is how the memory gets to 2112 MHz with termination: there is no pass at a lower frequency
 *     in between. (The vendor trainer writes MR14 there in its final pass only.)
 *   - ZQCTL0.zq_resistor_shared is set. The ZQ calibration of the PHY comes before the switch to the PLL and
 *     the ZQ command to the memory after it.
 *   - The switch to the PLL does not reset the PHY's clock divider.
 *
 * The values. lp4_points[] has the registers of each point in the layout of struct point
 * (build/lp5_point.h), so that the shared functions read them through pt as they do for LPDDR5. They are the
 * values the vendor trainer writes in its two LPDDR4X passes, copied from the trace: a timing model for
 * LPDDR4X, as tools/lp5model.py is for LPDDR5, is still to be written.
 */
#include "io.h"
#include "soc.h"
#include "ddrctl.h"
#include "ddrphy.h"
#include "init.h"
#include "lp5_point.h"

int mem_lp4;	/* io.h */

/*
 * The per-frequency controller registers of timing set 0, in the order the vendor trainer writes them:
 * DRAMSET1TMG0, TMG6, RFSHSET1TMG0, TMG1, HWLPTMG0, DFITMG2, DFILPTMG1, DFIUPDTMG0, DERATEVAL0, DERATEVAL1,
 * DERATEINT, RANKTMG0, DRAMSET1TMG1, TMG2, RANKTMG1, DRAMSET1TMG3, TMG4, TMG5, TMG12, TMG13, TMG14, TMG25,
 * RFSHSET1TMG2, INITMR0 to INITMR3, DFITMG0, ZQSET1TMG0, PWRTMG.
 */
static const uint16_t lp4_ctl_off[] = {
	0x000, 0x018, 0x600, 0x604, 0xb80, 0x588, 0x5a4, 0x5a8, 0xb04, 0xb08, 0xb00, 0xd04, 0x004, 0x008, 0xd08,
	0x00c, 0x010, 0x014, 0x030, 0x034, 0x038, 0x064, 0x608, 0x500, 0x504, 0x508, 0x50c, 0x580, 0x800, 0xd0c,
};
#define LP4_NCTL	(sizeof(lp4_ctl_off) / sizeof(lp4_ctl_off[0]))

/* Mode register values of the point that struct point has no field for. */
#define LP4_MR13_FSP1		0x80u	/* FSP-OP = 1, FSP-WR = 0: work from set point 1, write set point 0 */
#define LP4_MR13_FSP0		0x00u	/* work from set point 0 */
/* MR22: OP[2:0] the termination of the SoC side as the memory is to assume it; OP[7] is set for byte-mode dies */
#define LP4_MR22		(PT_BYTEMODE ? 0x86u : 0x06u)

/*
 * The points. The register values are the ones the vendor trainer writes on an LPDDR4X board with byte-mode
 * dies; there is no timing model for LPDDR4X yet (docs/lpddr4.md).
 *
 * CK 528 MHz without termination exists for 16-bit dies (the detection pass, as in the vendor trainer) and
 * for byte-mode dies. Byte mode has a longer write recovery time, which is one clock period more in three
 * fields (DRAMSET1TMG0 [31:24], TMG3 [7:0], TMG25 [15:8]), and bit 7 in MR22.
 * CK 2112 MHz with termination exists for byte-mode dies only.
 *
 * INITMR0 = MR1 << 16 | MR2, INITMR1 = MR3 << 16 | MR13, INITMR2 = MR11 << 16 | MR12, INITMR3 = MR22 << 16 |
 * MR14 (TRM, DDRCTL_INITMRn).
 */
#define LP4_POINT_COMMON \
	.v_PLL_M = 0x58, .v_CKR = 1, .v_MR3 = 0x31, \
	.v_CLKMODE = 0x09,			/* ctrl_phy_clk_2x, ctrl_phy_mode 1 */ \
	.v_GNR_CON0_RESET = 0x44005011, .v_INITTMG0 = 0x00020030, .v_INITTMG1 = 0x00060000, \
	.v_SCHD_TIME_CON3 = 0x00000080, .v_CAL_CON0 = 0x789606c0, .v_LP_CON0 = 0x000c4440, \
	.v_ZQ_CON0 = 0xdd807404, .v_ZQ_CON3 = 0x003f3f3f, .v_ZQ_CON5 = 0x073f003f, .v_ZQ_CON6 = 0x00003131, \
	.v_ZQ_CON9 = 0x00001111, .v_CAL_CON2_ZQ = 0x02001300, .v_TESTILP5_DQS = 0x000145e0
#define LP4_POINT_528(tmg0, tmg3, tmg25, initmr3, bytemode) { \
	.ctl = { \
		tmg0, 0x00000009, 0x82100101, 0x000000c9, 0x00020000, 0x00000204, 0x00000801, 0x00500003, \
		0x0b180d07, 0x00000025, 0x05417580, 0x00000808, 0x00070821, 0x060a1817, 0x0000201f, tmg3, \
		0x0a08060a, 0x08070806, 0x00030000, 0x00200004, 0x001600cd, tmg25, 0x00300000, 0x00140009, \
		0x00310000, 0x0000005c, initmr3, 0x07190204, 0x00100210, 0x0000000d, \
	}, \
	LP4_POINT_COMMON, \
	.v_FREQ = 528, .v_PLL_S = 2, .v_RL = 10, .v_WL = 6, .v_BYTEMODE = bytemode, \
	.v_MR1 = 0x14, .v_MR2 = 0x09, .v_MR11 = 0x00, .v_MR12 = 0x5c, .v_MR14 = 0x5c, \
	.v_GNR_CON0 = 0x4000500a, .v_RANK1_CON0 = 0x0002080a, \
	.v_SCHD_TIME_CON0 = 0x00020146, .v_SCHD_TIME_CON1 = 0x67c28808, .v_SCHD_TIME_CON2 = 0x01818280, \
	.v_DVFS_CON = 0x00002210, .v_MDLL_CON0 = 0x2002ef7f, .v_CAL_CON2 = 0x04050300, \
	.v_CAL_CON3 = 0xfc7f9000, .v_TESTIRCV_CON0 = 0x00080000, \
}
enum { LP4_POINT_16BIT, LP4_POINT_BYTEMODE, LP4_POINT_BYTEMODE_2112, LP4_NPOINTS };
static const struct point lp4_points[LP4_NPOINTS] = {
	LP4_POINT_528(0x19161217, 0x000a1c21, 0x00041908, 0x0006005c, 0),
	LP4_POINT_528(0x1a161217, 0x000a1c22, 0x00041a08, 0x0086005c, 1),
	{	/* CK 2112 MHz, byte mode: read latency 40, write latency 18; termination in the memory and the PHY */
		.ctl = {
			0x46554859, 0x00000014, 0x82100405, 0x00000323, 0x00020000, 0x00000210, 0x00000801, 0x00500003,
			0x2b5d311a, 0x0000008e, 0x1505d600, 0x00000808, 0x00121080, 0x12283135, 0x0000393d, 0x001e5056,
			0x27081627, 0x08122012, 0x00040000, 0x1c200004, 0x00550333, 0x00044610, 0x00bf0000, 0x007c003f,
			0x00310000, 0x00360024, 0x0086000d, 0x07370210, 0x00400840, 0x0000000d,
		},
		LP4_POINT_COMMON,
		.v_FREQ = 2112, .v_PLL_S = 0, .v_RL = 40, .v_WL = 18, .v_BYTEMODE = 1,
		.v_MR1 = 0x7c, .v_MR2 = 0x3f, .v_MR11 = 0x36, .v_MR12 = 0x24, .v_MR14 = 0x0d,
		.v_GNR_CON0 = 0x44005028, .v_RANK1_CON0 = 0x00020828,
		.v_SCHD_TIME_CON0 = 0x00020452, .v_SCHD_TIME_CON1 = 0x67c9d008, .v_SCHD_TIME_CON2 = 0x03c5a780,
		.v_DVFS_CON = 0x00002840, .v_MDLL_CON0 = 0x2002ef7e, .v_CAL_CON2 = 0x84070300,
		.v_CAL_CON3 = 0xfc7f9800, .v_TESTIRCV_CON0 = 0x00080033,
	},
};
/*
 * CAL_CON4 of each point, written with the other PHY registers (LPDDR5 leaves it at reset): at 2112 MHz with
 * glitch_removal_en (bit 22).
 */
static const uint32_t lp4_cal_con4[LP4_NPOINTS] = { 0x0083806f, 0x0083806f, 0x00c3806f };

/* MR11: OP[2:0] the termination of the data lines, OP[6:4] that of the command lines */
#define LP4_MR11_DQ_ODT_MASK	0x07u

/* Build option: 0 keeps byte-mode dies at 528 MHz too. */
#ifndef LP4_FULL_SPEED
#define LP4_FULL_SPEED		1
#endif

/*
 * Before detection: both channels with two ranks of 17 row bits, 10 column bits and 3 bank bits (LPDDR4 has
 * 8 banks and no bank groups), as in the vendor trainer's LPDDR4X try. lp4_detect() replaces it.
 */
static void lp4_assume(struct lp5_geom *g)
{
	g->present = 1; g->ranks = 2; g->row[0] = g->row[1] = 17; g->col = 10; g->bk = 3; g->dbw = 1;
	g->row_3_4 = 0; g->mr8[0] = g->mr8[1] = 0; g->ddrconfig = 0;
}

/*
 * The controller's registers, written while its core is in reset: lp5init.c's ctl_config() for LPDDR4X, without
 * its third group. The vendor trainer applies those port and scheduler settings in its final pass only, with
 * the values it has for LPDDR5: lp4_init(1) calls ctl_perf_config() after this function.
 */
static void lp4_ctl_config(const struct chan *c, const struct lp5_geom *g)
{
	uint32_t b = c->ctl;

	for (unsigned i = 0; i < LP4_NCTL; i++)
		wr32(b + lp4_ctl_off[i], pt->ctl[i]);

	wr32(b + ZQCTL0, ZQCTL0_ZQ_RESISTOR_SHARED);
	/* LPDDR4, burst_rdwr = 8: bursts of 16; active_ranks: one bit per rank */
	wr32(b + MSTR0, MSTR0_LPDDR4 | 8u << MSTR0_BURST_RDWR_SHIFT | ((1u << g->ranks) - 1) << MSTR0_ACTIVE_RANKS_SHIFT);
	wr32(b + RFSHMOD0, RFSHMOD0_PER_BANK_REFRESH | 0x36);		/* per-bank refresh, refresh_burst 0x36 */
	wr32(b + ZQCTL2, ZQCTL2_DIS_SRX_ZQCL);
	wr32(b + DFIUPD0, DFIUPD0_DIS_AUTO_CTRLUPD | DFIUPD0_DFI_PHYUPD_EN);
	wr32(b + DBICTL, DBICTL_DM_EN);
	wr32(b + INITTMG0, PT_INITTMG0);
	wr32(b + INITTMG1, PT_INITTMG1);
	/*
	 * The vendor trainer's two values for LPDDR4X in this pass. For LPDDR5 it writes 0x80011f18 to SCHED0 here
	 * and 0x04040208 to SCHED5, a register the TRM does not list; SCHED1 and SCHED3 are not written.
	 */
	wr32(b + SCHED0, 0x80012018);
	wr32(b + SCHED5, 0x8001201c);
	wr32(b + RANKCTL, 15u << RANKCTL_MAX_RANK_WR_SHIFT | 15u << RANKCTL_MAX_RANK_RD_SHIFT);
	wr32(b + HWLPCTL, HWLPCTL_HW_LP_EXIT_IDLE_EN | HWLPCTL_HW_LP_EN);
	wr32(b + DFILPCFG0, DFILPCFG0_DFI_LP_DATA_REQ_EN | DFILPCFG0_DFI_LP_EN_SR | DFILPCFG0_DFI_LP_EN_PD);
	wr32(b + CLKGATECTL, 0);
	wr32(b + DFIMISC, DFIMISC_DFI_DATA_CS_POLARITY | DFI_INIT_COMPLETE_EN);
	wr32(b + DERATECTL1, 1);
	wr32(b + DERATECTL2, 1);
	wr32(b + DERATECTL6, DERATECTL6_DERATE_MR4_TUF_DIS);
	wr32(b + DFIPHYMSTR, 0x80u << DFIPHYMSTR_DFI_PHYMSTR_BLK_REF_X32_SHIFT | DFIPHYMSTR_DFI_PHYMSTR_EN);
	for (int f = 0; f < CTL_NFREQ; f++)
		wr32(b + ZQSET1TMG1(f), 0x020f0000);
	wr32(b + ZQCTL0, ZQCTL0_DIS_AUTO_ZQ | ZQCTL0_ZQ_RESISTOR_SHARED);	/* no automatic ZQ commands yet */
	wr32(b + MSTR2, 0);							/* target_frequency: timing set 0 */
}

/*
 * The address map of the controller for LPDDR4X: entry 4 of the vendor trainer's table
 * (research/blob/1-main-detect.md, 2.5), which it uses for two ranks with the same number of row bits. In
 * terms of the TRM's bases: column bits 3 to 9 at HIF 3 to 9, the three bank bits above them, the rank bit
 * above those and the row bits on top; no bank groups, column bit 10 not used.
 * The row bits are adapted as in lp5init.c's ctl_addrmap(). Its entry for other cases, entry 0, is not known:
 * returns -1 with a FAIL line for one rank or for ranks with different row bits.
 */
static int lp4_ctl_addrmap(const struct chan *c, struct lp5_geom *g)
{
	static const uint32_t map_rank_low[] = {
		[1] = 0x3f3f3f07, [3] = 0x00070707, [4] = 0x00003f3f, [5] = 0x1f000000, [6] = 0x00000000,
		[7] = 0x1f080808, [8] = 0x08080808, [9] = 0x08080808, [10] = 0x08080808, [11] = 0x00000808,
	};
	uint32_t map[12];

	if (g->ranks != 2 || g->row[0] != g->row[1]) {
		print("FAIL init ch%d: LPDDR4X with %d rank(s), rows %d %d: only two ranks with equal rows are implemented\n",
		      c->ch, g->ranks, g->row[0], g->row[1]);
		return -1;
	}
	g->ddrconfig = 4;
	for (int i = 1; i <= 11; i++)
		map[i] = map_rank_low[i];
	if (g->row[0] > 17)		/* 18 row bits: row bit 17 gets the field value of row bit 14 */
		map[7] = (map[7] & ~(0x1fu << 24)) | (map[7] & 0x1f) << 24;
	for (unsigned r = 18; r > g->row[0]; r--)	/* fewer: row bit r - 1 is not used */
		map[r > 14 ? 7 : 8] |= 0x1fu << 8 * ((r - 15) & 3);
	wr32(c->ctl + ADDRMAP(1), map[1]);
	for (int i = 3; i <= 11; i++)
		wr32(c->ctl + ADDRMAP(i), map[i]);
	return 0;
}

/* The PHY registers that depend on the point: lp5init.c's phy_config() for LPDDR4X. No WCK registers. */
static void lp4_phy_config(const struct chan *c)
{
	uint32_t p = c->phy;

	wr32(p + SCHD_TIME_CON0, PT_SCHD_TIME_CON0);
	wr32(p + SCHD_TIME_CON1, PT_SCHD_TIME_CON1);
	wr32(p + SCHD_TIME_CON2, PT_SCHD_TIME_CON2);
	/* mode register values the PHY needs for its own commands: MR12, MR11, MR2, MR1; and MR13 */
	wr32(p + LP4_MR_OP0, PT_MR12 << 24 | PT_MR11 << 16 | PT_MR2 << 8 | PT_MR1);
	wr32(p + LP4_MR_OP1, 0);
	wr32(p + SCHD_TIME_CON3, PT_SCHD_TIME_CON3);
	wr32(p + RANK1_CON0, PT_RANK1_CON0);
	wr32(p + DVFS_CON, PT_DVFS_CON);
	wr32(p + MDLL_CON0, PT_MDLL_CON0);
	wr32(p + CAL_CON0, PT_CAL_CON0);
	wr32(p + CAL_CON2, PT_CAL_CON2);
	wr32(p + CAL_CON4, lp4_cal_con4[pt - lp4_points]);
	wr32(p + GNR_CON0, PT_GNR_CON0);
	wr32(p + LP_CON0, PT_LP_CON0);
	wr32(p + CAL_CON3, PT_CAL_CON3);
	wr32(p + TESTIRCV_CON0, PT_TESTIRCV_CON0);
}

/*
 * The mode register writes of software, at 24 MHz, after the controller's own memory init. Returns 0, or -1
 * with a FAIL line if a write does not go out.
 */
static int lp4_mode_registers(const struct chan *c, const struct lp5_geom *g)
{
	const struct { uint8_t ranks, mr, op; } mrs[] = {
		{ 3, 13, LP4_MR13_FSP1 },
		/* the command lines are terminated in rank 0 only: rank 1 gets the data line field alone */
		{ 1, 11, PT_MR11 }, { 2, 11, PT_MR11 & LP4_MR11_DQ_ODT_MASK },
		{ 3, 12, PT_MR12 }, { 3, 14, PT_MR14 }, { 3, 22, LP4_MR22 },
	};

	for (unsigned i = 0; i < sizeof(mrs) / sizeof(mrs[0]); i++) {
		unsigned ranks = mrs[i].ranks & ((1u << g->ranks) - 1);

		if (ranks && ddrctl_mrw(c->ctl, ranks, mrs[i].mr, mrs[i].op, 0)) {
			print("FAIL init ch%d: MR%u write\n", c->ch, mrs[i].mr);
			return -1;
		}
	}
	return 0;
}

/*
 * Reset and init of the present channels for LPDDR4X, in the phases of lp5_init(). final = 0: the detection
 * pass with the assumed geometry; final = 1: again with the geometry lp4_detect() found. Both run at the one
 * point there is. Returns 0, or -1 after a FAIL line.
 */
int lp4_init(int final)
{
	uint32_t pclk;

	/*
	 * The detection pass assumes 16-bit dies; both channels use the point for the die width of channel 0.
	 * 16-bit dies stay at 528 MHz: no values for them at 2112 MHz.
	 */
	pt = &lp4_points[!final || geom[0].dbw ? LP4_POINT_16BIT : LP4_FULL_SPEED ? LP4_POINT_BYTEMODE_2112 : LP4_POINT_BYTEMODE];
	mem_lp4 = 1;
	if (!final) {
		lp4_assume(&geom[0]);
		lp4_assume(&geom[1]);
	}
	/* as in lp5_init(): the PHY's APB clock at 3 MHz while clk_phy2x is 24 MHz */
	pclk = rd32(CRU_CLKSEL_CON(76));
	wr_masked(CRU_CLKSEL_CON(76), PCLK_DDR_ROOT_SEL_MASK | PCLK_DDR_ROOT_DIV_MASK, PCLK_DDR_ROOT_SEL_OSC | 7);

	/* A */
	for (int ch = 0; ch < 2; ch++) {
		const struct chan *c = &chans[ch];

		if (!geom[ch].present)
			continue;
		chan_reset(c);
		lp4_ctl_config(c, &geom[ch]);
		if (final)
			ctl_perf_config(c);	/* in the vendor trainer's final pass only */
		phy_zq_config(c);
		if (lp4_ctl_addrmap(c, &geom[ch]) || ctl_release(c))
			return -1;
		lp4_phy_config(c);
	}
	if (final)
		bus_settings();
	/* B: DLL off, dfi_init_start = 1, wait for dfi_init_complete */
	for (int ch = 0; ch < 2; ch++) {
		const struct chan *c = &chans[ch];

		if (!geom[ch].present)
			continue;
		wr32(c->phy + MDLL_CON0, rd32(c->phy + MDLL_CON0) & ~MDLL_DLL_ON);
		ddrctl_sw_done(c->ctl, 0);
		wr32(c->ctl + DFIMISC, rd32(c->ctl + DFIMISC) | DFI_INIT_START);
		if (window_close(c, "dfi_init_start of the DFI init") ||
		    wait_bits(ch, c->ctl + DFISTAT, DFISTAT_DFI_INIT_COMPLETE, DFISTAT_DFI_INIT_COMPLETE,
			      "dfi_init_complete of the DFI init"))
			return -1;
	}
	/* C: dfi_init_start = 0 and dfi_init_complete_en = 1: the controller starts its memory init */
	for (int ch = 0; ch < 2; ch++) {
		const struct chan *c = &chans[ch];

		if (!geom[ch].present)
			continue;
		ddrctl_sw_done(c->ctl, 0);
		wr32(c->ctl + DFIMISC, rd32(c->ctl + DFIMISC) & ~DFI_INIT_START);
		wr32(c->ctl + DFIMISC, rd32(c->ctl + DFIMISC) | DFI_INIT_COMPLETE_EN);
		if (window_close(c, "end of the DFI init"))
			return -1;
	}
	/* D */
	for (int ch = 0; ch < 2; ch++) {
		const struct chan *c = &chans[ch];

		if (!geom[ch].present)
			continue;
		/*
		 * The controller's memory init: reset, CKE, MR1, MR2, MR3, MR13. Normal operating mode is its end.
		 * A write trace does not show where the vendor trainer waits for it; here it is waited for before
		 * the first mode register write of software.
		 */
		if (wait_bits(ch, c->ctl + STAT, STAT_OPERATING_MODE_MASK, STAT_OPERATING_MODE_NORMAL, "normal operating mode") ||
		    lp4_mode_registers(c, &geom[ch]) || phy_zq_calibrate(c) || pll_switch(c, 0))
			return -1;
		/* set point 0 from here: the values written above, at the new clock */
		if (ddrctl_mrw(c->ctl, (1u << geom[ch].ranks) - 1, 13, LP4_MR13_FSP0, 0)) {
			print("FAIL init ch%d: MR13 write\n", ch);
			return -1;
		}
		if (mem_zq_calibrate(c))
			return -1;
	}
	wr_masked(CRU_CLKSEL_CON(76), 0xffff, pclk & 0xffff);

	/* E */
	for (int ch = 0; ch < 2; ch++)
		if (geom[ch].present && dll_lock(&chans[ch]))
			return -1;
	print("init: LPDDR4X %s pass at CK %u MHz, DLL lock %x %x\n", final ? "final" : "detection", (unsigned)PT_FREQ,
	      rd32(DDRPHY0_BASE + MDLL_CON1) & MDLL_CON1_CTRL_LOCK_VALUE_MASK,
	      geom[1].present ? rd32(DDRPHY1_BASE + MDLL_CON1) & MDLL_CON1_CTRL_LOCK_VALUE_MASK : 0);
	/* temperature derating on, as at the end of lp5_init(1); the vendor trainer ends with the bit set here too */
	if (final)
		for (int ch = 0; ch < 2; ch++)
			if (geom[ch].present)
				wr32(chans[ch].ctl + DERATECTL0, rd32(chans[ch].ctl + DERATECTL0) | DERATECTL0_DERATE_ENABLE);
	return 0;
}

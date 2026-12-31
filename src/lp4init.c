/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * LPDDR4X initialisation of both memory channels. Work in progress (docs/lpddr4.md): the detection pass at
 * CK 528 MHz and the final pass at 2112 MHz.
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
 *     in between. (The vendor trainer writes MR14 there in its final pass only.) lp4_mode_registers() says
 *     which values rank 1 gets.
 *   - ZQCTL0.zq_resistor_shared is set. The ZQ calibration of the PHY comes before the switch to the PLL and
 *     the ZQ command to the memory after it.
 *   - The switch to the PLL does not reset the PHY's clock divider.
 * One rank per channel is not from that sequence: all boards seen have two. lp4_ctl_addrmap() says what is
 * assumed for it.
 *
 * The values. lp4_points[] has the registers of each point in the layout of struct point
 * (build/lp5_point.h), so that the shared functions read them through pt as they do for LPDDR5.
 * tools/lp4model.py computes them (build/lp4_point.h); its header says what the model is fitted to.
 */
#include "io.h"
#include "soc.h"
#include "ddrctl.h"
#include "ddrphy.h"
#include "init.h"
#include "lp5_point.h"
#include "lp4_point.h"

int mem_lp4;	/* io.h */

/* Mode register values of the point that struct point has no field for. */
#define LP4_MR13_FSP1		0x80u	/* FSP-OP = 1, FSP-WR = 0: work from set point 1, write set point 0 */
#define LP4_MR13_FSP0		0x00u	/* work from set point 0 */
/* MR22: OP[2:0] the termination of the SoC side as the memory is to assume it; OP[7] is set for byte-mode dies */
#define LP4_MR22		(PT_BYTEMODE ? 0x86u : 0x06u)
/*
 * MR22 OP[3] and OP[5] of rank 1 at a point with termination: the clock and the command lines, which both
 * ranks share, are not terminated in rank 1 (ODTD-CK, ODTD-CA). OP[4] stays 0: each rank terminates its own
 * chip select line.
 */
#define LP4_MR22_RANK1		0x28u

/*
 * The points: CK 528 MHz without termination and CK 2112 MHz with termination, each for 16-bit and for
 * byte-mode dies. tools/lp4model.py computes them and writes them to build/lp4_point.h: lp4_ctl_off[] and the
 * ctl[] arrays (the per-frequency controller registers), the fields that differ between the points,
 * lp4_cal_con4[] and the enum of the points. LP4_POINT_COMMON is what is the same at every point: values the
 * vendor trainer writes in both of its LPDDR4X passes.
 *
 * In ctl[]: INITMR0 = MR1 << 16 | MR2, INITMR1 = MR3 << 16 | MR13, INITMR2 = MR11 << 16 | MR12, INITMR3 =
 * MR22 << 16 | MR14 (TRM, DDRCTL_INITMRn).
 */
#define LP4_POINT_COMMON \
	.v_PLL_M = 0x58, .v_CKR = 1, .v_MR3 = 0x31, \
	.v_CLKMODE = 0x09,			/* ctrl_phy_clk_2x, ctrl_phy_mode 1 */ \
	.v_GNR_CON0_RESET = 0x44005011, .v_INITTMG0 = 0x00020030, .v_INITTMG1 = 0x00060000, \
	.v_SCHD_TIME_CON3 = 0x00000080, .v_CAL_CON0 = 0x789606c0, .v_LP_CON0 = 0x000c4440, \
	.v_ZQ_CON0 = 0xdd807404, .v_ZQ_CON3 = 0x003f3f3f, .v_ZQ_CON5 = 0x073f003f, .v_ZQ_CON6 = 0x00003131, \
	.v_ZQ_CON9 = 0x00001111, .v_CAL_CON2_ZQ = 0x02001300, .v_TESTILP5_DQS = 0x000145e0
static const struct point lp4_points[LP4_NPOINTS] = { LP4_POINTS(LP4_POINT_COMMON) };

/* Build option: 0 keeps the memory at 528 MHz in the final pass too. */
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
 * The address map of the controller for LPDDR4X, in terms of the TRM's bases (lp5init.c's ctl_addrmap() says
 * how the fields are read): column bits 3 to 9 at HIF 3 to 9, the three bank bits at HIF 10 to 12; no bank
 * groups, column bit 10 not used. Above that:
 *   map_rank_low   two ranks with the same number of row bits: the rank bit is HIF 13 and the row bits start
 *                  at HIF 14. Entry 4 of the vendor trainer's table (research/blob/1-main-detect.md, 2.5), as
 *                  it writes it on the three boards.
 *   map_no_rank    one rank: no rank bit, the row bits start at HIF 13. NOT a recorded value: no board with
 *                  one rank was seen. It is map_rank_low changed the way the LPDDR5 map for one rank differs
 *                  from the one for two (ctl_addrmap(): the rank field not used, the row fields one less).
 *                  The vendor trainer's table has entry 0 for this case; its words are not known, so the
 *                  layout number 0 in ddrconfig is its number and the map is this derivation.
 * The row bits are adapted as in ctl_addrmap(). Two ranks with different row bits: returns -1 with a FAIL
 * line.
 */
static int lp4_ctl_addrmap(const struct chan *c, struct lp5_geom *g)
{
	static const uint32_t map_rank_low[] = {
		[1] = 0x3f3f3f07, [3] = 0x00070707, [4] = 0x00003f3f, [5] = 0x1f000000, [6] = 0x00000000,
		[7] = 0x1f080808, [8] = 0x08080808, [9] = 0x08080808, [10] = 0x08080808, [11] = 0x00000808,
	}, map_no_rank[] = {
		[1] = 0x3f3f3f3f, [3] = 0x00070707, [4] = 0x00003f3f, [5] = 0x1f000000, [6] = 0x00000000,
		[7] = 0x1f070707, [8] = 0x07070707, [9] = 0x07070707, [10] = 0x07070707, [11] = 0x00000707,
	};
	uint32_t map[12];

	if (g->ranks == 2 && g->row[0] != g->row[1]) {
		print("FAIL init ch%d: LPDDR4X ranks with different row bits (%d, %d) are not implemented\n",
		      c->ch, g->row[0], g->row[1]);
		return -1;
	}
	g->ddrconfig = g->ranks == 2 ? 4 : 0;
	for (int i = 1; i <= 11; i++)
		map[i] = g->ranks == 2 ? map_rank_low[i] : map_no_rank[i];
	if (g->row[0] > 17)		/* 18 row bits: row bit 17 gets the field value of row bit 14 */
		map[7] = (map[7] & ~(0x1fu << 24)) | (map[7] & 0x1f) << 24;
	for (unsigned r = 18; r > g->row[0]; r--)	/* fewer: row bit r - 1 is not used */
		map[r > 14 ? 7 : 8] |= 0x1fu << 8 * ((r - 15) & 3);
	wr32(c->ctl + ADDRMAP(1), map[1]);
	for (int i = 3; i <= 11; i++)
		wr32(c->ctl + ADDRMAP(i), map[i]);
	return 0;
}

/*
 * The PHY registers that depend on the point: lp5init.c's phy_config() for LPDDR4X. No WCK registers.
 * wr_per_rank_en is cleared for one rank, as phy_config() does it.
 */
static void lp4_phy_config(const struct chan *c, const struct lp5_geom *g)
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
	wr32(p + CAL_CON0, g->ranks == 1 ? PT_CAL_CON0 & ~CAL_CON0_WR_PER_RANK_EN : PT_CAL_CON0);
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
 *
 * MR11 (OP[2:0] the termination of the data lines, OP[6:4] that of the clock, chip select and command lines)
 * and MR22 get the values the vendor trainer leaves in the memory at the end: it writes them when it comes
 * back to this frequency from the other frequency sets it fills. In its own init pass rank 1 gets MR11
 * without OP[6:4] and the MR22 of rank 0, which leaves the chip select line of rank 1 without termination.
 */
static int lp4_mode_registers(const struct chan *c, const struct lp5_geom *g)
{
	const struct { uint8_t ranks, mr, op; } mrs[] = {
		{ 3, 13, LP4_MR13_FSP1 },
		{ 3, 11, PT_MR11 }, { 3, 12, PT_MR12 }, { 3, 14, PT_MR14 },
		{ 1, 22, LP4_MR22 }, { 2, 22, LP4_MR22 | (PT_MR11 ? LP4_MR22_RANK1 : 0) },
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
	 * The detection pass assumes 16-bit dies and runs at 528 MHz; in the final pass both channels use the
	 * point for the die width of channel 0, at 2112 MHz unless the build has LP4_FULL_SPEED=0.
	 */
	if (!final)
		pt = &lp4_points[LP4_POINT_16BIT];
	else if (LP4_FULL_SPEED)
		pt = &lp4_points[geom[0].dbw ? LP4_POINT_16BIT_2112 : LP4_POINT_BYTEMODE_2112];
	else
		pt = &lp4_points[geom[0].dbw ? LP4_POINT_16BIT : LP4_POINT_BYTEMODE];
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
			goto fail;
		lp4_phy_config(c, &geom[ch]);
	}
	if (final)
		bus_settings();
	/* B: DLL off, dfi_init_start = 1, wait for dfi_init_complete */
	for (int ch = 0; ch < 2; ch++) {
		const struct chan *c = &chans[ch];

		if (!geom[ch].present)
			continue;
		wr32(c->phy + MDLL_CON0, rd32(c->phy + MDLL_CON0) & ~MDLL_DLL_ON);
		if (window_open(c, "dfi_init_start of the DFI init"))
			goto fail;
		wr32(c->ctl + DFIMISC, rd32(c->ctl + DFIMISC) | DFI_INIT_START);
		if (window_close(c, "dfi_init_start of the DFI init") ||
		    wait_bits(ch, c->ctl + DFISTAT, DFISTAT_DFI_INIT_COMPLETE, DFISTAT_DFI_INIT_COMPLETE,
			      "dfi_init_complete of the DFI init"))
			goto fail;
	}
	/* C: dfi_init_start = 0 and dfi_init_complete_en = 1: the controller starts its memory init */
	for (int ch = 0; ch < 2; ch++) {
		const struct chan *c = &chans[ch];

		if (!geom[ch].present)
			continue;
		if (window_open(c, "end of the DFI init"))
			goto fail;
		wr32(c->ctl + DFIMISC, rd32(c->ctl + DFIMISC) & ~DFI_INIT_START);
		wr32(c->ctl + DFIMISC, rd32(c->ctl + DFIMISC) | DFI_INIT_COMPLETE_EN);
		if (window_close(c, "end of the DFI init"))
			goto fail;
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
			goto fail;
		/* set point 0 from here: the values written above, at the new clock */
		if (ddrctl_mrw(c->ctl, (1u << geom[ch].ranks) - 1, 13, LP4_MR13_FSP0, 0)) {
			print("FAIL init ch%d: MR13 write\n", ch);
			goto fail;
		}
		if (mem_zq_calibrate(c))
			goto fail;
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
fail:
	/* a failed init leaves the APB clock of the DDR blocks as it found it */
	wr_masked(CRU_CLKSEL_CON(76), 0xffff, pclk & 0xffff);
	return -1;
}

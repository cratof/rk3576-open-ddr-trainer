/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * LPDDR5 initialisation of both memory channels: from the reset of a channel to a controller in normal
 * operating mode, a memory that has its mode registers, and a PHY that runs from its PLL at the frequency of
 * the operating point with the master DLL locked. Detection and training (train.c) start from that state.
 *
 * Two passes. trainer_main() calls lp5_init() twice, and both calls run the same code:
 *   lp5_init(0)  detection pass. Nothing is known about the fitted memory yet, so the channels are set up for
 *                an assumed geometry (geom[] below) at the detection point, WCK 528 MHz. That is enough for
 *                lp5_detect() in train.c to read the mode registers that say what is fitted.
 *   lp5_init(1)  final pass. Every step again, from the channel reset, with the geometry lp5_detect() found
 *                and at the operating point (WCK 2736 MHz unless the build sets POINT). Only this pass
 *                applies the bus settings and switches temperature derating on.
 * What differs between the passes comes from geom[] and from the table of register values that pt selects.
 *
 * Sources. The frame is the step list in the RK3576 TRM, part 2, section 7.6.3 "2-channel Interleaving LPDDR5
 * Initialization": "step N" in the comments below is a step of that list. A bring-up written from that list
 * alone (research/trm-only-bringup/) reached normal operating mode, but the memory did not answer. This file
 * follows the order in which the vendor trainer (Rockchip's ddr-v1.15) does the same steps, and what it does
 * beyond them: research/blob/1-main-detect.md, sections 4 and 7. Every function header names the steps the
 * function implements and where it leaves the TRM list; the header of lp5_init() lists all differences.
 * "Taken from the vendor trainer's sequence" means that this is the only source: the reason is not known.
 *
 * Functions, in file order:
 *   wait_bits()       poll a register, with a timeout
 *   window_close()    end of a programming window of the controller, with its acknowledge
 *   sgrf_set_map()    address decoding in front of the two channels (not in the TRM list)
 *   soc_prepare()     one-time SoC setup of the first pass (not in the TRM list)
 *   pll_bypass()      step 2: clk_phy2x = 24 MHz
 *   chan_reset()      steps 2 to 14: clocks and resets of one channel
 *   ctl_config()      step 15: controller registers, written while the controller core is in reset
 *   phy_zq_config()   step 23, with the settings of steps 31 and 32: drive strength, termination and
 *                     reference voltages of the PHY
 *   ctl_addrmap()     step 15, second part: the controller's address map for the geometry
 *   ctl_release()     steps 16 and 18 to 21: controller core out of reset, ports on
 *   mr18()            MR18 for the number of ranks
 *   phy_config()      step 22, with the settings of steps 39, 40 and 42: the remaining PHY registers
 *   phy_resync()      make the PHY take over its delay settings
 *   mode_registers()  step 29: mode register writes
 *   zq_calibrate()    ZQ calibration of the memory, step 30, step 33 (ZQ calibration of the PHY, with a
 *                     report of its result)
 *   pll_switch()      step 34: from 24 MHz to the frequency of the point
 *   dll_lock()        steps 35 to 38: lock of the PHY's master DLL
 *   bus_settings()    QoS settings of the bus (not in the TRM list)
 *   lp5_init()        the sequence; steps 24 to 28 are in its body
 * lp5_init() calls them in this order, except for bus_settings(), which the final pass runs after
 * phy_config().
 */
#include "io.h"
#include "soc.h"
#include "ddrctl.h"
#include "ddrphy.h"
#include "init.h"

/*
 * The register values that depend on the frequency and on the die width are in build/lp5_point.h, generated
 * by tools/gen_point.py: a table points[] with one entry per point, and for every value x a macro PT_x that
 * reads it from the entry pt points at. PT_TABLES makes the header define the tables: they belong to this
 * file, and train.c includes the header for the PT_x macros only.
 */
#define PT_TABLES
#include "lp5_point.h"

/* The entries of points[], in the order tools/gen_point.py writes them. */
enum {
	POINT_DETECT,		/* detection point: WCK 528 MHz, latencies of 16-bit dies */
	POINT_16BIT,		/* operating point for 16-bit dies */
	POINT_BYTEMODE,		/* operating point for 8-bit dies in byte mode */
};

/* The point in use. lp5_init() sets it before anything reads a PT_x value; the initial value is not used. */
const struct point *pt = &points[POINT_BYTEMODE];

/*
 * What is fitted, per channel. Before detection: the assumption the first pass runs with, both channels with
 * two ranks of 17 row bits, 10 column bits, 4 bank bits and 16-bit dies. The vendor trainer's detection
 * also starts from two ranks, 17 row bits and 16-bit dies. lp5_detect() replaces it.
 */
struct lp5_geom geom[2] = {
	{ .present = 1, .ranks = 2, .row = { 17, 17 }, .col = 10, .bk = 4, .dbw = 1 },
	{ .present = 1, .ranks = 2, .row = { 17, 17 }, .col = 10, .bk = 4, .dbw = 1 },
};

/* The two channels; struct chan is in init.h. */
const struct chan chans[2] = {
	{ 0, DDRCTL0_BASE, DDRPHY0_BASE, DDR0_CRU_BASE, DDR_GRF_CHA_PHY_CON0, DDR_GRF_CHA_CON2,
	  CRU_SOFTRST_CON(21), RST_DFI_CH0, RST_PRESETN_UPCTL_CH0, CRU_SOFTRST_CON(25) },
	{ 1, DDRCTL1_BASE, DDRPHY1_BASE, DDR1_CRU_BASE, DDR_GRF_CHB_PHY_CON0, DDR_GRF_CHB_CON2,
	  CRU_SOFTRST_CON(22), RST_DFI_CH1, RST_PRESETN_UPCTL_CH1, CRU_SOFTRST_CON(26) },
};

/*
 * Wait until (register & mask) == want. Returns 0, or -1 after 200 ms with a FAIL line that names the channel
 * ch (none for NO_CHAN), the wait and the register.
 */
int wait_bits(int ch, uint32_t addr, uint32_t mask, uint32_t want, const char *what)
{
	uint64_t t0 = timer_ticks();

	while ((rd32(addr) & mask) != want)
		if (timer_ticks() - t0 > 200 * TICKS_PER_MS) {
			if (ch == NO_CHAN)
				print("FAIL init: %s: ", what);
			else
				print("FAIL init ch%d: %s: ", ch, what);
			print("%08x is %08x, want %08x in %08x\n", addr, rd32(addr), want, mask);
			return -1;
		}
	return 0;
}

/*
 * Close the programming window of the channel's controller (SWCTL.sw_done = 1, TRM 7.6.1) and wait for the
 * acknowledge. Returns 0, or -1 with a FAIL line that names the channel and the step, if the controller does
 * not acknowledge within the 10 ms of ddrctl_sw_done().
 */
int window_close(const struct chan *c, const char *step)
{
	if (!ddrctl_sw_done(c->ctl, 1))
		return 0;
	print("FAIL init ch%d: %s: the controller does not acknowledge sw_done\n", c->ch, step);
	return -1;
}

/*
 * Open the programming window (SWCTL.sw_done = 0) and wait for the acknowledge to go low. Returns 0, or -1
 * with a FAIL line. The check matters for the closing: if the window did not open, the acknowledge is still
 * high and window_close() would report success at once. Every window is opened after the controller's core
 * is out of reset (ctl_release()).
 */
int window_open(const struct chan *c, const char *step)
{
	if (!ddrctl_sw_done(c->ctl, 0))
		return 0;
	print("FAIL init ch%d: %s: the controller does not acknowledge sw_done = 0\n", c->ch, step);
	return -1;
}

/*
 * Address decoding in front of the two channels: which system address reaches which channel, and how the two
 * channels are interleaved. It is in SYS_SGRF, a block the TRM lists without describing its registers, so the
 * register names (soc.h) and the meaning of the values are read from the vendor trainer's writes
 * (research/blob/1-main-detect.md, sections 4 and 9), not from the TRM.
 *
 * v[0]     to SYS_SGRF_DDR_MAP_MODE: enables 0xfff in the upper half; lower half 0x1f8 for interleaved
 *          channels, 0x88 for two channels one after the other, 0x48 for one channel
 * v[1]     to map word 0: number of the address-map layout << 8 | kind of interleaving ("stride") << 4 | 3,
 *          or 2 without interleaving
 * v[2]     to map word 1: always 0
 * v[3..6]  to map words 2 to 5: the address masks of the interleaving, 0 without it
 *
 * The update is a handshake: clear the request bits, write the words, set the request bits, wait for the
 * acknowledge, set one bit in the first word of the CCI block, set the commit bits. What the CCI bit does is
 * not identified. Called by soc_prepare() with a plain map and by handover() in train.c with the final one.
 * Returns 0, or -1 with a FAIL line if the acknowledge does not come.
 */
int sgrf_set_map(const uint32_t v[7])
{
	wr32(SYS_SGRF_DDR_MAP_MODE, v[0]);
	wr_masked(SYS_SGRF_DDR_MAP_UPDATE, SGRF_MAP_UPDATE_REQ, 0);
	for (int i = 0; i < 6; i++)
		wr32(SYS_SGRF_DDR_MAP(i), v[1 + i]);
	wr_masked(SYS_SGRF_DDR_MAP_UPDATE, SGRF_MAP_UPDATE_REQ, SGRF_MAP_UPDATE_REQ);
	if (wait_bits(NO_CHAN, SYS_SGRF_DDR_MAP_STATUS, SGRF_MAP_UPDATE_ACK, SGRF_MAP_UPDATE_ACK, "address map update"))
		return -1;
	wr32(CCI_0000, rd32(CCI_0000) | 1u << 29);
	wr_masked(SYS_SGRF_DDR_MAP_UPDATE, SGRF_MAP_UPDATE_COMMIT, SGRF_MAP_UPDATE_COMMIT);
	return 0;
}

/*
 * One-time SoC setup, before the DDR blocks are touched; first pass only. None of it is in TRM 7.6.3: the
 * writes and their order are taken from the vendor trainer's sequence (research/blob/1-main-detect.md,
 * section 4). The TRM names the registers of the GRF writes; FW_SYSSGRF, PMU0_SGRF and SYS_SGRF have no
 * register description, and what the writes to them do is not identified.
 * Returns 0, or -1 with a FAIL line if a request is not acknowledged.
 */
int soc_prepare(void)
{
	/* No interleaving, two channels: channel 0 at DRAM_BASE, channel 1 at DRAM_CH1_BASE. */
	static const uint32_t plain_map[7] = { HIWORD(0xfff, 0x88), 2, 0, 0, 0, 0, 0 };

	/* FW_SYSSGRF: two plain writes, then a request (bits 5:3) that is acknowledged and taken back */
	wr32(FW_SYSSGRF_0004, rd32(FW_SYSSGRF_0004) | 0x7000);
	wr32(FW_SYSSGRF_0140, 0xffff3fff);
	wr_masked(FW_SYSSGRF_0A80, 0x38, 0x38);
	if (wait_bits(NO_CHAN, FW_SYSSGRF_0AB0, 0x38, 0x38, "firewall request"))
		return -1;
	wr_masked(FW_SYSSGRF_0A80, 0x38, 0);
	/*
	 * awcache_buf_sel_m0..2 [10:8] = 1: the AWCACHE "bufferable" bit of the three CCI AXI masters comes from
	 * awcache_buf_m0..2 [14:12] and no longer from the transaction. Those bits are not written here; their
	 * reset value is 0, non-bufferable.
	 */
	wr_masked(CCI_GRF_CCI_CON3, 0x700, 0x700);
	wr_masked(PMU0_SGRF_0004, 0x4, 0);		/* not identified */
	wr32(PMU1_GRF_SOC_CON7, 24000000);		/* uart0rx_low_dly: 1 s in periods of the 24 MHz oscillator */
	wr_masked(PMU0_GRF_SOC_CON0, 0x6, 0);		/* clk_deepslow_sel [2:1] = 0: from the oscillator's divider */
	wr_masked(SYS_SGRF_0300, 0x8007, 0x8007);	/* not identified */
	if (sgrf_set_map(plain_map))
		return -1;
	/*
	 * Release the DDR pads of both channels from retention, in two steps 1 us apart: first the two rstiov
	 * fields, then the two reton fields. For each: sftena = 0 takes the pads out of retention, and sel = 0
	 * gives the control back to the hardware.
	 */
	wr_masked(PMU0_GRF_SOC_CON4, DDR_IO_RSTIOV_SEL | DDR_IO_RSTIOV_SFTENA, 0);
	udelay(1);
	wr_masked(PMU0_GRF_SOC_CON4, DDR_IO_RETON_SEL | DDR_IO_RETON_SFTENA, 0);
	return 0;
}

/*
 * Step 2: the A PLL in bypass passes the 24 MHz oscillator on, so clk_phy2x is 24 MHz. That is the state
 * after power-on; the write matters in the second pass, which finds the PLL running at the detection point.
 */
void pll_bypass(const struct chan *c)
{
	wr_masked(c->cru + PLL_CON0, PLL_BYPASS, PLL_BYPASS);
}

/*
 * Steps 2 to 14 for one channel: its clocks and resets, with clk_phy2x at 24 MHz. On return the PHY is out of
 * reset and set to LPDDR5 with the clock ratio of the point, clk_dfi runs and clocks the controller, and the
 * controller's core and AXI ports are still in reset: ctl_release() releases them after the static registers
 * are written.
 *
 * Differences from the TRM list, all taken from the vendor trainer's sequence:
 *   - Step 2 also locks the B PLL at the target frequency. That is not done: the B PLL is never used, see
 *     pll_switch().
 *   - Three writes marked "extra" assert resets and gate the clock before the steps release them. The TRM
 *     list starts from the state after power-on; here the second pass arrives with a running channel.
 *   - Step 3 releases the APB resets of PHY and controller. Only the PHY's is released there; the
 *     controller's is pulsed in step 14, where the TRM releases it once more.
 *   - CRU_SOFTRST_CON25/26 are written with the mask 0x7f, which includes the reserved bit 0.
 *   - The waits of 5, 10 and 50 us are the vendor trainer's. The TRM asks for at least 10 periods of
 *     clk_phy2x after steps 4, 5 and 6, which is 0.42 us at 24 MHz.
 */
void chan_reset(const struct chan *c)
{
	/* 2: clk_phy2x = 24 MHz */
	pll_bypass(c);
	/* extra: assert the PHY's APB reset, RESETn (resetn_ddrphy2x) and div_rst_n (resetn_ddrphy2xdiv) */
	wr_masked(c->cru + DCRU_SOFTRST0, RST_PRESETN_PHY | RST_PHY2X | RST_PHY2XDIV,
		  RST_PRESETN_PHY | RST_PHY2X | RST_PHY2XDIV);
	udelay(10);
	/* 3: release the PHY's APB reset */
	wr_masked(c->cru + DCRU_SOFTRST0, RST_PRESETN_PHY, 0);
	/* extra: assert rst_n of the PHY (resetn_dfi), and gate clk_phy2x */
	wr_masked(c->rst_reg, c->rst_dfi, c->rst_dfi);
	wr_masked(c->grf_phy_con0, GRF_PHY2XCLKGATE_ENABLE, 0);
	/* 4: release RESETn of the PHY */
	wr_masked(c->cru + DCRU_SOFTRST0, RST_PHY2X, 0);
	udelay(5);
	/* 5: ddrphy2xclkgate_enable = 1, clk_phy2x reaches the PHY */
	wr_masked(c->grf_phy_con0, GRF_PHY2XCLKGATE_ENABLE, GRF_PHY2XCLKGATE_ENABLE);
	udelay(5);
	/* 6: release div_rst_n, the reset of the PHY's clock divider */
	wr_masked(c->cru + DCRU_SOFTRST0, RST_PHY2XDIV, 0);
	/* 7: assert the resets of the controller's core and AXI ports */
	wr_masked(c->rst_ctl, RST_UPCTL_ALL, RST_UPCTL_ALL);
	udelay(5);
	/* 8: release rst_n of the PHY, at 24 MHz as the TRM asks */
	wr_masked(c->rst_reg, c->rst_dfi, 0);
	udelay(5);
	/* 9, 10: gate clk_phy2x and put the divider back into reset: the clock ratio is set in that state */
	wr_masked(c->grf_phy_con0, GRF_PHY2XCLKGATE_ENABLE, 0);
	wr_masked(c->cru + DCRU_SOFTRST0, RST_PHY2XDIV, RST_PHY2XDIV);
	/*
	 * 11: memory type and clock ratio. CLKMODE_CON: ctrl_phy_clk_2x, and ctrl_phy_mode 2 (clk_dfi : CK : WCK
	 * = 1:1:2) for a point up to WCK 1600 MHz, 4 (1:1:4) above. ctrl_phy_dll_2x comes from the point table:
	 * 1 at the detection point, 0 at WCK 2736 MHz.
	 * GNR_CON0 is written as a whole with the vendor trainer's value for this place: ctrl_ddr_mode = 2,
	 * LPDDR5. phy_config() writes it again with the latencies of the point.
	 */
	wr32(c->phy + CLKMODE_CON, PT_CLKMODE);
	wr32(c->phy + GNR_CON0, PT_GNR_CON0_RESET);
	/* 12, 13: divider out of reset, clock on: clk_dfi runs from here and clocks the controller */
	wr_masked(c->cru + DCRU_SOFTRST0, RST_PHY2XDIV, 0);
	wr_masked(c->grf_phy_con0, GRF_PHY2XCLKGATE_ENABLE, GRF_PHY2XCLKGATE_ENABLE);
	/* 14: the controller's APB reset, as a pulse of 10 us; 50 us before its registers are written */
	wr_masked(c->rst_reg, c->rst_presetn_ctl, c->rst_presetn_ctl);
	udelay(10);
	wr_masked(c->rst_reg, c->rst_presetn_ctl, 0);
	udelay(50);
}

/*
 * The third group of ctl_config(): port and scheduler settings of the controller, values from the vendor
 * trainer's list of per-channel performance settings ("ch_perf" in research/blob/5-scan-handover-data.md).
 * Written while the controller's core is in reset. lp4init.c uses it as well: the vendor trainer leaves the
 * same values on LPDDR4X.
 */
void ctl_perf_config(const struct chan *c)
{
	uint32_t b = c->ctl;

	wr32(b + RFSHMOD0, RFSHMOD0_PER_BANK_REFRESH | 0x36);		/* per-bank refresh, refresh_burst 0x36 */
	for (int n = 0; n < CTL_NPORTS; n++) {
		/*
		 * read side: ordered reads and writes, page match, aging, rd_port_priority 0xff; port 0 also takes
		 * the urgent signal
		 */
		wr32(b + PCFGR(n), n ? PCFGR_RDWR_ORDERED_EN | PCFGR_RD_PORT_PAGEMATCH_EN | PCFGR_RD_PORT_AGING_EN | 0xff :
				       PCFGR_RDWR_ORDERED_EN | PCFGR_RD_PORT_PAGEMATCH_EN | PCFGR_RD_PORT_URGENT_EN |
				       PCFGR_RD_PORT_AGING_EN | 0xff);
		/* write side: page match, aging, wr_port_priority 0xff */
		wr32(b + PCFGW(n), PCFGW_WR_PORT_PAGEMATCH_EN | PCFGW_WR_PORT_AGING_EN | 0xff);
		/*
		 * QoS level that separates region 0 from region 1: rqos_map_level1, and wqos_map_level1 with
		 * wqos_map_level2 = 3. The vendor trainer's list has no such entry for port 1, which keeps its
		 * reset values.
		 */
		if (n != 1) {
			wr32(b + PCFGQOS0(n), n == 2 || n == 3 ? 3 : 2);
			wr32(b + PCFGWQOS0(n), n == 2 || n == 3 ? 0x303 : 0x302);
		}
		wr32(b + PCFGQOS1(n), 0x00000080);		/* rqos_map_timeoutb 0x80 */
		wr32(b + PCFGWQOS1(n), 0x00800080);		/* wqos_map_timeout1 and wqos_map_timeout2 0x80 */
	}
	wr32(b + PCCFG, PCCFG_PAGEMATCH_LIMIT | PCCFG_GO2CRITICAL_EN);
	/* visible_window_limit_rd and _wr 4 (255 commands), delay_switch_write 2 (the reset value) */
	wr32(b + SCHED1, 4u << SCHED1_VISIBLE_WINDOW_LIMIT_RD_SHIFT | 4u << SCHED1_VISIBLE_WINDOW_LIMIT_WR_SHIFT |
			 2u << SCHED1_DELAY_SWITCH_WRITE_SHIFT);
	/*
	 * The reset value with pageclose off, lpr_num_entries 0x2f and bit 15 set. Bit 15 is
	 * lpddr4_opt_act_timing, which the TRM says is ignored when the memory is not LPDDR4.
	 */
	wr32(b + SCHED0, SCHED0_OPT_VPRW_SCH | SCHED0_LPDDR5_OPT_ACT_TIMING | SCHED0_LPDDR4_OPT_ACT_TIMING |
			 0x2fu << SCHED0_LPR_NUM_ENTRIES_SHIFT | SCHED0_OPT_WRCAM_FILL_LEVEL | SCHED0_RDWR_SWITCH_POLICY_SEL);
}

/*
 * Step 15: the controller's registers, written while its core is in reset, which is when the fields that the
 * TRM marks "static" may be written (ddrctl.h lists the programming modes). The address map, also part of
 * step 15, is in ctl_addrmap().
 *
 * Three groups:
 *   - the timing set of the point: the registers of frequency set 0 that pt_ctl_off[] lists, with the values
 *     tools/gen_point.py and tools/lp5model.py compute;
 *   - constants that depend at most on the number of ranks. Their values are those the vendor trainer writes
 *     for LPDDR5 (research/blob/2-ctl-phy-config.md, 3.5);
 *   - port and scheduler settings, values from the vendor trainer's list of per-channel performance settings
 *     ("ch_perf" in research/blob/5-scan-handover-data.md).
 * RFSHMOD0, SCHED0 and SCHED1 are in the third group. The vendor trainer writes them in its second group as
 * well, with general values (RFSHMOD0 0x10f, SCHED0 0x80011f18, SCHED1 0x3000) that its list replaces before
 * the core leaves reset, and it applies the list in its final pass only. Here each of the three is written
 * once, with the list's value, in both passes.
 */
static void ctl_config(const struct chan *c, const struct lp5_geom *g)
{
	uint32_t b = c->ctl;

	/* timing set 0 of the point */
	for (unsigned i = 0; i < PT_NCTL; i++)
		wr32(b + pt_ctl_off[i], pt->ctl[i]);

	/*
	 * wck_on: the WCK always-on mode. The point table has it on at the detection point and off at WCK
	 * 2736 MHz. The PHY is set to match in phy_config() (WCK2CKSYNC_CON0, SCHD_CMD_CON0: step 42), and the
	 * memory by MR18 OP[4].
	 */
	wr32(b + MSTR4, PT_MSTR4);
	/* LPDDR5, burst_rdwr = 8: bursts of 16, as the TRM requires for LPDDR5; active_ranks: one bit per rank */
	wr32(b + MSTR0, MSTR0_LPDDR5 | 8u << MSTR0_BURST_RDWR_SHIFT | ((1u << g->ranks) - 1) << MSTR0_ACTIVE_RANKS_SHIFT);
	wr32(b + ZQCTL2, ZQCTL2_DIS_SRX_ZQCL);		/* no ZQ calibration at self-refresh exit */
	/* no update requests at intervals from the controller; update requests of the PHY are acknowledged */
	wr32(b + DFIUPD0, DFIUPD0_DIS_AUTO_CTRLUPD | DFIUPD0_DFI_PHYUPD_EN);
	wr32(b + DBICTL, DBICTL_DM_EN);			/* data mask on, no data bus inversion (also the reset value) */
	/* the times of the controller's memory init: pre_cke_x1024 and post_cke_x1024, dram_rstn_x1024 */
	wr32(b + INITTMG0, PT_INITTMG0);
	wr32(b + INITTMG1, PT_INITTMG1);
	/* rd_pghit_num_thresh 4, wr_pghit_num_thresh 4, wrcam_highthresh 2 (the reset values), wrcam_lowthresh 0x10 */
	wr32(b + SCHED3, 0x04040210);
	/*
	 * SCHED5, offset 0x10394, is not in the TRM register list: the last scheduler register there is SCHED4
	 * at 0x10390. The register and the value are taken from the vendor trainer's sequence. The value equals
	 * the reset value of SCHED3. What the register does is not known.
	 */
	wr32(b + SCHED5, 0x04040208);
	/* max_rank_wr 15, max_rank_rd 15: up to 15 accesses in a row to one rank before the other gets its turn */
	wr32(b + RANKCTL, 15u << RANKCTL_MAX_RANK_WR_SHIFT | 15u << RANKCTL_MAX_RANK_RD_SHIFT);
	wr32(b + HWLPCTL, HWLPCTL_HW_LP_EXIT_IDLE_EN | HWLPCTL_HW_LP_EN);	/* the reset value */
	/* DFI low-power handshake with the PHY for power-down and self-refresh; dfi_lp_data_req_en is 1 after reset */
	wr32(b + DFILPCFG0, DFILPCFG0_DFI_LP_DATA_REQ_EN | DFILPCFG0_DFI_LP_EN_SR | DFILPCFG0_DFI_LP_EN_PD);
	wr32(b + CLKGATECTL, 0);		/* bsm_clk_on = 0: bsm_clk may be gated in every state it covers */
	/* chip selects of the data active high; dfi_init_complete_en at its reset value 1 until ctl_release() */
	wr32(b + DFIMISC, DFIMISC_DFI_DATA_CS_POLARITY | DFI_INIT_COMPLETE_EN);
	/*
	 * Derating, switched on at the end of lp5_init(1). active_derate_byte_rank0 and _rank1 = 1: byte 0 of the
	 * MR4 answer of each rank is used; the TRM does not allow 0 once derate_enable is set. On byte-mode
	 * memory byte 1 is another die with an MR4 of its own, which this setting leaves out.
	 */
	wr32(b + DERATECTL1, 1);
	wr32(b + DERATECTL2, 1);
	wr32(b + DERATECTL6, DERATECTL6_DERATE_MR4_TUF_DIS);	/* ignore the update flag MR4 OP[7]: the TRM recommends 1 */
	/* the reset value: PHY master interface on, dfi_phymstr_blk_ref_x32 0x80 */
	wr32(b + DFIPHYMSTR, 0x80u << DFIPHYMSTR_DFI_PHYMSTR_BLK_REF_X32_SHIFT | DFIPHYMSTR_DFI_PHYMSTR_EN);
	/*
	 * t_zq_reset_nop 0x20 (the reset value) and t_zq_short_interval_x1024 0xf0000, the interval of the
	 * automatic ZQ commands in units of 1024 clock periods. Written to all four frequency sets; only set 0
	 * is in use.
	 */
	for (int f = 0; f < CTL_NFREQ; f++)
		wr32(b + ZQSET1TMG1(f), 0x020f0000);

	ctl_perf_config(c);		/* third group */

	wr32(b + ZQCTL0, ZQCTL0_DIS_AUTO_ZQ);	/* no automatic ZQ commands yet: zq_calibrate() switches them on */
	wr32(b + MSTR2, 0);			/* target_frequency: timing set 0 */
}

/*
 * Step 23, the I/O settings of the PHY before its ZQ calibration, together with the reference voltages and
 * the termination that the TRM lists as steps 31 and 32, after the memory init. The values are board
 * settings from tools/gen_point.py (BOARD_NO_ODT, BOARD_ODT), which has them from the vendor trainer's writes.
 *
 * TRM DDRPHY_ZQ_CON0: the drive and termination fields of that register take effect at a 0 to 1 change of
 * zq_manual_str or during a frequency change. zq_calibrate() and pll_switch() come later in the sequence.
 */
void phy_zq_config(const struct chan *c)
{
	wr32(c->phy + ZQ_CON0, PT_ZQ_CON0);	/* drive strength and termination of the command pads, calibration control */
	wr32(c->phy + ZQ_CON3, PT_ZQ_CON3);	/* drive strength of the two data bytes and of CK */
	wr32(c->phy + ZQ_CON5, PT_ZQ_CON5);	/* drive strength of CKE0, CKE1 and RESET */
	wr32(c->phy + ZQ_CON6, PT_ZQ_CON6);	/* termination of the two data bytes */
	/* ctrl_rodt_disable = 0: the PHY's termination for reads stays on. phy_config() writes CAL_CON2 again. */
	wr32(c->phy + CAL_CON2, PT_CAL_CON2_ZQ);
	wr32(c->phy + ZQ_CON9, PT_ZQ_CON9);	/* reference voltage of the data receivers */
	/* the receivers of the two read strobes, with their reference voltage code */
	wr32(c->phy + TESTILP5_DQS0, PT_TESTILP5_DQS);
	wr32(c->phy + TESTILP5_DQS1, PT_TESTILP5_DQS);
}

/*
 * Step 15, second part: the address map of the controller, ADDRMAP1 to ADDRMAP12. Every field says which bit
 * of the controller's internal address (the TRM's HIF address) is one bit of the rank, bank, column or row
 * address: HIF bit = field value + the internal base that the TRM gives for the field. A field of all ones
 * marks its address bit as not used.
 *
 * The two tables are entries 6 and 2 of the vendor trainer's address map table (research/blob/1-main-detect.md,
 * 2.5). Decoded with the TRM's bases they have the low part in common:
 *   HIF 3 column bit 3, HIF 4 bank group bit 0, HIF 5 to 10 column bits 4 to 9, HIF 11 bank group bit 1,
 *   HIF 12 and 13 bank bits 0 and 1; column bit 10 and bank bit 2 not used
 * and differ in the place of the rank bit:
 *   map_rank_low   layout 6, for two ranks with the same number of row bits: the rank bit is HIF 14, directly
 *                  below the row bits, which start at HIF 15;
 *   map_rank_high  layout 2, for everything else: the row bits start at HIF 14 and the rank bit is above
 *                  them. The table has it at HIF 31; the code below moves it down to the bit above the top
 *                  row bit of the larger rank, or marks it not used for a single rank.
 * ADDRMAP1 has only addrmap_cs_bit0 in bits 5:0; the TRM lists bits 31:6 as reserved. The 0x3f in each of
 * its upper bytes is the vendor table's. For a single rank the vendor trainer writes the register a second
 * time, as 0x0000003f (traces/blob-v1.15-writes-rock4d.txt); the one write made here is 0x3f3f3f3f then,
 * which differs from that in the reserved bits only.
 *
 * Besides writing the registers, the function stores the number of the layout, 6 or 2, in g->ddrconfig:
 * handover() in train.c needs it again for the SYS_SGRF map.
 */
static void ctl_addrmap(const struct chan *c, struct lp5_geom *g)
{
	static const uint32_t map_rank_low[] = {
		[1] = 0x3f3f3f08, [3] = 0x003f0909, [4] = 0x00000701, [5] = 0x1f010101, [6] = 0x01010100,
		[7] = 0x1f090909, [8] = 0x09090909, [9] = 0x09090909, [10] = 0x09090909, [11] = 0x00000909,
	}, map_rank_high[] = {
		[1] = 0x3f3f3f19, [3] = 0x003f0909, [4] = 0x00000701, [5] = 0x1f010101, [6] = 0x01010100,
		[7] = 0x1f080808, [8] = 0x08080808, [9] = 0x08080808, [10] = 0x08080808, [11] = 0x00000808,
	};
	uint32_t map[13] = { 0 };
	unsigned maxrow = g->row[0] > g->row[1] ? g->row[0] : g->row[1];

	g->ddrconfig = g->ranks != 1 && g->row[0] == g->row[1] ? 6 : 2;
	for (int i = 1; i <= 11; i++)
		map[i] = g->ddrconfig == 6 ? map_rank_low[i] : map_rank_high[i];
	/*
	 * Row bits, 5-bit fields 8 apart: ADDRMAP7 has row bits 17 to 14 from the top, ADDRMAP8 13 to 10. The
	 * tables are for 17 row bits, with row bit 17 not used (0x1f). The internal bases of these fields rise
	 * by one per row bit, so the same field value in all of them puts the row bits side by side.
	 */
	if (maxrow > 17)	/* 18 row bits: row bit 17 gets the field value of row bit 14 */
		map[7] = (map[7] & ~(0x1fu << 24)) | (map[7] & 0x1f) << 24;
	for (unsigned r = 18; r > maxrow; r--)		/* fewer: row bit r - 1 is not used */
		map[r > 14 ? 7 : 8] |= 0x1fu << 8 * ((r - 15) & 3);
	/*
	 * Rank bit. One rank: not used (63). Two ranks: not higher than the first bit above the address bits of
	 * the larger rank, col + bk + maxrow. That can only change map_rank_high.
	 */
	if (g->ranks == 1)
		map[1] |= ADDRMAP1_ADDRMAP_CS_BIT0_MASK;
	else if ((map[1] & ADDRMAP1_ADDRMAP_CS_BIT0_MASK) + ADDRMAP1_ADDRMAP_CS_BIT0_BASE >
		 (unsigned)g->col + g->bk + maxrow)
		map[1] = (map[1] & ~ADDRMAP1_ADDRMAP_CS_BIT0_MASK) |
			 (g->col + g->bk + maxrow - ADDRMAP1_ADDRMAP_CS_BIT0_BASE);
	/*
	 * A density of 3/4 of a power of two: nonbinary_device_density = row bits - 13 tells the controller that
	 * the addresses with the two top row bits both 1, the top quarter, do not exist. Only the row bits of
	 * rank 0 are looked at, as in the vendor trainer.
	 */
	if (g->row_3_4 && g->row[0] > 13)
		map[12] = g->row[0] - 13;

	wr32(c->ctl + ADDRMAP(1), map[1]);
	for (int i = 3; i <= 11; i++)
		wr32(c->ctl + ADDRMAP(i), map[i]);
	if (map[12])
		wr32(c->ctl + ADDRMAP(12), map[12]);
}

/*
 * Steps 16 and 18 to 21: release the controller's core and AXI ports from reset, clear dfi_init_complete_en
 * so that the controller does not start its memory init before the DFI handshake of lp5_init(), and enable
 * the ports.
 *
 * Differences from the TRM list, taken from the vendor trainer's sequence:
 *   - The ports are switched off and OPCTRL1.dis_hif is set around steps 18 to 20. That is the condition the
 *     TRM gives for writing dfi_init_complete_en, a quasi-dynamic field of group 3 (TRM 7.6.1).
 *   - Step 17 (RFSHCTL0.dis_auto_refresh = 1 and the low-power enables in PWRCTL = 0) is not done: this file
 *     writes neither register.
 * Returns 0, or -1 with a FAIL line if the controller does not acknowledge the end of the programming window.
 */
int ctl_release(const struct chan *c)
{
	/* 16: core and AXI ports out of reset */
	wr_masked(c->rst_ctl, RST_UPCTL_ALL, 0);
	/* no requests from the ports */
	wr32(c->ctl + OPCTRL1, rd32(c->ctl + OPCTRL1) | OPCTRL1_DIS_HIF);
	for (int n = 0; n < CTL_NPORTS; n++)
		wr32(c->ctl + PCTRL(n), 0);
	/* 18 to 20 */
	if (window_open(c, "controller out of reset"))
		return -1;
	wr32(c->ctl + DFIMISC, rd32(c->ctl + DFIMISC) & ~DFI_INIT_COMPLETE_EN);
	if (window_close(c, "controller out of reset"))
		return -1;
	/* 21: ports on */
	for (int n = 0; n < CTL_NPORTS; n++)
		wr32(c->ctl + PCTRL(n), PCTRL_PORT_EN);
	wr32(c->ctl + OPCTRL1, rd32(c->ctl + OPCTRL1) & ~OPCTRL1_DIS_HIF);
	return 0;
}

/*
 * MR18 for the number of ranks: OP[2:0] is the WCK termination in the memory. One rank on the line takes
 * 40 ohm (code 6) where two take 80 ohm each (code 3, which the point table has for a point with
 * termination). Seen in the vendor trainer's writes on a single-rank board.
 */
static unsigned mr18(const struct lp5_geom *g)
{
	return g->ranks == 1 && (PT_MR18 & 7) == 3 ? (PT_MR18 & ~7u) | 6 : PT_MR18;
}

/*
 * Step 22: the PHY registers that depend on the point, such as latencies and burst length. All values come
 * from the point table (tools/gen_point.py), except for the two that depend on the number of ranks.
 *
 * Difference from the TRM list, taken from the vendor trainer's sequence: the settings that the TRM places
 * after the DLL lock are written here as well, before the DFI init. These are step 39 (LP_CON0: wck_enable,
 * ctrl_scheduler_en, ctrl_dqs_drv_off; GNR_CON0.wdqs_oen_mode), step 40 (WCK2CKSYNC_CON1 and the gate and
 * read settings in CAL_CON2) and step 42 (WCK2CKSYNC_CON0.WCK_MODE_APB and SCHD_CMD_CON0.CAS_EN_APB).
 */
static void phy_config(const struct chan *c, const struct lp5_geom *g)
{
	uint32_t p = c->phy;

	/* timings of the commands that the PHY's own scheduler sends (trainings, periodic work) */
	wr32(p + SCHD_TIME_CON0, PT_SCHD_TIME_CON0);
	wr32(p + SCHD_TIME_CON1, PT_SCHD_TIME_CON1);
	wr32(p + SCHD_TIME_CON2, PT_SCHD_TIME_CON2);
	wr32(p + WCK2CKSYNC_CON1, PT_WCK2CKSYNC_CON1);	/* 40: timing of the WCK start */
	/*
	 * 42: with the WCK always-on mode (MSTR4.wck_on, the detection point) WCK_MODE_APB = 1 and CAS_EN_APB =
	 * 0; with always-on mode disabled (the operating point) WCK_MODE_APB = 0 and CAS_EN_APB = 1.
	 */
	wr32(p + WCK2CKSYNC_CON0, PT_WCK2CKSYNC_CON0);
	wr32(p + SCHD_CMD_CON0, PT_SCHD_CMD_CON0);
	/* mode register values the PHY needs for its own commands */
	wr32(p + LP5_MR_OP0, PT_MR16 << 24 | PT_MR12 << 16 | PT_MR11 << 8 | PT_MR10);
	wr32(p + LP5_MR_OP1, mr18(g) << 8 | PT_MR17_R0);
	wr32(p + LP5_MR_OP2, (PT_MR3 << 8 | PT_MR2) << 16 | PT_MR3 << 8 | PT_MR2);
	wr32(p + SCHD_TIME_CON3, PT_SCHD_TIME_CON3);	/* burst length */
	wr32(p + RANK1_CON0, PT_RANK1_CON0);		/* read latency of rank 1 */
	/* freq_train: the frequency in MHz; per_dvfs_train_disable = 1; dvfs_mode 0, the base register set */
	wr32(p + DVFS_CON, PT_DVFS_CON);
	/*
	 * Master DLL. ctrl_force = 0x2ef is the lock value step 24 prescribes for the init below 100 MHz with
	 * the DLL off; lp5_init() switches the DLL off (ctrl_dll_on = 0) before the DFI init.
	 */
	wr32(p + MDLL_CON0, PT_MDLL_CON0);
	/*
	 * wr_per_rank_en: write delays per rank, which needs write training of both ranks. On a channel with one
	 * rank it is cleared, and the PHY uses the rank in cs_default [31:30]. rd_per_rank_en [28] stays set
	 * also then. Both as in the vendor trainer's writes on a single-rank board.
	 */
	wr32(p + CAL_CON0, g->ranks == 1 ? PT_CAL_CON0 & ~CAL_CON0_WR_PER_RANK_EN : PT_CAL_CON0);
	wr32(p + CAL_CON2, PT_CAL_CON2);		/* 40: gate and read window settings */
	wr32(p + GNR_CON0, PT_GNR_CON0);		/* read latency of rank 0, burst length; 39: wdqs_oen_mode */
	wr32(p + LP_CON0, PT_LP_CON0);			/* 39: wck_enable, ctrl_scheduler_en, ctrl_dqs_drv_off */
	wr32(p + CAL_CON3, PT_CAL_CON3);
	wr32(p + TESTIRCV_CON0, PT_TESTIRCV_CON0);	/* receiver test mode of the two strobes, bias currents */
	wr32(p + CAL_CON1, PT_CAL_CON1);
}

/*
 * A 0 to 1 change of OFFSETD_CON0.ctrl_resync makes the PHY take over its delay settings and reset its FIFO
 * pointers; the TRM wants the bit back at 0 afterwards. resync() in train.c is the same pulse.
 */
static void phy_resync(uint32_t phy)
{
	wr32(phy + OFFSETD_CON0, rd32(phy + OFFSETD_CON0) | OFFSETD_CON0_CTRL_RESYNC);
	wr32(phy + OFFSETD_CON0, rd32(phy + OFFSETD_CON0) & ~OFFSETD_CON0_CTRL_RESYNC);
}

/*
 * Step 29: the mode register writes, through the controller (ddrctl_mrw()). Which registers and in which
 * order is taken from the vendor trainer's sequence (research/blob/2-ctl-phy-config.md, 4.5); the values come
 * from the point table. An entry goes to the ranks in its mask that are fitted.
 * Returns 0, or -1 with a FAIL line if a write does not go out.
 */
static int mode_registers(const struct chan *c, const struct lp5_geom *g)
{
	/* ranks: bit 0 rank 0, bit 1 rank 1 */
	const struct { uint8_t ranks, mr, op; } mrs[] = {
		{ 3, 1, PT_MR1 }, { 3, 2, PT_MR2 }, { 3, 3, PT_MR3 }, { 3, 10, PT_MR10 },
		{ 1, 11, PT_MR11 }, { 2, 11, PT_MR11 & 0x8f },	/* no CA ODT on rank 1 */
		{ 3, 12, PT_MR12 },
		{ PT_BYTEMODE ? 3 : 0, 12, PT_MR12 | 0x80 },	/* byte mode: the same for the upper byte's die */
		{ 3, 13, PT_MR13 }, { 3, 14, PT_MR14 }, { 3, 15, PT_MR15 },
		{ 1, 17, PT_MR17_R0 }, { 2, 17, PT_MR17_R1 },
		{ 3, 18, mr18(g) }, { 3, 20, PT_MR20 }, { 3, 25, PT_MR25 }, { 3, 41, PT_MR41 },
	};

	for (unsigned i = 0; i < sizeof(mrs) / sizeof(mrs[0]); i++) {
		unsigned ranks = mrs[i].ranks & ((1u << g->ranks) - 1);

		/* keep = 0: MRCTRL0.sw_init_int is 0 from the first write on, see lp5_init() */
		if (ranks && ddrctl_mrw(c->ctl, ranks, mrs[i].mr, mrs[i].op, 0)) {
			print("FAIL init ch%d: MR%u write\n", c->ch, mrs[i].mr);
			return -1;
		}
	}
	return 0;
}

/*
 * Three things in the order of the vendor trainer's sequence:
 *   1. ZQ calibration of the memory, not in the TRM list: with the automatic ZQ commands off, one command on
 *      request of software, then automatic ZQ on. From here the controller sends ZQ commands at the interval
 *      ZQSET1TMG1.t_zq_short_interval_x1024 that ctl_config() wrote. The TRM's description of
 *      OPCTRLCMD.zq_calib_short advises against the request while the controller is in Init mode; here it
 *      comes before the wait for normal mode.
 *   2. Step 30: wait until the controller reports normal operating mode, the end of its memory init.
 *   3. Step 33: ZQ calibration of the PHY's own drivers. The TRM step looks at zq_done only; here the result
 *      in ZQ_CON1 is also read and printed, one line per channel.
 * Returns 0, or -1 with a FAIL line if a wait runs out. The PHY's own fail flag, zq_mon, is printed with the
 * codes and does not end the run.
 * Part 1 is mem_zq_calibrate() and part 3 phy_zq_calibrate(): lp4init.c calls the two in another order.
 */
int mem_zq_calibrate(const struct chan *c)
{
	uint32_t b = c->ctl;

	wr32(b + ZQCTL0, rd32(b + ZQCTL0) | ZQCTL0_DIS_AUTO_ZQ);
	if (wait_bits(c->ch, b + OPCTRLSTAT, OPCTRLSTAT_ZQ_CALIB_SHORT_BUSY, 0, "ZQ command idle"))
		return -1;
	wr32(b + OPCTRLCMD, rd32(b + OPCTRLCMD) | OPCTRLCMD_ZQ_CALIB_SHORT);
	if (wait_bits(c->ch, b + OPCTRLSTAT, OPCTRLSTAT_ZQ_CALIB_SHORT_BUSY, 0, "ZQ command"))
		return -1;
	wr32(b + ZQCTL0, rd32(b + ZQCTL0) & ~ZQCTL0_DIS_AUTO_ZQ);
	return 0;
}

/* Part 3 of zq_calibrate(), step 33: the ZQ calibration of the PHY's own drivers, with the report line. */
int phy_zq_calibrate(const struct chan *c)
{
	uint32_t p = c->phy, zq;

	/*
	 * ctrl_zq_clk_div = 7: the ZQ clock is clk_dfi / ((7 + 1) * 2). The TRM wants the field set before the
	 * first calibration, between 1 and 7, and not changed afterwards.
	 */
	wr32(p + ZQ_CON2, (rd32(p + ZQ_CON2) & ~ZQ_CON2_CTRL_ZQ_CLK_DIV_MASK) | 7);
	/* zq_manual_mode = 1, long calibration; the clock divider on for the time of the calibration */
	wr32(p + ZQ_CON0, (rd32(p + ZQ_CON0) & ~ZQ_CON0_ZQ_MANUAL_MODE_MASK) | 1u << ZQ_CON0_ZQ_MANUAL_MODE_SHIFT |
			  ZQ_CON0_ZQ_CLK_DIV_EN);
	wr32(p + ZQ_CON0, rd32(p + ZQ_CON0) | ZQ_CON0_ZQ_MANUAL_STR);
	if (wait_bits(c->ch, p + ZQ_CON1, ZQ_CON1_ZQ_DONE, ZQ_CON1_ZQ_DONE, "PHY ZQ calibration"))
		return -1;
	/*
	 * The result, read while zq_manual_str is still 1: TRM DDRPHY_ZQ_CON1 describes zq_done as the answer to
	 * that bit and does not say whether the result fields outlast it.
	 */
	zq = rd32(p + ZQ_CON1);
	wr32(p + ZQ_CON0, rd32(p + ZQ_CON0) & ~(ZQ_CON0_ZQ_MANUAL_STR | ZQ_CON0_ZQ_CLK_DIV_EN));
	/*
	 * zq_pmon and zq_nmon are the codes the calibration found for pull-up and pull-down, 3 bits each. zq_mon
	 * = 1 is the PHY's "calibration failed", the only failure indication the TRM documents. The TRM does not
	 * say which values of zq_pending and zq_cal_fsm are normal, so the line shows the whole register as well.
	 * The flag is reported and not judged: it was read as 1 here in many runs on a ROCK 4D and in a few on an
	 * 8 GB board that then passed every memory test, and it is set in a register dump taken after the vendor
	 * trainer on an 8 GB board. The vendor trainer waits for zq_done and reads nothing else of this register.
	 */
	print("init ch%d: PHY ZQ codes: pull-up %u, pull-down %u, zq_mon %u (ZQ_CON1 %08x)\n", c->ch,
	      (zq & ZQ_CON1_ZQ_PMON_MASK) >> ZQ_CON1_ZQ_PMON_SHIFT,
	      (zq & ZQ_CON1_ZQ_NMON_MASK) >> ZQ_CON1_ZQ_NMON_SHIFT, !!(zq & ZQ_CON1_ZQ_MON), zq);
	return 0;
}

/* The three parts in order, for LPDDR5: see the comment above mem_zq_calibrate(). */
static int zq_calibrate(const struct chan *c)
{
	if (mem_zq_calibrate(c) ||
	    wait_bits(c->ch, c->ctl + STAT, STAT_OPERATING_MODE_MASK, STAT_OPERATING_MODE_NORMAL, "normal operating mode"))
		return -1;
	return phy_zq_calibrate(c);
}

/*
 * Step 34 for one channel: clk_phy2x from 24 MHz to the frequency of the point, inside the frequency-change
 * handshake between controller and PHY: dfi_init_start high, PHY clock stopped, new clock, dfi_init_start
 * low, dfi_init_complete high again.
 *
 * Differences from the TRM list, taken from the vendor trainer's sequence:
 *   - Which PLL. Each channel has two (TRM 7.3.2). In the TRM the A PLL stays in bypass at 24 MHz, the B PLL
 *     is locked at the target frequency beforehand (step 2), and step 34 only moves the clock mux
 *     DDRnCRU_CLKSEL_CON00[0] to the B PLL. Here, as in the vendor trainer's init, the A PLL does both: it
 *     is reprogrammed and locked again while the PHY clock is gated and the divider is in reset, the mux is
 *     written to 0, the A PLL, and the B PLL is never touched. PLL_CON0 to PLL_CON6 in soc.h are the A PLL.
 *     chan_reset() therefore starts by putting the A PLL back into bypass.
 *   - dvfs_clk_mode = 0 in DDR_GRF_CHx_PHY_CON0 is not in the TRM list.
 *   - The item "PCLK of DDRPHY to high frequency" of step 34 is not done here: lp5_init() restores
 *     pclk_ddr_root after both channels have switched.
 * TRM DnAPLL_CON0 and CON1: the PLL has to be in reset (resetb = 1) while M or P change, M is 64 to 1023,
 * S 0 to 6.
 * div_reset = 0 leaves out the reset of the PHY's clock divider: the vendor trainer does not assert it for
 * LPDDR4X, and writes the release all the same. lp5_init() passes 1.
 * Returns 0, or -1 with a FAIL line if a wait runs out or a programming window is not acknowledged.
 */
int pll_switch(const struct chan *c, int div_reset)
{
	uint32_t b = c->ctl;

	/* dfi_init_complete_en = 0, dfi_init_start = 1; the PHY answers by taking dfi_init_complete low */
	if (window_open(c, "dfi_init_start before the PLL switch"))
		return -1;
	wr32(b + DFIMISC, rd32(b + DFIMISC) & ~DFI_INIT_COMPLETE_EN);
	wr32(b + DFIMISC, rd32(b + DFIMISC) | DFI_INIT_START);
	if (window_close(c, "dfi_init_start before the PLL switch") ||
	    wait_bits(c->ch, b + DFISTAT, DFISTAT_DFI_INIT_COMPLETE, 0, "dfi_init_complete low before the PLL switch"))
		return -1;
	/* gate clk_phy2x, put the PHY's clock divider into reset */
	wr_masked(c->grf_phy_con0, GRF_PHY2XCLKGATE_ENABLE, 0);
	if (div_reset) {
		udelay(1);
		wr_masked(c->cru + DCRU_SOFTRST0, RST_PHY2XDIV, RST_PHY2XDIV);
	}
	wr_masked(c->grf_phy_con0, GRF_PHY_DVFS_CLK_MODE_MASK, 0);	/* dvfs_clk_mode = 0: normal mode */

	/* the A PLL: bypass, reset, new dividers, out of reset, wait for the lock, bypass off */
	pll_bypass(c);
	wr_masked(c->cru + PLL_CON1, PLL_RESETB, PLL_RESETB);
	wr_masked(c->cru + PLL_CON0, PLL_M_MASK, PT_PLL_M);
	wr_masked(c->cru + PLL_CON1, PLL_S_P_MASK, PT_PLL_S << PLL_S_SHIFT | 1);	/* p = 1 */
	/*
	 * k = 0: no fraction. PLL_CON2 has no write enables: the TRM lists its bits 31:16 as reserved. The
	 * 0xffff there is the vendor trainer's.
	 */
	wr32(c->cru + PLL_CON2, 0xffff0000);
	wr_masked(c->cru + PLL_CON1, PLL_RESETB, 0);
	if (wait_bits(c->ch, c->cru + PLL_CON6, PLL_LOCK, PLL_LOCK, "PLL lock"))
		return -1;
	wr_masked(c->cru + PLL_CON0, PLL_BYPASS, 0);

	wr_masked(c->cru + DCRU_CLKSEL0, CLK_DDRPHY2X_SEL, 0);		/* clk_phy2x from the A PLL */
	/* divider out of reset, clock on */
	wr_masked(c->cru + DCRU_SOFTRST0, RST_PHY2XDIV, 0);
	wr_masked(c->grf_phy_con0, GRF_PHY2XCLKGATE_ENABLE, GRF_PHY2XCLKGATE_ENABLE);
	/* dfi_init_start = 0; the PHY answers with dfi_init_complete high when it runs at the new frequency */
	if (window_open(c, "dfi_init_start = 0 after the PLL switch"))
		return -1;
	wr32(b + DFIMISC, rd32(b + DFIMISC) & ~DFI_INIT_START);
	if (window_close(c, "dfi_init_start = 0 after the PLL switch") ||
	    wait_bits(c->ch, b + DFISTAT, DFISTAT_DFI_INIT_COMPLETE, DFISTAT_DFI_INIT_COMPLETE,
		      "dfi_init_complete after the PLL switch"))
		return -1;
	/* dfi_init_complete_en = 1: tells the controller that the frequency change is over */
	if (window_open(c, "dfi_init_complete_en after the PLL switch"))
		return -1;
	wr32(b + DFIMISC, rd32(b + DFIMISC) | DFI_INIT_COMPLETE_EN);
	return window_close(c, "dfi_init_complete_en after the PLL switch");
}

/*
 * Steps 35 to 38 for one channel: switch the PHY's master DLL on and wait for its lock. Turning the DLL on
 * takes the PHY's dfi_init_complete low, which the controller must not see (TRM step 35): for that time
 * the controller is shown a dfi_init_complete of 1 from DDR_GRF_CHx_PHY_CON0.
 * After step 38 the GRF's dfi_init_complete value is also set back to 0, as the vendor trainer does; the TRM
 * list ends with the select bit.
 * Returns 0, or -1 with a FAIL line if the DLL does not lock.
 */
int dll_lock(const struct chan *c)
{
	uint32_t p = c->phy;

	/* 35: value 1, then select the GRF's value */
	wr_masked(c->grf_phy_con0, GRF_DFI_INIT_COMPLETE, GRF_DFI_INIT_COMPLETE);
	wr_masked(c->grf_phy_con0, GRF_DFI_INIT_COMPLETE_SEL, GRF_DFI_INIT_COMPLETE_SEL);
	/* 36, 37: ctrl_dll_on = 1 with ctrl_start = 0, then ctrl_start = 1, wait for ctrl_locked */
	wr32(p + MDLL_CON0, (rd32(p + MDLL_CON0) & ~(MDLL_DLL_ON | MDLL_DLL_START)) | MDLL_DLL_ON);
	wr32(p + MDLL_CON0, rd32(p + MDLL_CON0) | MDLL_DLL_START);
	if (wait_bits(c->ch, p + MDLL_CON1, MDLL_LOCKED, MDLL_LOCKED, "DLL lock"))
		return -1;
	/* 38: back to the PHY's own dfi_init_complete */
	wr_masked(c->grf_phy_con0, GRF_DFI_INIT_COMPLETE_SEL, 0);
	wr_masked(c->grf_phy_con0, GRF_DFI_INIT_COMPLETE, 0);
	return 0;
}

/*
 * QoS and urgency settings of the bus in front of the controllers. Not in TRM 7.6.3: the list and its values
 * are the vendor trainer's list of common performance settings ("com_perf" in research/blob/1-main-detect.md,
 * 2.7), which it applies in its final pass only, and so does lp5_init(). Whether memory access works without
 * them was not tested.
 *
 * The TRM describes the GRF registers: the DDR_GRF ones belong to the urgent_ctrl and mask_ctrl logic around
 * the controller's AXI ports (TRM 7.3.1.1, 7.3.1.2). It lists the INTERCONNECT block in the address map only,
 * so the seven registers there are written by offset, meaning not identified.
 */
void bus_settings(void)
{
	static const struct { uint32_t addr, val; } v[] = {
		/*
		 * awqos_hs_ctrl [5:3] = 4, arqos_hs_ctrl [2:0] = 4. The value is the one in the vendor trainer's
		 * trace; its bits 10:8 have no write enable in 0x3f and are not written (soc_prepare() set them).
		 */
		{ CCI_GRF_CCI_CON3, 0x003f0724 },
		/* urgent_sel = 1, urgent = 1, for each of the four */
		{ NPU_GRF_URGENT_CON(0), HIWORD(0x1ff, 0x101) }, { NPU_GRF_URGENT_CON(1), HIWORD(0x1ff, 0x101) },
		{ NPU_GRF_URGENT_CON(2), HIWORD(0x1ff, 0x101) }, { NPU_GRF_URGENT_CON(3), HIWORD(0x1ff, 0x101) },
		/* write and LPR credit thresholds: high 0x40, low 0x10; wr_credit_en and lpr_credit_en stay 0 */
		{ DDR_GRF_COMMON_CON5, 0x40104010 },
		/* arqos_urgent_en: port 0; awqos_urgent_en: none */
		{ DDR_GRF_CHA_CON13, HIWORD(0x1f1f, 0x0001) }, { DDR_GRF_CHB_CON13, HIWORD(0x1f1f, 0x0001) },
		/* press_ar_th, 3 bits per port: 2, 0, 3, 0, 2 for ports 0 to 4; press_aw_th 0 */
		{ DDR_GRF_CHA_CON14, 0x000020c2 }, { DDR_GRF_CHB_CON14, 0x000020c2 },
		/* press_rdwr_order: all five ports; press_queue_wait_limit 0; press_policy 2 */
		{ DDR_GRF_CHA_CON16, HIWORD(0x1f7f, 0x1f02) }, { DDR_GRF_CHB_CON16, HIWORD(0x1f7f, 0x1f02) },
		/* pa_mask_urgent_en 0, pa_mask_cg_en 0, pa_mask_rdwr_order: all five ports */
		{ DDR_GRF_CHA_CON19, HIWORD(0x711f, 0x001f) }, { DDR_GRF_CHB_CON19, HIWORD(0x711f, 0x001f) },
		/* press_en: port 0; press_cg_en: none */
		{ DDR_GRF_CHA_CON15, HIWORD(0x1f1f, 0x0001) }, { DDR_GRF_CHB_CON15, HIWORD(0x1f1f, 0x0001) },
		{ INTERCONNECT_BASE + 0x00208, 0x00000404 },
		{ INTERCONNECT_BASE + 0x03008, 0x00000101 }, { INTERCONNECT_BASE + 0x13008, 0x00000303 },
		{ INTERCONNECT_BASE + 0x08098, 1 }, { INTERCONNECT_BASE + 0x08118, 1 },
		{ INTERCONNECT_BASE + 0x18898, 1 }, { INTERCONNECT_BASE + 0x18918, 1 },
	};

	for (unsigned i = 0; i < sizeof(v) / sizeof(v[0]); i++)
		wr32(v[i].addr, v[i].val);
}

/*
 * The wait of step 28, between the end of the DFI init and the chip select pulse, in microseconds. The TRM
 * says to choose it according to INITTMG1.dram_rstn_x1024; the number is the vendor trainer's.
 * tools/gen_point.py computes INITTMG0.pre_cke_x1024 and INITTMG1.dram_rstn_x1024 from nominal times of
 * 2000 us and 200 us; how this wait relates to the two timers as programmed is not worked out.
 */
#define MEM_RESET_WAIT_US	2210

/*
 * Reset and init of the present channels: the sequence of TRM 7.6.3 from step 2 to step 38, in the vendor
 * trainer's order. final = 0: the detection pass with the assumed geometry; final = 1: the final pass at the
 * operating point, with the geometry lp5_detect() found. Returns 0, or -1 after a FAIL line. Steps 39, 40
 * and 42 are settings that phy_config() makes; step 41, training, is train.c.
 *
 * The work is done in phases, each for all present channels before the next begins:
 *   A  per channel: reset, controller and PHY registers, controller out of reset (steps 2 to 23 and 26)
 *   B  DFI init at 24 MHz with the DLL off (steps 24 and 25)
 *   C  end of the DFI init (step 27), then one wait for both channels (step 28)
 *   D  per channel: chip select pulse, mode registers, ZQ calibration, switch to the PLL (steps 28 to 34)
 *   E  DLL lock (steps 35 to 38)
 *
 * Where the sequence leaves the TRM list. Each item is taken from the vendor trainer's sequence; details are
 * in the header of the function named.
 *   - Steps 2 and 34: one PLL per channel, the A PLL, for 24 MHz and for the target frequency (pll_switch()).
 *   - Steps 2 to 14: extra reset asserts at the start; step 14 is a reset pulse (chan_reset()).
 *   - Step 17 is not done (ctl_release()).
 *   - Steps 31 and 32 are done with step 23, before the DFI init (phy_zq_config()).
 *   - Steps 39, 40 and 42 are done with step 22, before the DFI init (phy_config()).
 *   - Step 26 comes before step 25, and sets sw_init_int by OR (below).
 *   - Step 28: a PHY resync before the chip select pulse, and 2 us after it (below).
 *   - A ZQ calibration command to the memory before step 30 (zq_calibrate()).
 *   - Step 34: the PHY's APB clock is raised after both channels (below).
 *   - The bus settings of the final pass (bus_settings()) and derating are not in the list.
 */
int lp5_init(int final)
{
	uint32_t pclk;

	/* Both channels use the point for the die width of channel 0; lp5_detect() refuses channels that differ. */
	pt = &points[final ? (geom[0].dbw ? POINT_16BIT : POINT_BYTEMODE) : POINT_DETECT];
	if (!final && soc_prepare())
		return -1;
	/*
	 * Step 2 wants the PHY's APB clock no faster than clk_dfi while clk_phy2x is 24 MHz: pclk_ddr_root from
	 * the 24 MHz oscillator, divided by 8, is 3 MHz. The register is restored after the switch to the PLL,
	 * and at `fail` if the init ends before that.
	 */
	pclk = rd32(CRU_CLKSEL_CON(76));
	wr_masked(CRU_CLKSEL_CON(76), PCLK_DDR_ROOT_SEL_MASK | PCLK_DDR_ROOT_DIV_MASK, PCLK_DDR_ROOT_SEL_OSC | 7);

	/* A */
	for (int ch = 0; ch < 2; ch++) {
		const struct chan *c = &chans[ch];

		if (!geom[ch].present)
			continue;
		chan_reset(c);
		ctl_config(c, &geom[ch]);
		phy_zq_config(c);
		ctl_addrmap(c, &geom[ch]);
		if (ctl_release(c))
			goto fail;
		phy_config(c, &geom[ch]);
		/*
		 * 26, here before step 25: sw_init_int = 1 lets software send mode register commands before the
		 * controller's own memory init, which waits for the bit to go back to 0. The TRM writes MRCTRL0 =
		 * 8; with the OR, mr_rank keeps its reset value 3 and the register is 0x38.
		 */
		wr32(c->ctl + MRCTRL0, rd32(c->ctl + MRCTRL0) | MRCTRL0_SW_INIT_INT);
	}
	if (final)
		bus_settings();

	/* B. 24: DLL off, the PHY uses ctrl_force as lock value. 25: dfi_init_start = 1, wait for dfi_init_complete. */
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
	/* C. 27: dfi_init_start = 0, and dfi_init_complete_en = 1: the controller may go on with the memory init. */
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
	/* 28: the wait before the power-down exit */
	udelay(MEM_RESET_WAIT_US);

	/* D */
	for (int ch = 0; ch < 2; ch++) {
		const struct chan *c = &chans[ch];

		if (!geom[ch].present)
			continue;
		phy_resync(c->phy);		/* not in the TRM list */
		/*
		 * 28: power-down exit by a chip select pulse from the GRF: pre_dfi0_cs_combo_P0..P3, two rank bits
		 * for each of the four DFI phases, all 1 and then all 0. The 2 us after it are the vendor trainer's.
		 */
		wr_masked(c->grf_con2, GRF_CS_COMBO_MASK, GRF_CS_COMBO_MASK);
		wr_masked(c->grf_con2, GRF_CS_COMBO_MASK, 0);
		udelay(2);
		/*
		 * 29: the mode register writes; by the TRM the first of them starts the controller's memory init.
		 * ddrctl_mrw() writes MRCTRL0 as a whole, without sw_init_int, so the bit is 0 from the first
		 * write (MR1) on and the other writes go out with it at 0. The vendor trainer's trace shows the same.
		 */
		if (mode_registers(c, &geom[ch]))
			goto fail;
		/* sw_init_int = 0. The first mode register write cleared it already; written as the vendor trainer does. */
		wr32(c->ctl + MRCTRL0, rd32(c->ctl + MRCTRL0) & ~MRCTRL0_SW_INIT_INT);
		/* ZQ command to the memory; 30: wait for normal operating mode; 33: PHY ZQ calibration; 34: PLL */
		if (zq_calibrate(c) || pll_switch(c, 1))
			goto fail;
	}
	/*
	 * 34, the item "PCLK of DDRPHY to high frequency", here after both channels: the whole register back to
	 * what it was before the init. The write has all 16 write enables, as the vendor trainer's has: besides
	 * the two pclk_ddr_root fields it rewrites aclk_ddr_root_div and _sel [12:7] with the values read before,
	 * and it covers bits 15:13, which the TRM lists as reserved.
	 */
	wr_masked(CRU_CLKSEL_CON(76), 0xffff, pclk & 0xffff);

	/* E. 35 to 38 */
	for (int ch = 0; ch < 2; ch++)
		if (geom[ch].present && dll_lock(&chans[ch]))
			return -1;
	print("init: %s pass at WCK %u MHz, %s latencies, DLL lock %x %x\n", final ? "final" : "detection", (unsigned)PT_FREQ,
	      PT_BYTEMODE ? "byte-mode" : "16-bit", rd32(DDRPHY0_BASE + MDLL_CON1) & MDLL_CON1_CTRL_LOCK_VALUE_MASK,
	      geom[1].present ? rd32(DDRPHY1_BASE + MDLL_CON1) & MDLL_CON1_CTRL_LOCK_VALUE_MASK : 0);
	/*
	 * Temperature derating on: the controller reads MR4 at intervals and adapts the refresh rate and the
	 * derated timings to it. The timing set of the operating point is computed for derating
	 * (tools/lp5model.py), and the vendor trainer also ends with the bit set. What the TRM says
	 * about DERATECTL0, and what this write relies on:
	 *   - derate_enable has to stay 1 once it is set;
	 *   - dis_trefi_x0125 [4] must be 1 when per-bank refresh and derating are both on, and dis_trefi_x6x8
	 *     [3] must be 1 for LPDDR5. Neither is written: both are 1 after reset (reset value 0x18);
	 *   - the bytes selected in DERATECTL1 and DERATECTL2 must not be 0: see ctl_config().
	 */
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

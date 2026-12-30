/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * Registers of the DDR controller (DDRCTL in the RK3576 TRM, part 2 chapter 7), and the two helpers every
 * user of the controller needs. One controller per memory channel: DDRCTL0_BASE and DDRCTL1_BASE in soc.h.
 *
 * Names are the TRM's without the DDRCTL_ prefix; all values are offsets from the controller base. A field is
 * named REGISTER_FIELD after the TRM's field name; DFI_INIT_START and DFI_INIT_COMPLETE_EN are older names
 * without the register in front, and kept. The comment above each register says what it is and names its
 * fields in the TRM's spelling. Only what the payload uses is listed.
 *
 * The TRM gives every field a programming mode. The comments note it where it was looked up:
 *   static         written while the controller core is in reset;
 *   dynamic        written at any time; "dynamic (refresh)" marks the refresh-related ones (see RFSHCTL0);
 *   quasi-dynamic  written in operation, between ddrctl_sw_done(base, 0) and ddrctl_sw_done(base, 1), and only
 *                  under the condition of the field's group (TRM 7.6.1):
 *                    group 1  no reads or writes under way: OPCTRL1.dis_dq = 1 and the data pipelines empty;
 *                    group 2  memory in self-refresh on request of software (PWRCTL.selfref_sw);
 *                    group 3  controller empty: every PCTRL.port_en = 0, OPCTRL1.dis_hif = 1, queues empty;
 *                    group 4  the register belongs to a timing set that is not in use.
 */
#ifndef DDRCTL_H
#define DDRCTL_H
#include <stdint.h>

/*
 * ---- Timing registers, one set per frequency ----
 * The controller holds four sets, 0x100000 apart; MSTR2.target_frequency selects the set in use. The offsets
 * below are those of set 0 (the TRM's ..._FREQ0 names); CTL_FREQ(n) is added for set n. The payload uses set 0
 * only, except for ZQSET1TMG1, which it writes in all four. The values of the operating point come from
 * tools/gen_point.py through pt_ctl_off[] in the generated lp5_point.h.
 */
#define CTL_FREQ(n)		(0x100000 * (n))
#define CTL_NFREQ		4

/* DRAMSET1TMG14: [11:0] t_xsr, self-refresh exit to the next command, in CK periods; [24:16] t_osco. Groups 2, 4. */
#define DRAMSET1TMG14		0x00038
#define  DRAMSET1TMG14_T_XSR_MASK		0xfffu

/* DFITMG0: [5:0] dfi_tphy_wrlat, [13:8] dfi_tphy_wrdata, [22:16] dfi_t_rddata_en, [28:24] dfi_t_ctrl_delay. */
#define DFITMG0			0x00580
/* dfi_t_rddata_en: read command to dfi_rddata_en, in data clock periods. Groups 1, 4. */
#define  DFITMG0_DFI_T_RDDATA_EN_SHIFT		16
#define  DFITMG0_DFI_T_RDDATA_EN_MASK		(0x7fu << 16)

/* RFSHSET1TMG0: [11:0] t_refi_x1_x32, the average refresh interval; [21:16] refresh_to_x1_x32; [27:24] refresh_margin. */
#define RFSHSET1TMG0		0x00600

/* RFSHSET1TMG1: [11:0] t_rfc_min, refresh to the next command, in CK periods. Dynamic (refresh). */
#define RFSHSET1TMG1		0x00604
#define  RFSHSET1TMG1_T_RFC_MIN_MASK		0xfffu

/* RFSHSET1TMG2, per-bank refresh: [23:16] t_pbr2pbr, [31:24] t_pbr2act. Dynamic (refresh). */
#define RFSHSET1TMG2		0x00608
#define  RFSHSET1TMG2_T_PBR2PBR_SHIFT		16
#define  RFSHSET1TMG2_T_PBR2PBR_MASK		(0xffu << 16)

/*
 * INITMR3 of timing set 0, for LPDDR4: [31:16] the value of MR22, [15:0] that of MR14. Written in a programming
 * window like DFITMG0, as the vendor trainer does.
 */
#define INITMR3			0x0050c
#define  INITMR3_MR14_MASK			0xffffu
/* ZQSET1TMG1 of timing set f: [19:0] t_zq_short_interval_x1024, [29:20] t_zq_reset_nop. */
#define ZQSET1TMG1(f)		(0x00804 + 0x100000 * (f))

/* ---- Master registers ---- */

/* MSTR0: what is connected. Static. */
#define MSTR0			0x10000
#define  MSTR0_LPDDR4				(1u << 1)
#define  MSTR0_LPDDR5				(1u << 3)
#define  MSTR0_DATA_BUS_WIDTH_SHIFT		12	/* [13:12] data_bus_width: 0 = full width */
#define  MSTR0_BURST_RDWR_SHIFT			16	/* [20:16] burst_rdwr: 8 = bursts of 16 */
#define  MSTR0_ACTIVE_RANKS_SHIFT		24	/* [25:24] active_ranks: 1 = one rank, 3 = two */

/* MSTR2: [1:0] target_frequency, the timing set in use. Group 2. */
#define MSTR2			0x10008

/* MSTR4: bit 0 wck_on, the WCK always-on mode. Group 2. */
#define MSTR4			0x10010
#define  MSTR4_WCK_ON				(1u << 0)

/* STAT, read only: state of the controller. */
#define STAT			0x10014
#define  STAT_OPERATING_MODE_MASK		7u		/* [2:0] operating_mode */
#define  STAT_OPERATING_MODE_INIT		0u
#define  STAT_OPERATING_MODE_NORMAL		1u
#define  STAT_SELFREF_TYPE_MASK			(3u << 4)	/* [5:4] selfref_type: 0 = not in self-refresh */
#define  STAT_SELFREF_STATE_MASK		(7u << 12)	/* [14:12] selfref_state */

/* ---- Mode register access: see ddrctl_mrw() below ---- */

/* MRCTRL0: what to do, and the start bit. Reset value 0x30. Dynamic. */
#define MRCTRL0			0x10080
#define  MRCTRL0_MR_TYPE_READ			(1u << 0)	/* mr_type: 0 write, 1 read */
/* sw_init_int: software may send commands before the controller's own memory init; that init waits until it is 0. */
#define  MRCTRL0_SW_INIT_INT			(1u << 3)
#define  MRCTRL0_MR_RANK_SHIFT			4		/* [5:4] mr_rank: one bit per rank */
#define  MRCTRL0_MR_RANK(m)			((uint32_t)(m) << 4)
#define  MRCTRL0_MRR_DONE_CLR			(1u << 24)	/* mrr_done_clr: write 1 to clear MRSTAT.mrr_done */
#define  MRCTRL0_MR_WR				(1u << 31)	/* mr_wr: write 1 to start; the controller clears it */

/* MRCTRL1: mr_data. For LPDDR5: [15:8] number of the mode register, [7:0] value to write. */
#define MRCTRL1			0x10084
#define  MRCTRL1_MR_ADDR_SHIFT			8		/* [15:8] number of the mode register (LPDDR5) */

/* MRSTAT, read only. */
#define MRSTAT			0x10090
#define  MRSTAT_MR_WR_BUSY			(1u << 0)	/* mr_wr_busy: 1 from the request until the command goes out */
#define  MRSTAT_MRR_DONE			(1u << 16)	/* mrr_done: read data has arrived */

/* MRRDATA0, read only: mrr_data_lwr, the data of the last mode register read. */
#define MRRDATA0		0x10094

/* ---- Temperature derating: the controller reads MR4 and adapts the refresh rate ---- */

/* DERATECTL0. Reset value 0x18. */
#define DERATECTL0		0x10100
#define  DERATECTL0_DERATE_ENABLE		(1u << 0)
#define  DERATECTL0_DIS_TREFI_X6X8		(1u << 3)
#define  DERATECTL0_DIS_TREFI_X0125		(1u << 4)

/* DERATECTL1, DERATECTL2: [3:0] active_derate_byte_rank0 / rank1, which bytes of the MR4 answer count. Static. */
#define DERATECTL1		0x10104
#define DERATECTL2		0x10108

/* DERATECTL6: bit 0 derate_mr4_tuf_dis, 1 = ignore the update flag MR4[7]; the TRM recommends 1. */
#define DERATECTL6		0x10118
#define  DERATECTL6_DERATE_MR4_TUF_DIS		(1u << 0)

/* ---- Low power ---- */

/* PWRCTL. Dynamic. */
#define PWRCTL			0x10180
#define  PWRCTL_SELFREF_EN			(1u << 0)	/* self-refresh after an idle time */
#define  PWRCTL_POWERDOWN_EN			(1u << 4)	/* power-down after an idle time */
#define  PWRCTL_EN_DFI_DRAM_CLK_DISABLE		(1u << 9)	/* the memory clock may stop when it is not needed */
#define  PWRCTL_SELFREF_SW			(1u << 11)	/* 1 = enter self-refresh now, 0 = leave it */
#define  PWRCTL_STAY_IN_SELFREF			(1u << 15)
#define  PWRCTL_DSM_EN				(1u << 18)

/* HWLPCTL, hardware low-power interface: bit 0 hw_lp_en (group 2), bit 1 hw_lp_exit_idle_en (static). Reset value 3. */
#define HWLPCTL			0x10184
#define  HWLPCTL_HW_LP_EN			(1u << 0)
#define  HWLPCTL_HW_LP_EXIT_IDLE_EN		(1u << 1)

/* CLKGATECTL: [5:0] bsm_clk_on. Reset value 0x3f. */
#define CLKGATECTL		0x1018c

/* ---- Refresh ---- */

/* RFSHMOD0. */
#define RFSHMOD0		0x10200
#define  RFSHMOD0_REFRESH_BURST_MASK		0x3fu		/* [5:0] refresh_burst. Dynamic (refresh). */
#define  RFSHMOD0_PER_BANK_REFRESH		(1u << 8)	/* 1 = one bank at a time, 0 = all banks. Static. */

/* RFSHCTL0. */
#define RFSHCTL0		0x10208
/* dis_auto_refresh: 1 = the controller sends no refresh by itself. Dynamic (refresh). */
#define  RFSHCTL0_DIS_AUTO_REFRESH		(1u << 0)
/*
 * refresh_update_level: a change of this bit, in either direction, tells the controller that refresh registers
 * changed. Dynamic.
 */
#define  RFSHCTL0_REFRESH_UPDATE_LEVEL		(1u << 4)

/* ---- ZQ calibration of the memory ---- */

/* ZQCTL0. */
#define ZQCTL0			0x10280
#define  ZQCTL0_ZQ_RESISTOR_SHARED		(1u << 29)	/* static; 0 for LPDDR5 */
/* dis_auto_zq: 1 = no ZQ commands at intervals; software can ask for one (OPCTRLCMD). Dynamic. */
#define  ZQCTL0_DIS_AUTO_ZQ			(1u << 31)

/* ZQCTL2: bit 0 dis_srx_zqcl, 1 = no ZQ calibration at self-refresh exit. Groups 2, 4. */
#define ZQCTL2			0x10288
#define  ZQCTL2_DIS_SRX_ZQCL			(1u << 0)

/* ---- Scheduler: order of the commands ---- */

/* SCHED0: bit 2 pageclose, [13:8] lpr_num_entries, bit 16 lpddr5_opt_act_timing, bit 31 opt_vprw_sch, and more. */
#define SCHED0			0x10380
#define  SCHED0_PAGECLOSE			(1u << 2)
#define  SCHED0_RDWR_SWITCH_POLICY_SEL		(1u << 3)
#define  SCHED0_OPT_WRCAM_FILL_LEVEL		(1u << 4)
#define  SCHED0_LPR_NUM_ENTRIES_SHIFT		8		/* [13:8] lpr_num_entries */
#define  SCHED0_LPDDR4_OPT_ACT_TIMING		(1u << 15)	/* ignored unless the memory is LPDDR4 */
#define  SCHED0_LPDDR5_OPT_ACT_TIMING		(1u << 16)
#define  SCHED0_OPT_VPRW_SCH			(1u << 31)
/* SCHED1: [15:12] delay_switch_write, and the page hit and visible window limits above it. */
#define SCHED1			0x10384
#define  SCHED1_DELAY_SWITCH_WRITE_SHIFT	12		/* [15:12] delay_switch_write */
#define  SCHED1_VISIBLE_WINDOW_LIMIT_WR_SHIFT	16		/* [18:16] visible_window_limit_wr */
#define  SCHED1_VISIBLE_WINDOW_LIMIT_RD_SHIFT	20		/* [22:20] visible_window_limit_rd */
/* SCHED3: [5:0] wrcam_lowthresh, [13:8] wrcam_highthresh, [21:16] wr_pghit_num_thresh, [29:24] rd_pghit_num_thresh. */
#define SCHED3			0x1038c
/* SCHED4: [7:0] rd_act_idle_gap, [15:8] wr_act_idle_gap, [23:16] rd_page_exp_cycles, [31:24] wr_page_exp_cycles. */
#define SCHED4			0x10390
/* Not in the TRM register list. The vendor trainer writes it, and so does lp5init.c. */
#define SCHED5			0x10394

/* ---- DFI: the interface to the PHY ---- */

/*
 * DFILPCFG0, low-power requests to the PHY: bit 0 dfi_lp_en_pd, 4 dfi_lp_en_sr, 8 dfi_lp_en_dsm,
 * 16 dfi_lp_en_data, 20 dfi_lp_data_req_en.
 */
#define DFILPCFG0		0x10500
#define  DFILPCFG0_DFI_LP_EN_PD			(1u << 0)	/* handshake at power-down entry and exit */
#define  DFILPCFG0_DFI_LP_EN_SR			(1u << 4)	/* handshake at self-refresh entry and exit */
#define  DFILPCFG0_DFI_LP_DATA_REQ_EN		(1u << 20)	/* the data low-power interface; 1 after reset */

/* DFIUPD0: updates of the PHY's delay lines. */
#define DFIUPD0			0x10508
#define  DFIUPD0_DFI_PHYUPD_EN			(1u << 15)	/* acknowledge update requests of the PHY. Static. */
/* dis_auto_ctrlupd: 1 = no update requests at intervals; software can ask for one (OPCTRLCMD). Group 3. */
#define  DFIUPD0_DIS_AUTO_CTRLUPD		(1u << 31)

/* DFIMISC. dfi_init_start and dfi_init_complete_en are group 3; the two other bits named here are static. */
#define DFIMISC			0x10510
/* dfi_init_complete_en: 1 = dfi_init_complete from the PHY may start the controller's memory init. */
#define  DFI_INIT_COMPLETE_EN			(1u << 0)
#define  DFIMISC_PHY_DBI_MODE			(1u << 1)
#define  DFIMISC_DFI_DATA_CS_POLARITY		(1u << 2)
/* dfi_init_start: the signal that asks the PHY to initialise or to change frequency. */
#define  DFI_INIT_START				(1u << 5)

/* DFISTAT, read only. */
#define DFISTAT			0x10514
#define  DFISTAT_DFI_INIT_COMPLETE		(1u << 0)	/* the PHY's answer to dfi_init_start */

/* DFIPHYMSTR: bit 0 dfi_phymstr_en, [31:24] dfi_phymstr_blk_ref_x32. Reset value 0x80000001. */
#define DFIPHYMSTR		0x10518
#define  DFIPHYMSTR_DFI_PHYMSTR_EN		(1u << 0)
#define  DFIPHYMSTR_DFI_PHYMSTR_BLK_REF_X32_SHIFT 24

/* ---- Operations that software asks for ---- */

/* OPCTRL1. Dynamic. */
#define OPCTRL1			0x10b84
#define  OPCTRL1_DIS_DQ				(1u << 0)	/* 1 = no reads and writes are sent to the memory */
#define  OPCTRL1_DIS_HIF			(1u << 1)	/* 1 = no new requests are taken from the ports */

/* OPCTRLCMD: write 1 to ask for an operation; the controller clears the bit when it has taken the request. */
#define OPCTRLCMD		0x10b8c
#define  OPCTRLCMD_ZQ_CALIB_SHORT		(1u << 16)	/* a ZQ command; only with ZQCTL0.dis_auto_zq = 1 */
#define  OPCTRLCMD_CTRLUPD			(1u << 17)	/* an update request; only with DFIUPD0.dis_auto_ctrlupd = 1 */

/* OPCTRLSTAT, read only: 1 from the request of the same bit in OPCTRLCMD until the controller starts the operation. */
#define OPCTRLSTAT		0x10b90
#define  OPCTRLSTAT_ZQ_CALIB_SHORT_BUSY		(1u << 16)
#define  OPCTRLSTAT_CTRLUPD_BUSY		(1u << 17)

/* ---- Programming window for the quasi-dynamic registers: see ddrctl_sw_done() below ---- */

/* SWCTL: bit 0 sw_done, 0 opens the window and 1 closes it. Reset value 1. */
#define SWCTL			0x10c80
#define  SWCTL_SW_DONE				(1u << 0)

/* SWSTAT, read only: bit 0 sw_done_ack follows sw_done when the controller has taken the change. */
#define SWSTAT			0x10c84
#define  SWSTAT_SW_DONE_ACK			(1u << 0)

/* ---- Ranks, data bus inversion, init timing, version ---- */

/* RANKCTL: [3:0] max_rank_rd, [15:12] max_rank_wr. */
#define RANKCTL			0x10c90
#define  RANKCTL_MAX_RANK_RD_SHIFT		0
#define  RANKCTL_MAX_RANK_WR_SHIFT		12
/* DBICTL: bit 0 dm_en, bit 1 wr_dbi_en, bit 2 rd_dbi_en. Reset value 1. */
#define DBICTL			0x10c94
#define  DBICTL_DM_EN				(1u << 0)
/* INITTMG0: [12:0] pre_cke_x1024, [25:16] post_cke_x1024, [31:30] skip_dram_init. */
#define INITTMG0		0x10d00
/* INITTMG1: [25:16] dram_rstn_x1024. */
#define INITTMG1		0x10d04

/*
 * ---- AXI ports ----
 * Five ports, 0x1000 apart: n = 0..4. PCCFG exists once.
 */
#define CTL_NPORTS		5

/* PCCFG: bit 0 go2critical_en, bit 4 pagematch_limit. */
#define PCCFG			0x20000
#define  PCCFG_GO2CRITICAL_EN			(1u << 0)	/* pass the urgent signals of the ports on to the scheduler */
#define  PCCFG_PAGEMATCH_LIMIT			(1u << 4)	/* at most four grants in a row for the same page */
/* PCFGR, read side: [9:0] rd_port_priority, bit 12 aging, 13 urgent, 14 pagematch, 16 rdwr_ordered_en. */
#define PCFGR(n)		(0x20004 + 0x1000 * (n))
#define  PCFGR_RD_PORT_AGING_EN			(1u << 12)
#define  PCFGR_RD_PORT_URGENT_EN		(1u << 13)
#define  PCFGR_RD_PORT_PAGEMATCH_EN		(1u << 14)
#define  PCFGR_RDWR_ORDERED_EN			(1u << 16)
/* PCFGW, write side: [9:0] wr_port_priority, bit 12 aging, 13 urgent, 14 pagematch. */
#define PCFGW(n)		(0x20008 + 0x1000 * (n))
#define  PCFGW_WR_PORT_AGING_EN			(1u << 12)
#define  PCFGW_WR_PORT_URGENT_EN		(1u << 13)
#define  PCFGW_WR_PORT_PAGEMATCH_EN		(1u << 14)
/* PCTRL: bit 0 port_en. Dynamic. */
#define PCTRL(n)		(0x20090 + 0x1000 * (n))
#define  PCTRL_PORT_EN				(1u << 0)
/* PCFGQOS0, read QoS: [3:0] rqos_map_level1, [17:16] rqos_map_region0, [21:20] rqos_map_region1. */
#define PCFGQOS0(n)		(0x20094 + 0x1000 * (n))
/* PCFGQOS1, read QoS timeouts: [10:0] rqos_map_timeoutb, [26:16] rqos_map_timeoutr. */
#define PCFGQOS1(n)		(0x20098 + 0x1000 * (n))
/* PCFGWQOS0, write QoS: [3:0] wqos_map_level1, [11:8] wqos_map_level2, wqos_map_region0..2 at [17:16], [21:20], [25:24]. */
#define PCFGWQOS0(n)		(0x2009c + 0x1000 * (n))
/* PCFGWQOS1, write QoS timeouts: [10:0] wqos_map_timeout1, [26:16] wqos_map_timeout2. */
#define PCFGWQOS1(n)		(0x200a0 + 0x1000 * (n))

/*
 * ---- Address map ----
 * ADDRMAP1 to ADDRMAP12 (the TRM lists no ADDRMAP0 and no ADDRMAP2) say which bit of the address on a port is
 * which rank, bank, column and row bit. ctl_addrmap() in lp5init.c fills them for the geometry in use.
 */
#define ADDRMAP(n)		(0x30000 + 4 * (n))
#define  ADDRMAP1_ADDRMAP_CS_BIT0_MASK		0x3fu	/* ADDRMAP1 [5:0] addrmap_cs_bit0: where the rank bit is */
#define  ADDRMAP1_ADDRMAP_CS_BIT0_BASE		6	/* its internal base: the rank bit is address bit field + 6 */
#define  ADDRMAP12_NONBINARY_DEVICE_DENSITY_MASK 7u	/* ADDRMAP12 [2:0] nonbinary_device_density */

/*
 * ddrctl_sw_done() (ddrctl.c): open (done = 0) or close (done = 1) the programming window for quasi-dynamic
 * registers and wait until the controller acknowledges. Returns 0, or -1 if SWSTAT.sw_done_ack has not followed
 * within 10 ms.
 */
int ddrctl_sw_done(uint32_t base, int done);

/*
 * ddrctl_mrw() (meminit.c): write the value op to mode register mr of the ranks in rank_mask (bit 0 rank 0,
 * bit 1 rank 1). keep is ORed into MRCTRL0; every caller passes 0. Returns 0 when the command has gone out,
 * -1 if an earlier one was still under way after 10 ms, -2 if this one did not go out within 10 ms.
 */
int ddrctl_mrw(uint32_t ctl, unsigned rank_mask, unsigned mr, unsigned op, uint32_t keep);

#endif

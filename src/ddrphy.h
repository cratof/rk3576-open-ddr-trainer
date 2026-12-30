/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * Registers of the DDR PHY (DDRPHY in the RK3576 TRM, part 2 chapter 7). One PHY per memory channel:
 * DDRPHY0_BASE and DDRPHY1_BASE in soc.h.
 *
 * Names are the TRM's without the DDRPHY_ prefix; all values are offsets from the PHY base. A field is named
 * REGISTER_FIELD after the TRM's field name; MDLL_DLL_ON, MDLL_DLL_START and MDLL_LOCKED are older names and
 * kept. The comment above each register says what it is and names its fields in the TRM's spelling. Only what
 * the payload uses is listed. An offset that the TRM register list does not contain says so.
 *
 * Words used below:
 *   byte 0, byte 1  the two data bytes of a channel (the TRM's DS0 and DS1, or the suffixes 0 and 1 of a field);
 *   CS0, CS1        rank 0 and rank 1;
 *   line            one of DQ0..7 or DM of a byte;
 *   code            a position on a delay line in fine steps; the lock value of the master DLL (MDLL_CON1) is
 *                   the number of fine steps in one period of the DLL's clock;
 *   centre, left    of a trained line: the centre and the left edge of its data window (the TRM's VWMC, VWML).
 */
#ifndef DDRPHY_H
#define DDRPHY_H

/* ---- General settings ---- */

/* GNR_CON0: [5:0] ctrl_rdlat_rank0, the read latency; [13:8] ctrl_bstlen; bit 19 wdqs_oen_mode; [25:24] ctrl_ddr_mode. */
#define GNR_CON0		0x000
#define  GNR_CON0_CTRL_RDLAT_RANK0_MASK		0x3fu
#define  GNR_CON0_CTRL_DDR_MODE_SHIFT		24
#define  GNR_CON0_CTRL_DDR_MODE_LPDDR5		(2u << 24)

/*
 * LP_CON0, power and clock switches: bit 6 ctrl_scheduler_en, 8 ctrl_dqs_drv_off, 9 wck_enable, 10 dqs_enable,
 * 12 pcl_pd.
 */
#define LP_CON0			0x018

/* RANK1_CON0: [5:0] ctrl_rdlat_rank1, the read latency of rank 1; bit 18 per_rank_rl_enable. */
#define RANK1_CON0		0xa1c

/* CLKMODE_CON, clock ratio: [2:0] ctrl_phy_mode, bit 3 ctrl_phy_clk_2x, bit 4 ctrl_phy_dll_2x. */
#define CLKMODE_CON		0xa94

/* ---- Calibration control ---- */

/* CAL_CON0: which training results are in use, and options of the trainings. */
#define CAL_CON0		0x004
#define  CAL_CON0_WRLVL_MODE			(1u << 0)
#define  CAL_CON0_GATE_CAL_MODE			(1u << 1)	/* 1 = the gate uses the result of gate training */
#define  CAL_CON0_CA_CAL_MODE			(1u << 2)	/* command bus training mode */
/* rd_cal_mode: 1 = reads use the codes of read training, 0 = a quarter period from the DLL. */
#define  CAL_CON0_RD_CAL_MODE			(1u << 3)
#define  CAL_CON0_LOCK_AVERAGE_EN		(1u << 4)
/* wr_cal_mode: 1 = writes use the codes of write training, 0 = a quarter period from the DLL. */
#define  CAL_CON0_WR_CAL_MODE			(1u << 5)
#define  CAL_CON0_LP5_16BANK_MODE		(1u << 15)	/* 1 = 16 banks, 0 = 4 bank groups of 4 banks */
#define  CAL_CON0_WRTRN_DBI_CAL_EN		(1u << 17)	/* write training also calibrates the DM/DBI line */
#define  CAL_CON0_RDTRN_DBI_CAL_EN		(1u << 18)	/* read training also calibrates the DM/DBI line */
#define  CAL_CON0_WCK_VTC_EN			(1u << 20)
/* cal_vtc_en: at each update the delay codes follow the DLL lock value (voltage, temperature). */
#define  CAL_CON0_CAL_VTC_EN			(1u << 22)
#define  CAL_CON0_FREQ_OFFSET_EN		(1u << 23)
/*
 * dvfs_wr_train_en: a write training run is a DVFS write training, which starts near the earlier result
 * (CAL_CON4) and ends at the first window edge.
 */
#define  CAL_CON0_DVFS_WR_TRAIN_EN		(1u << 26)
#define  CAL_CON0_GATE_RDCHK_EN			(1u << 27)
#define  CAL_CON0_RD_PER_RANK_EN		(1u << 28)	/* read codes per rank */
/* wr_per_rank_en: write codes per rank; 0 = always those of the rank in cs_default [31:30]. */
#define  CAL_CON0_WR_PER_RANK_EN		(1u << 29)

/* CAL_CON1: [26:20] rdlvl_incr_adj, the step size of the first trainings in fine steps. */
#define CAL_CON1		0x008
#define  CAL_CON1_RDLVL_INCR_ADJ_SHIFT		20
#define  CAL_CON1_RDLVL_INCR_ADJ_MASK		(0x7fu << 20)

/* CAL_CON2: gate and read window adjustments; bit 30 ctrl_rodt_disable. */
#define CAL_CON2		0x00c

/* CAL_CON3: a 1 writes training results from software into the PHY. */
#define CAL_CON3		0x010
#define  CAL_CON3_PRBS_SW_MODE			(1u << 6)	/* PRBS_CON4 and PRBS_CON5 into the PRBS result */
#define  CAL_CON3_WRLVL_SW_MODE			(1u << 7)
#define  CAL_CON3_RD_SW_MODE			(1u << 8)	/* the SW_RD_... registers into the read result */
#define  CAL_CON3_WR_SW_MODE			(1u << 9)	/* the SW_WR_... registers into the write result */
#define  CAL_CON3_GT_SW_MODE			(1u << 10)

/* CAL_CON4: options of the read and write training. */
#define CAL_CON4		0x014
/* [4:0] dvfs_wr_start_adj: how far before the earlier result a DVFS write training starts (mode 0). */
#define  CAL_CON4_DVFS_WR_START_ADJ_MASK	0x1fu
/*
 * dvfs_wrtrn_mode: 0 = start before the edge found by the first training and search upwards, 1 = start at
 * that edge and search both ways.
 */
#define  CAL_CON4_DVFS_WRTRN_MODE		(1u << 5)
/* [10:6] num_repeat: memory accesses per code in the first read or write training; not 0. */
#define  CAL_CON4_NUM_REPEAT_SHIFT		6
#define  CAL_CON4_NUM_REPEAT_MASK		(0x1fu << 6)
#define  CAL_CON4_WRTRN_MULTI_PATTERN		(1u << 11)	/* four write patterns per code in place of one */

/* CAL_CON5: cycle delays in write training. */
#define CAL_CON5		0x160
/* wrtrn_cyc_mode: 0 = same cycle code for both edges (1 GHz and above), 1 = not (500 MHz to 1 GHz). */
#define  CAL_CON5_WRTRN_CYC_MODE		(1u << 0)
/* wrtrn_cyc_en: write training may add delays of half WCK periods (WR_BYTEn_CYC_...). */
#define  CAL_CON5_WRTRN_CYC_EN			(1u << 1)
/* [9:2] wrtrn_cyc_th: a result with a code below this threshold gets no cycle delay. */
#define  CAL_CON5_WRTRN_CYC_TH_SHIFT		2
#define  CAL_CON5_WRTRN_CYC_TH_MASK		(0xffu << 2)
#define  CAL_CON5_BINARY_EN			(1u << 10)	/* binary_en: "to be defined" in the TRM */

/*
 * CAL_FAIL_STAT0, read only: [7:0] dq_fail_status0, [15:8] dq_fail_status1, not 0 if a read or write training
 * found no passing window.
 */
#define CAL_FAIL_STAT0		0x0e8
#define  CAL_FAIL_STAT0_DQ_MASK			0xffffu

/* CAL_FAIL_STAT1, read only: [1:0] dm_fail_status. */
#define CAL_FAIL_STAT1		0x0ec
#define  CAL_FAIL_STAT1_DM_MASK			3u

/* ---- Delay line offsets and the update of the delay lines ---- */

/* OFFSET_DQ_CON0: [6:0] ctrl_offset_dq_ds0, [13:7] ctrl_offset_dq_ds1. */
#define OFFSET_DQ_CON0		0x03c
#define  OFFSET_DQ_CON0_CTRL_OFFSET_DQ_DS1_SHIFT	7
#define  OFFSET_DQ_CON0_MASK			0x3fffu

/* OFFSETD_CON0: [9:0] ctrl_offsetd, the offset of the command lines, and the update control bits. */
#define OFFSETD_CON0		0x050
/* ctrl_resync: a 0 to 1 change makes the PHY take over all delay codes and reset its read FIFO pointers. */
#define  OFFSETD_CON0_CTRL_RESYNC		(1u << 24)
/* upd_mode: 1 = updates only on request of the controller, 0 = the PHY asks for them. */
#define  OFFSETD_CON0_UPD_MODE			(1u << 28)
#define  OFFSETD_CON0_RESYNC_HANDSHAKE_MODE	(1u << 29)

/* ---- Master DLL: measures the period of the PHY clock (the WCK period at the points used) in delay steps ---- */

/* MDLL_CON0: control of the DLL. */
#define MDLL_CON0		0x0b0
#define  MDLL_CON0_CTRL_HALF			(1u << 0)	/* low speed mode of the DLL */
/* ctrl_dll_on; with it off, ctrl_force [18:8] stands in for the lock value. */
#define  MDLL_DLL_ON				(1u << 5)
/* ctrl_start: 1 = lock, 0 = hold the DLL in reset; set after ctrl_dll_on. */
#define  MDLL_DLL_START				(1u << 6)
#define  MDLL_CON0_CTRL_FORCE_SHIFT		8
#define  MDLL_CON0_CLKM_CG_EN_SW		(1u << 23)	/* clkm_cg_en_sw: gate the clock of the DLL */

/* MDLL_CON1: state of the DLL. */
#define MDLL_CON1		0x0b4
#define  MDLL_CON1_CTRL_LOCK_VALUE_MASK		0x7ffu		/* [10:0] ctrl_lock_value, read only: steps per period */
/* lock_value_init_override: 1 = the reference lock value is taken from software (MDLL_CON2). */
#define  MDLL_CON1_LOCK_VALUE_INIT_OVERRIDE	(1u << 17)
#define  MDLL_LOCKED				(1u << 18)	/* ctrl_locked, read only: the lock is stable */
/* [31:21] ctrl_lock_value_init, read only: lock value at the time of training, the reference of the tracking. */
#define  MDLL_CON1_CTRL_LOCK_VALUE_INIT_SHIFT	21

/* MDLL_CON2: [10:0] SW_ctrl_lock_value_init, the reference lock value from software. */
#define MDLL_CON2		0xafc
#define  MDLL_CON2_SW_CTRL_LOCK_VALUE_INIT_MASK	0x7ffu

/* ---- Frequency sets ("DVFS") of the PHY: set 0 is the base set, DVFS0 and DVFS1 are two more ---- */

/* DVFS_CON: [11:0] freq_train, bit 13 per_dvfs_train_disable, [31:30] dvfs_mode: 0 = base set, 1 = DVFS0, 2 = DVFS1. */
#define DVFS_CON		0x0b8
#define  DVFS_CON_DVFS_MODE_SHIFT		30

/* DVFS0_CON1, DVFS1_CON1: bit 30 dvfs0_half / dvfs1_half, what MDLL_CON0.ctrl_half is for the base set. */
#define DVFS0_CON1		0x0c4
#define DVFS1_CON1		0x0c8
#define  DVFSn_CON1_HALF			(1u << 30)

/* DVFS0_CON5: gate training settings of set DVFS0. Reset value 0x40. See the note at SW_WR_DESKEWL_CS1_CON. */
#define DVFS0_CON5		0x934

/* ---- Training patterns ---- */

/* CAL_WR_PATTERN_CON0..4: the data the write training expects to read back, first pattern; CON4 is the DM part. */
#define CAL_WR_PATTERN_CON0	0x098
#define CAL_WR_PATTERN_CON1	0x09c
#define CAL_WR_PATTERN_CON2	0x0a0
#define CAL_WR_PATTERN_CON3	0x0a4
#define CAL_WR_PATTERN_CON4	0x0a8
/* CAL_WR_PATTERN_CON5..19, 4 apart: the same for the patterns 2 to 4 of CAL_CON4.wrtrn_multi_pattern. */
#define CAL_WR_PATTERN_CON5	0x93c

/*
 * CAL_RD_PATTERN_CON0, the data the read training expects: [7:0], [15:8] the two patterns, [23:16], [31:24] the
 * invert masks of byte 1 and byte 0.
 */
#define CAL_RD_PATTERN_CON0	0x0ac
#define  CAL_RD_PATTERN_CON0_RDTRN_RDDATA_PATTERN0_SHIFT	8	/* [15:8] pattern A; pattern B is [7:0] */

/*
 * OP_CODE_RDC, mode register values for the read training pattern: [7:0], [15:8] invert masks, [23:16]
 * pattern A, [31:24] pattern B.
 */
#define OP_CODE_RDC		0xa7c
#define  OP_CODE_RDC_OP_CODE_PATA_SHIFT	16
#define  OP_CODE_RDC_OP_CODE_PATB_SHIFT	24

/*
 * ---- Training results, read only: found by the PHY's own read and write training ----
 * One register per line with two 10-bit codes: [9:0] byte 0, [25:16] byte 1. Index i = 0..7 is DQ i (the
 * TRM's ..._CON0 to ..._CON7); DM has a register of its own. The registers of rank 0 are 12 apart, those of
 * rank 1 are 12 apart for writes and 4 apart for reads.
 *
 * The write blocks have one more word after the DM register (0x254, 0x474, 0x4f4, 0x564: "LINE9" here), and
 * so have their software copies below. These words are not in the TRM register list. The vendor trainer
 * saves and restores them like a tenth line. TRM 7.6.5.4 names ECC_DESKEWC and SW_ECC_DESKEWC registers that
 * the list does not contain; these words may be them.
 */
#define DESKEW_CODE_MASK		0x3ffu			/* one 10-bit code of a line */
#define RD_DQS_CODE_MASK		0x1ffu			/* one 9-bit code of a read strobe */

/* Read, rank 0: centre and left edge. */
#define RD_DESKEW_CENTER_CS0_CON_DM	0x18c
#define RD_DESKEW_CENTER_CS0_CON(i)	(0x190 + 12 * (i))
#define RD_DESKEW_LEFT_CS0_CON_DM	0x610
#define RD_DESKEW_LEFT_CS0_CON(i)	(0x614 + 12 * (i))
/* Read, rank 1. */
#define RD_DESKEW_CENTER_CS1_CON_DM	0x76c
#define RD_DESKEW_CENTER_CS1_CON(i)	(0x770 + 4 * (i))
#define RD_DESKEW_LEFT_CS1_CON_DM	0x790
#define RD_DESKEW_LEFT_CS1_CON(i)	(0x794 + 4 * (i))
/* Position of the read strobe, two 9-bit codes: [8:0] byte 0, [24:16] byte 1. Left and centre, per rank. */
#define RD_DQS_VWML_CS0_CON0		0x574
#define RD_DQS_VWMC_CS0_CON0		0x580
#define RD_DQS_VWML_CS1_CON0		0x764
#define RD_DQS_VWMC_CS1_CON0		0x768

/* Write, centre: rank 0, then rank 1. The DM register follows DQ7 at the same spacing, as index 8 would be. */
#define WR_DESKEWC_CS0_CON(i)		(0x1f0 + 12 * (i))
#define DM_DESKEWC_CS0_CON0		0x250
#define WR_DESKEWC_CS0_LINE9		0x254			/* not in the TRM register list */
#define WR_DESKEWC_CS1_CON(i)		(0x410 + 12 * (i))
#define DM_DESKEWC_CS1_CON0		0x470
#define WR_DESKEWC_CS1_LINE9		0x474			/* not in the TRM register list */
/* Write, left edge: rank 0, then rank 1. */
#define WR_DESKEWL_CS0_CON(i)		(0x490 + 12 * (i))
#define DM_DESKEWL_CS0_CON0		0x4f0
#define WR_DESKEWL_CS0_LINE9		0x4f4			/* not in the TRM register list */
#define WR_DESKEWL_CS1_CON(i)		(0x500 + 12 * (i))
#define DM_DESKEWL_CS1_CON0		0x560
#define WR_DESKEWL_CS1_LINE9		0x564			/* not in the TRM register list */
/*
 * Whole and half WCK periods (TRM DDRPHY_WR_BYTE0_CYC_CS0_CODE: tWCK for LPDDR5) on top of the write codes,
 * 3 bits per line: [2:0] DQ0 .. [23:21] DQ7, [26:24] DM. wr_train_low() in train.c also fills [29:27], for the
 * tenth line; the TRM does not list that field.
 */
#define WR_BYTE0_CYC_CS0_CODE		0xdc0			/* rank 0, byte 0 */
#define WR_BYTE1_CYC_CS0_CODE		0xdc4			/* rank 0, byte 1 */
#define WR_BYTE0_CYC_CS1_CODE		0xdc8			/* rank 1, byte 0 */
#define WR_BYTE1_CYC_CS1_CODE		0xdcc			/* rank 1, byte 1 */
#define WR_BYTE0_CYC_CODE(cs)		(0xdc0 + 8 * (cs))	/* the same four by rank number */
#define WR_BYTE1_CYC_CODE(cs)		(0xdc4 + 8 * (cs))

/*
 * ---- Training results from software ----
 * The same layout as the read-only results, all 4 apart. CAL_CON3.rd_sw_mode or wr_sw_mode writes them into
 * the PHY's training result; CAL_CON0.rd_cal_mode or wr_cal_mode must be 1 for that result to be used.
 */
#define SW_RD_DQS_VWML_CS0_CON0		0x7c0
#define SW_RD_DQS_VWMC_CS0_CON0		0x7c4
#define SW_RD_DESKEW_CENTER_CS0_CON_DM	0x7c8
#define SW_RD_DESKEW_CENTER_CS0_CON(i)	(0x7cc + 4 * (i))
#define SW_RD_DESKEW_LEFT_CS0_CON_DM	0x7f0
#define SW_RD_DESKEW_LEFT_CS0_CON(i)	(0x7f4 + 4 * (i))
#define SW_RD_DQS_VWML_CS1_CON0		0x814
#define SW_RD_DQS_VWMC_CS1_CON0		0x818
#define SW_RD_DESKEW_CENTER_CS1_CON_DM	0x820
#define SW_RD_DESKEW_CENTER_CS1_CON(i)	(0x824 + 4 * (i))
#define SW_RD_DESKEW_LEFT_CS1_CON_DM	0x850
#define SW_RD_DESKEW_LEFT_CS1_CON(i)	(0x854 + 4 * (i))

/* The names of the four DM registers differ in the TRM as they do here. */
#define SW_WR_DESKEWC_CS0_CON(i)	(0x880 + 4 * (i))
#define SW_DM_DESKEWC_CS0_CON0		0x8a0
#define SW_WR_DESKEWC_CS0_LINE9		0x8a4			/* not in the TRM register list */
#define SW_WR_DESKEWL_CS0_CON(i)	(0x8b0 + 4 * (i))
#define SW_WR_DM_DESKEWL_CS0_CON0	0x8d0
#define SW_WR_DESKEWL_CS0_LINE9		0x8d4			/* not in the TRM register list */
#define SW_WR_DESKEWC_CS1_CON(i)	(0x8e0 + 4 * (i))
#define SW_WR_DM_DESKEWC_CS1_CON0	0x900
#define SW_WR_DESKEWC_CS1_LINE9		0x904			/* not in the TRM register list */
/*
 * The last block is the odd one: after SW_DM_DESKEWL_CS1_CON0 (0x930) comes DVFS0_CON5 (0x934), a register of
 * another kind. The vendor trainer's PRBS step puts the tenth word of this block at 0x90c, before the block.
 * SW_WR_DESKEWL_CS1_CON(9) is therefore DVFS0_CON5 and not a tenth line.
 */
#define SW_WR_DESKEWL_CS1_CON(i)	(0x910 + 4 * (i))
#define SW_DM_DESKEWL_CS1_CON0		0x930
#define SW_WR_DESKEWL_CS1_LINE9		0x90c			/* not in the TRM register list */
#define SW_WR_BYTE0_CYC_CS0_CODE	0xdd0
#define SW_WR_BYTE1_CYC_CS0_CODE	0xdd4
#define SW_WR_BYTE0_CYC_CS1_CODE	0xdd8
#define SW_WR_BYTE1_CYC_CS1_CODE	0xddc
#define SW_WR_BYTE0_CYC_CODE(cs)	(0xdd0 + 8 * (cs))	/* the same four by rank number */
#define SW_WR_BYTE1_CYC_CODE(cs)	(0xdd4 + 8 * (cs))

/*
 * ---- PRBS engine: the PHY writes or reads a pseudo-random pattern and measures the window of a whole byte ----
 * It reports per byte ([9:0] byte 0, [25:16] byte 1) how far it moved the centre found by read or write
 * training, and the margins to the left and to the right of the new centre.
 */

/* PRBS_CON0: start and status. */
/* SCHD_CMD_GATING0: commands the PHY's scheduler does not send when "scheduler_sw_mode is enabled" (TRM). */
#define SCHD_CMD_GATING0	0xaec
#define  SCHD_CMD_GATING0_PREA			(1u << 19)	/* precharge all */
#define  SCHD_CMD_GATING0_ACT			(1u << 15)	/* activate */
#define  SCHD_CMD_GATING0_WR			(1u << 14)	/* write */
#define  SCHD_CMD_GATING0_RD			(1u << 12)	/* read */
/* PRBS_CON8: activate and precharge commands between the FIFO commands of a PRBS run. */
#define PRBS_CON8		0x6a4
#define  PRBS_CON8_PRBS_DRAM_ACT_ENABLE		(1u << 31)	/* reset value 1 */
#define  PRBS_CON8_PRBS_TRRD_SHIFT		16		/* [20:16] prbs_tRRD: time between two activates */
#define  PRBS_CON8_PRBS_TRRD_MASK		(0x1fu << 16)
#define PRBS_CON0		0x684
#define  PRBS_CON0_PRBS_DONE			(1u << 0)	/* read only */
#define  PRBS_CON0_PRBS_READ_START		(1u << 1)
#define  PRBS_CON0_PRBS_WRITE_START		(1u << 2)
/* prbs_mpc_mode_APB: 1 = the pattern goes through the memory's write and read FIFO, driven by the scheduler. */
#define  PRBS_CON0_PRBS_MPC_MODE_APB		(1u << 4)
/* prbs_write_cyc_en: the write run may change the cycle delay; for CAL_CON5.wrtrn_cyc_mode = 1. */
#define  PRBS_CON0_PRBS_WRITE_CYC_EN		(1u << 7)

/* PRBS_CON1: options. */
#define PRBS_CON1		0x688
#define  PRBS_CON1_PRBS_TRDDATA_EN_ADJ_SHIFT	5		/* [8:5] prbs_trddata_en_adj */
#define  PRBS_CON1_PRBS_TRDDATA_EN_ADJ_MASK	(0xfu << 5)
#define  PRBS_CON1_PRBS_WRLAT_SHIFT		18		/* [23:18] prbs_wrlat: the memory's write latency */
#define  PRBS_CON1_PRBS_WRLAT_MASK		(0x3fu << 18)
#define  PRBS_CON1_PRBS_CS_SHIFT		24		/* [25:24] prbs_cs: bit 0 rank 0, bit 1 rank 1 */
#define  PRBS_CON1_PRBS_CS_MASK			(3u << 24)

/*
 * PRBS_CON2 (read run) and PRBS_CON3 (write run), read only. Per byte: [9:0] / [25:16] the offset, bit 9 of
 * it = towards smaller codes, [8:0] the amount; [11:10] / [27:26] the search for the right edge ran to the end
 * of the delay line, [13:12] / [29:28] the same for the left edge; in these 2-bit fields bit 1 stands for
 * rank 0 and bit 0 for rank 1. PRBS_CON3 only: bit 14 / 30 prbs_fail_byte0 / 1.
 */
#define PRBS_CON2		0x68c
#define PRBS_CON3		0x690
#define  PRBS_OFFSET_MASK			0x3ffu
#define  PRBS_OFFSET_NEGATIVE			0x200u
#define  PRBS_OFFSET_AMOUNT_MASK		0x1ffu
/* The fail fields of byte 0; those of byte 1 are 16 bits higher. PRBS_FAIL_RANK(r) is the bit of rank r in one. */
#define  PRBS_VWMR_FAIL_SHIFT			10
#define  PRBS_VWML_FAIL_SHIFT			12
#define  PRBS_FAIL_RANK(r)			((r) ? 1u : 2u)
#define  PRBS_CON3_PRBS_FAIL_BYTE0		(1u << 14)	/* the write run failed at its first step */

/* PRBS_CON4, PRBS_CON5: sw_prbs_offsetr0/1 and sw_prbs_offsetw0/1, offsets from software (CAL_CON3.prbs_sw_mode). */
#define PRBS_CON4		0x694
#define PRBS_CON5		0x698

/* PRBS_CON6, PRBS_CON7, read only: prbs_offset_left0/1 and prbs_offset_right0/1, the margins of the last run. */
#define PRBS_CON6		0x69c
#define PRBS_CON7		0x6a0
#define  PRBS_MARGIN_MASK			0x3ffu		/* [9:0] byte 0, [25:16] byte 1 */

/* ---- The PHY's own command scheduler: runs the trainings and the periodic work ---- */

/* SCHD_TRAIN_CON0: which trainings to run, and the start bit. */
#define SCHD_TRAIN_CON0		0xa24
#define  SCHD_TRAIN_CON0_PHY_TRAIN_EN		(1u << 0)	/* start the enabled trainings; clear after done */
#define  SCHD_TRAIN_CON0_PHY_TRAIN_DONE		(1u << 1)	/* read only */
#define  SCHD_TRAIN_CON0_PHY_CBT_EN		(1u << 2)	/* command bus training */
#define  SCHD_TRAIN_CON0_PHY_WRLVL_EN		(1u << 3)	/* write levelling */
#define  SCHD_TRAIN_CON0_PHY_GTTRN_EN		(1u << 4)	/* gate training */
#define  SCHD_TRAIN_CON0_PHY_RDTRN_EN		(1u << 5)	/* read training */
#define  SCHD_TRAIN_CON0_PHY_WRTRN_EN		(1u << 6)	/* write training */
#define  SCHD_TRAIN_CON0_PHY_RDTRN_EN_SHIFT	5		/* the last two as bit numbers */
#define  SCHD_TRAIN_CON0_PHY_WRTRN_EN_SHIFT	6
#define  SCHD_TRAIN_CON0_PHY_RDTRN_RANK_EN_SHIFT 12		/* [13:12] phy_rdtrn_rank_en: bit 0 rank 0, bit 1 rank 1 */
#define  SCHD_TRAIN_CON0_PHY_WRTRN_RANK_EN_SHIFT 14		/* [15:14] phy_wrtrn_rank_en */
#define  SCHD_TRAIN_CON0_DVFS_WRTRN_EN_SHIFT	18		/* [19:18] dvfs_wrtrn_en, per rank */
#define  SCHD_TRAIN_CON0_PERIODIC_WRTRN_EN_SHIFT 22		/* [23:22] periodic_wrtrn_en, per rank */

/* SCHD_TRAIN_CON1: [30:0] periodic_time, the interval of the periodic training in oscillator periods; bit 31 enable. */
#define SCHD_TRAIN_CON1		0xa28
#define  SCHD_TRAIN_CON1_PERIODIC_EN		(1u << 31)

/* SCHD_TIME_CON0, timings of the scheduler's commands: [5:0] WL, [10:6] phy_t_rddata_en, [17:14] tMRR, [23:18] tMRW. */
#define SCHD_TIME_CON0		0xa2c
#define  SCHD_TIME_CON0_PHY_T_RDDATA_EN_SHIFT	6
#define  SCHD_TIME_CON0_PHY_T_RDDATA_EN_MASK	(0x1fu << 6)

/* SCHD_TIME_CON1: [7:0] tCCD, [13:8] tRTP, [21:14] tRCD, [27:22] tWTR, [31:28] tNOP. */
#define SCHD_TIME_CON1		0xa30
/* SCHD_TIME_CON2: [12:6] tMRD, [20:13] tRP, [26:21] tURTW, [30:27] tDES. */
#define SCHD_TIME_CON2		0xa34
/* SCHD_TIME_CON3: [1:0] Additional_WL, [7:4] tBL_divn. */
#define SCHD_TIME_CON3		0xa38
/* SCHD_CMD_CON0: options of the scheduler's commands; bit 0 CAS_EN_APB. */
#define SCHD_CMD_CON0		0xa70

/*
 * LP4_MR_OP0, LP4_MR_OP1: mode register values of an LPDDR4 memory that the PHY uses for the commands of its
 * own trainings. OP0: MR12 [31:24], MR11 [23:16], MR2 [15:8], MR1 [7:0]. OP1: MR13 [7:0].
 */
#define LP4_MR_OP0		0xa80
#define LP4_MR_OP1		0xa84

/* LP5_MR_OP0, mode register values the scheduler uses: [7:0] MR10, [15:8] MR11, [23:16] MR12, [31:24] MR16. */
#define LP5_MR_OP0		0xa88
/* LP5_MR_OP1: [7:0] MR17, [15:8] MR18. */
#define LP5_MR_OP1		0xa8c
/*
 * LP5_MR_OP2, MR2 and MR3 of the memory: [7:0] LP5_MR2_DRAM and [15:8] LP5_MR3_DRAM in normal operation,
 * [23:16] LP5_MR2_PHY and [31:24] LP5_MR3_PHY during write training.
 */
#define LP5_MR_OP2		0xe34

/* WCK2CKSYNC_CON0: [1:0] ctrl_WCK_MODE_APB, [3:2] ctrl_wck_out_enable_APB. */
#define WCK2CKSYNC_CON0		0xadc
/* WCK2CKSYNC_CON1, timing of the WCK start: ctrl_wck_adj, ctrl_wckdur_adj and three more. */
#define WCK2CKSYNC_CON1		0xae0

/* ---- ZQ calibration of the PHY's own drivers, drive strength, termination, reference voltage ---- */

/* ZQ_CON0: default drive and termination codes, and the calibration control. */
#define ZQ_CON0			0x3c8
#define  ZQ_CON0_ZQ_MANUAL_STR			(1u << 1)	/* start a calibration */
#define  ZQ_CON0_ZQ_MANUAL_MODE_SHIFT		2		/* [3:2] zq_manual_mode: 0 = force the codes, 1 = long */
#define  ZQ_CON0_ZQ_MANUAL_MODE_MASK		(3u << 2)
#define  ZQ_CON0_ZQ_CLK_DIV_EN			(1u << 18)	/* divide the clock as ZQ_CON2.ctrl_zq_clk_div says */

/* ZQ_CON1: status. */
#define ZQ_CON1			0x3cc
#define  ZQ_CON1_ZQ_DONE			(1u << 0)	/* the calibration started by zq_manual_str has finished */
#define  ZQ_CON1_ZQ_PENDING			(1u << 1)
#define  ZQ_CON1_ZQ_MON				(1u << 2)	/* 1 = the calibration failed */
#define  ZQ_CON1_ZQ_NMON_SHIFT			3		/* [5:3] zq_nmon: pull-down code found */
#define  ZQ_CON1_ZQ_NMON_MASK			(7u << 3)
#define  ZQ_CON1_ZQ_PMON_SHIFT			6		/* [8:6] zq_pmon: pull-up code found */
#define  ZQ_CON1_ZQ_PMON_MASK			(7u << 6)

/* ZQ_CON2: [15:0] ctrl_zq_clk_div, [21:16] zq_upd_ack_cycle. */
#define ZQ_CON2			0x3d0
#define  ZQ_CON2_CTRL_ZQ_CLK_DIV_MASK		0xffffu

/* ZQ_CON3: drive strength, 3 bits each, of data byte 0, byte 1 and CK: pull-down (..._dds) and pull-up (..._pdds). */
#define ZQ_CON3			0x3d4
/* ZQ_CON5: drive strength of CKE0, CKE1 and RESET. */
#define ZQ_CON5			0x3dc
/* ZQ_CON6, termination of the data bytes: [5:3] zq_ds0_term, [13:11] zq_ds1_term. */
#define ZQ_CON6			0x3e0

/* ZQ_CON9: reference voltage of the data receivers; bits 6, 14 fast boost and 7, 15 power down. */
#define ZQ_CON9			0x3ec
#define  ZQ_CON9_ZQ_DS0_VREF_MASK		0x3fu		/* [5:0] zq_ds0_vref: code of byte 0 */
#define  ZQ_CON9_ZQ_DS1_VREF_SHIFT		8		/* [13:8] zq_ds1_vref: code of byte 1 */
#define  ZQ_CON9_ZQ_DS1_VREF_MASK		(0x3fu << 8)

/*
 * TESTIRCV_CON0: [3:0] dqs0_testircv, [7:4] dqs1_testircv, the receiver test mode of the two strobes; bias
 * current controls above.
 */
#define TESTIRCV_CON0		0x400
#define  TESTIRCV_CON0_DQS0_TESTIRCV_BIT3	(1u << 3)	/* bit 3 of dqs0_testircv: set for the search of the */
#define  TESTIRCV_CON0_DQS1_TESTIRCV_BIT3	(1u << 7)	/* strobe receiver offset; of dqs1_testircv */

/*
 * ---- Per-pad receiver settings ----
 * The TRM lists these registers as one 20-bit test field each, reset value 0x199e0, without a layout. The
 * fields below are what the vendor trainer's tuning steps change; their meaning is taken from that use.
 */

/* TESTILP5_DQ0..15: i = 0..7 is byte 0, 8..15 byte 1. TESTILP5_DM0 and DM1 follow, as index 16 and 17 would be. */
#define TESTILP5_DQ(i)		(0xb00 + 4 * (i))
#define  TESTILP5_DQ_OFFSET_EN			(1u << 2)	/* receiver offset: enable */
#define  TESTILP5_DQ_OFFSET_P_SHIFT		3		/* [5:3] */
#define  TESTILP5_DQ_OFFSET_N_SHIFT		6		/* [8:6] */
#define  TESTILP5_DQ_OFFSET_MASK		(0x3fu << 3)
#define  TESTILP5_DQ_DUTY_EN			(1u << 9)	/* receiver duty: enable */
#define  TESTILP5_DQ_DUTY_P_SHIFT		11		/* [13:11] */
#define  TESTILP5_DQ_DUTY_N_SHIFT		15		/* [17:15] */
#define  TESTILP5_DQ_DUTY_MASK			(7u << 11 | 7u << 15)
#define TESTILP5_DM0		0xb40
#define TESTILP5_DM1		0xb44

/* TESTILP5_DQS0, TESTILP5_DQS1: the read strobes of byte 0 and byte 1. */
#define TESTILP5_DQS0		0xb48
#define TESTILP5_DQS1		0xb4c
#define TESTILP5_DQS(b)		(0xb48 + 4 * (b))		/* the same two by byte number */
#define  TESTILP5_DQS_BIT3			(1u << 3)	/* cleared when the reference code is set; meaning not known */
#define  TESTILP5_DQS_OFFSET_P_SHIFT		4		/* [5:4] receiver offset */
#define  TESTILP5_DQS_OFFSET_N_SHIFT		7		/* [8:7] */
#define  TESTILP5_DQS_OFFSET_MASK		(3u << 4 | 3u << 7)
#define  TESTILP5_DQS_VREF_SHIFT		10		/* [15:10] reference voltage code of the strobe receiver */
#define  TESTILP5_DQS_VREF_MASK			(0x3fu << 10)

#endif

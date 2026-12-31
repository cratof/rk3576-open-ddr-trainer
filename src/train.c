/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * Detection of the fitted memory, LPDDR5 training, and what follows the training: tuning, the result print,
 * memory tests, refresh timing and the hand-over to the next boot stage.
 *
 * Place in the bring-up (main.c has the whole order): lp5_init(0) in lp5init.c starts both channels at
 * WCK 528 MHz for an assumed geometry; lp5_detect() here reads what is fitted; lp5_init(1) starts the channels
 * again for that memory at the operating point; train_and_test() here does the rest.
 *
 * Parts of this file, in order:
 *   1. Mode register read and the PHY's training primitives: one run of a training engine, read training, the
 *      read-delay sweep, write training for high and for low frequencies, the settings before and after.
 *   2. PRBS fine tuning.
 *   3. Tuning of the reference voltages and of the receivers.
 *   4. Print of the training results.
 *   5. Walking-bit test.
 *   6. Memory geometry and detection: lp5_detect().
 *   7. Refresh timing by memory size, and the hand-over.
 *   8. Address test and full pattern test.
 *   9. The sequence: train_and_test().
 *
 * Sources. The training follows TRM 7.6.5 "LPDDR5 Training Procedure" (RK3576 TRM V1.2, part 2):
 *   7.6.5    settings before and after training    train_entry(), train_exit(), resync()
 *   7.6.5.3  read calibration                      rd_train()
 *   7.6.5.4  write calibration                     wr_train_high(), wr_train_low()
 *   7.6.5.5  periodic training                     the end of train_and_test()
 *   7.6.5.6  DVFS training (its enables only)      the end of train_and_test()
 * Command bus training (7.6.5.1), gate training and write levelling are not run here.
 * The TRM does not cover the read-delay sweep, the PRBS step, the tuning, the reference of the DLL tracking and
 * the contents of the hand-over registers. There the code does what the vendor trainer (Rockchip's DDR binary
 * v1.15) does, as noted in research/blob/3-training.md. The comment of each function says which of its steps
 * come from the TRM and which from the vendor trainer. Register and field names are the TRM's: ddrctl.h,
 * ddrphy.h.
 *
 * Words: a rank mask has bit 0 for rank 0 and bit 1 for rank 1, as the rank fields of the controller and of
 * the PHY take it. A code is a position on a delay line in fine steps. Byte 0 and byte 1 are the two data
 * bytes of a channel.
 *
 * Build options (EXTRA=-D..., listed in main.c): NO_TUNE, FORCE_RANKS=1, MEMTEST_FULL=<passes>, and with the
 * last RETENTION=<seconds>.
 */
#include "io.h"
#include "soc.h"
#include "ddrctl.h"
#include "ddrphy.h"
#include "lp5_point.h"
#include "train.h"

/*
 * Frequency bands. PT_FREQ is the WCK frequency in MHz of the point that lp5_init() set up last: 528 in the
 * detection pass, then the operating point (2736 by default). FREQ_WR_LOW_MAX and FREQ_WR_MID_MAX are the
 * limits of TRM 7.6.5.4, the others are the vendor trainer's. Only 528 and 2736 MHz are tested on hardware.
 */
#define FREQ_WR_LOW_MAX		532	/* up to here: low-frequency write training, no delay tracking afterwards */
#define FREQ_MRR_SWEEP_MAX	799	/* up to here the read-delay sweep tests with a mode register read */
#define FREQ_WR_MID_MAX		1065	/* above: tuning, periodic write training, DVFS enables; see wr_train_high() */
#define FREQ_STEP8_MAX		1199	/* up to here the trainings search in steps of 8 fine steps */
#define FREQ_STEP4_MAX		1599	/* up to here in steps of 4, above in single steps */
#define FREQ_PRBS_MIN		1600	/* from here on PRBS fine tuning follows the training */

/* Timeouts in timer ticks. */
#define MRR_TIMEOUT		(50 * TICKS_PER_MS)	/* one mode register read */
#define TRAIN_TIMEOUT		(500 * TICKS_PER_MS)	/* one run of a training engine or of the PRBS engine */
/*
 * Tries of one PRBS run and the pause before a repeat, see prbs_run(). Measured on an 8 GB board and on the
 * ROCK 4D: about 3 runs in 100 fail with a good eye, and a second run started at once often fails as well,
 * while one started a millisecond later mostly passes. Failures can still come in a row: one step was seen to
 * fail four times with about a millisecond between the runs. So the pause doubles with every repeat, from
 * PRBS_RETRY_PAUSE_US up to 16 times that: 1, 2, 4, 8, 16, 16, 16 ms before the second to the eighth run.
 */
#define PRBS_TRIES_APPLY	8
#define PRBS_TRIES_MEASURE	3
#define PRBS_RETRY_PAUSE_US	1000

/* NO_TUNE leaves out part 3. TUNE is a constant, so that the unused code compiles without a warning. */
#ifdef NO_TUNE
#define TUNE			0
#else
#define TUNE			1
#endif

/*
 * Ranks of the channel in work: train_and_test() sets nranks before it calls the functions below for a
 * channel. ALL_RANKS is the rank mask of all of them.
 */
static unsigned nranks = 2;
#define ALL_RANKS	((1u << nranks) - 1)

/* ---- 1. Mode register read and the PHY's training primitives ---- */

/*
 * Read mode register mr of the rank in rank_mask through the controller at ctl. The steps are those of the TRM
 * field texts of MRCTRL0 and MRSTAT:
 *   - clear MRSTAT.mrr_done (mrr_done_clr; the same word leaves mr_rank at its reset value 3);
 *   - wait until MRSTAT.mr_wr_busy is 0;
 *   - MRCTRL0: mr_type = read and the rank; MRCTRL1: the number of the register;
 *   - set MRCTRL0.mr_wr in an access of its own, as the TRM asks;
 *   - wait until mr_wr is 0 again and MRSTAT.mrr_done is 1.
 * Both waits share one budget of 50 ms. Returns MRRDATA0 as read (callers use its low byte), or -1 on timeout.
 */
int64_t mrr(uint32_t ctl, unsigned rank_mask, unsigned mr)
{
	uint64_t t0 = timer_ticks();

	wr32(ctl + MRCTRL0, MRCTRL0_MRR_DONE_CLR | MRCTRL0_MR_RANK(3));
	while (rd32(ctl + MRSTAT) & MRSTAT_MR_WR_BUSY)
		if (timer_ticks() - t0 > MRR_TIMEOUT) return -1;
	wr32(ctl + MRCTRL0, MRCTRL0_MR_RANK(rank_mask) | MRCTRL0_MR_TYPE_READ);
	wr32(ctl + MRCTRL1, mr << MRCTRL1_MR_ADDR_SHIFT);
	wr32(ctl + MRCTRL0, rd32(ctl + MRCTRL0) | MRCTRL0_MR_WR);
	while (rd32(ctl + MRCTRL0) & MRCTRL0_MR_WR || !(rd32(ctl + MRSTAT) & MRSTAT_MRR_DONE))
		if (timer_ticks() - t0 > MRR_TIMEOUT) return -1;
	return rd32(ctl + MRRDATA0);
}

/*
 * Pulse OFFSETD_CON0.ctrl_resync: the PHY takes over the delay codes that were written or changed, and resets
 * its FIFO pointers. TRM 7.6.5, "Update DDRPHY DLL", the step after every training. phy_resync() in lp5init.c
 * is the same pulse.
 */
static void resync(uint32_t phy)
{
	wr32(phy + OFFSETD_CON0, rd32(phy + OFFSETD_CON0) | OFFSETD_CON0_CTRL_RESYNC);
	wr32(phy + OFFSETD_CON0, rd32(phy + OFFSETD_CON0) & ~OFFSETD_CON0_CTRL_RESYNC);
}

/* 1 if the last read or write training found no passing window on a data line or on a DM line. */
static int train_failed(uint32_t phy)
{
	return (rd32(phy + CAL_FAIL_STAT0) & CAL_FAIL_STAT0_DQ_MASK) || (rd32(phy + CAL_FAIL_STAT1) & CAL_FAIL_STAT1_DM_MASK);
}

/*
 * One run of a training engine of the PHY, TRM 7.6.5 from "Enable DDRPHY training mode" to "Disable": enable
 * the engine, select its ranks, set SCHD_TRAIN_CON0.phy_train_en, wait for phy_train_done, clear all three.
 * en_shift is the bit number of the engine's enable (phy_rdtrn_en or phy_wrtrn_en), rank_shift the position of
 * its 2-bit rank field, ranks the rank mask. The last-but-one write also clears phy_train_done in the value
 * written; the bit is read only.
 * Returns 0 when the engine has finished, -1 if it has not within 500 ms. The three are cleared in both cases,
 * so that the next run starts with a new 0 to 1 change of phy_train_en. Whether the training found windows is
 * another question: train_failed().
 */
static int phy_train_run(uint32_t phy, unsigned en_shift, unsigned rank_shift, unsigned ranks)
{
	uint64_t t0 = timer_ticks();
	int r = 0;

	wr32(phy + SCHD_TRAIN_CON0, rd32(phy + SCHD_TRAIN_CON0) | 1u << en_shift);
	wr32(phy + SCHD_TRAIN_CON0, (rd32(phy + SCHD_TRAIN_CON0) & ~(3u << rank_shift)) | ranks << rank_shift);
	wr32(phy + SCHD_TRAIN_CON0, rd32(phy + SCHD_TRAIN_CON0) | SCHD_TRAIN_CON0_PHY_TRAIN_EN);
	while (!(rd32(phy + SCHD_TRAIN_CON0) & SCHD_TRAIN_CON0_PHY_TRAIN_DONE))
		if (timer_ticks() - t0 > TRAIN_TIMEOUT) {
			r = -1;
			break;
		}
	wr32(phy + SCHD_TRAIN_CON0, rd32(phy + SCHD_TRAIN_CON0) &
	     ~(3u << rank_shift | SCHD_TRAIN_CON0_PHY_TRAIN_EN | SCHD_TRAIN_CON0_PHY_TRAIN_DONE));
	wr32(phy + SCHD_TRAIN_CON0, rd32(phy + SCHD_TRAIN_CON0) & ~(1u << en_shift));
	return r;
}

/*
 * The pattern of read training: the memory's mode registers 33 and 34 (pattern A and B), with no line inverted
 * (registers 31 and 32 at 0). The TRM's example is 0x55 / 0x55 with invert masks 0xee; these values are the
 * vendor trainer's.
 */
#define RDC_PATTERN_A		0x55u
#define RDC_PATTERN_B		0xaau
/* Delay on the read data lines before read training, in fine steps, so that the strobe comes first. */
#define RD_DQ_OFFSET		0x10u

/*
 * Read training by the PHY for the ranks in the mask, TRM 7.6.5.3: the PHY finds the window of every data and
 * DM line and of the read strobe and keeps centre and left edge (RD_DESKEW_..., RD_DQS_...).
 * Returns 0, or -1 on timeout or if a line has no window.
 *
 * OFFSET_DQ_CON0 delays the read data of both bytes (TRM field text: before read training, not to be changed
 * afterwards). At its start the PHY itself writes the mode registers 31 to 34 of the memory from OP_CODE_RDC,
 * and it expects the data that CAL_RD_PATTERN_CON0 describes: the two registers must describe the same pattern.
 */
static int rd_train(uint32_t phy, unsigned ranks)
{
	wr32(phy + OFFSET_DQ_CON0, (rd32(phy + OFFSET_DQ_CON0) & ~OFFSET_DQ_CON0_MASK) |
	     RD_DQ_OFFSET << OFFSET_DQ_CON0_CTRL_OFFSET_DQ_DS1_SHIFT | RD_DQ_OFFSET);
	/* in both registers the invert masks, the other half of the word, are 0 */
	wr32(phy + CAL_RD_PATTERN_CON0, RDC_PATTERN_A << CAL_RD_PATTERN_CON0_RDTRN_RDDATA_PATTERN0_SHIFT | RDC_PATTERN_B);
	wr32(phy + OP_CODE_RDC, RDC_PATTERN_B << OP_CODE_RDC_OP_CODE_PATB_SHIFT | RDC_PATTERN_A << OP_CODE_RDC_OP_CODE_PATA_SHIFT);
	if (phy_train_run(phy, SCHD_TRAIN_CON0_PHY_RDTRN_EN_SHIFT, SCHD_TRAIN_CON0_PHY_RDTRN_RANK_EN_SHIFT, ranks))
		return -1;
	return train_failed(phy) ? -1 : 0;
}

/*
 * Close the programming window of a channel's controller (SWCTL.sw_done = 1, TRM 7.6.1) and wait for the
 * acknowledge, as window_close() in lp5init.c does: without it the writes of the window do not count.
 * Returns 0, or -1 with a FAIL line that names the channel and the step.
 */
static int window_close(int ch, uint32_t ctl, const char *step)
{
	if (!ddrctl_sw_done(ctl, 1))
		return 0;
	print("FAIL ch%d: %s: the controller does not acknowledge sw_done\n", ch, step);
	return -1;
}

/*
 * Open the programming window (SWCTL.sw_done = 0) and wait for the acknowledge to go low, as window_open() in
 * lp5init.c does. Without the check, a window that did not open would look closed at once in window_close():
 * the acknowledge is still high. Returns 0, or -1 with a FAIL line.
 */
static int window_open(int ch, uint32_t ctl, const char *step)
{
	if (!ddrctl_sw_done(ctl, 0))
		return 0;
	print("FAIL ch%d: %s: the controller does not acknowledge sw_done = 0\n", ch, step);
	return -1;
}

/* the largest value of DFITMG0.dfi_t_rddata_en */
#define DFI_T_RDDATA_EN_MAX	(DFITMG0_DFI_T_RDDATA_EN_MASK >> DFITMG0_DFI_T_RDDATA_EN_SHIFT)

/*
 * Set the controller's DFITMG0.dfi_t_rddata_en. It is quasi-dynamic, group 1 or 4 (ddrctl.h): the programming
 * window alone is used, there is no traffic during training. Returns 0, or -1 with a FAIL line: the
 * controller does not acknowledge the window, or the value does not fit the field.
 */
int set_dfi_rddata_en(int ch, uint32_t ctl, unsigned value)
{
	if (value > DFI_T_RDDATA_EN_MAX) {
		print("FAIL ch%d: dfi_t_rddata_en %u does not fit its field\n", ch, value);
		return -1;
	}
	if (window_open(ch, ctl, "dfi_t_rddata_en"))
		return -1;
	wr32(ctl + DFITMG0, (rd32(ctl + DFITMG0) & ~DFITMG0_DFI_T_RDDATA_EN_MASK) |
	     value << DFITMG0_DFI_T_RDDATA_EN_SHIFT);
	return window_close(ch, ctl, "dfi_t_rddata_en");
}

#define SWEEP_MAX		18	/* highest phy_t_rddata_en tried */
#define SWEEP_NO_PASS		(-1)	/* rd_sweep(): no value has passed */
#define SWEEP_CTL_FAIL		(-2)	/* rd_sweep(): the controller did not take a setting (FAIL line printed) */
#define MR12_VREF_CA_MASK	0x7f	/* MR12 OP[6:0]; OP[7] selects the byte in byte mode and is not compared */
/*
 * The controller's DFITMG0.dfi_t_rddata_en for a value i of phy_t_rddata_en. LPDDR5: read latency plus the
 * value, times the WCK to CK ratio. LPDDR4X: read latency - 3 + the value, from the vendor trainer's sweep on
 * an LPDDR4X board.
 */
#define DFI_RDDATA_EN(rdlat, i)	(mem_lp4 ? (rdlat) - 3 + (i) : ((rdlat) + (i)) * PT_CKR)

/*
 * Read-delay sweep: find SCHD_TIME_CON0.phy_t_rddata_en, the time from the read latency to the read data
 * enable in memory clock periods. TRM 7.6.5 gives the fixed value 6. The vendor trainer sweeps (its print
 * calls the result "ttot"), and so does this function: every second value up to 18 is tried, and of those
 * that pass the one a step above the lowest is kept, or the highest if that is lower.
 *
 * "Those that pass" are the values of the longest run of passing values in a row (the lower run of two equal
 * ones), so that the value kept is one that has passed itself. On the boards tested all passing values were
 * one run; if there are others outside the run, a WARNING line gives all of them.
 *
 * The read latency (GNR_CON0.ctrl_rdlat_rank0) plus phy_t_rddata_en must be even (TRM field text of
 * phy_t_rddata_en): the sweep starts at 1 or 2 accordingly and steps by 2. It ends before a value whose
 * dfi_t_rddata_en would not fit the controller's field (at 2736 MHz: read latency plus value 32 or more; the
 * boards tested keep 22 or 24), so that the value kept can be written.
 *
 * The test of one value: up to 799 MHz a read of MR12, which the init wrote, with the controller's
 * DFITMG0.dfi_t_rddata_en set to match (DFI_RDDATA_EN()). Above 799 MHz a read training of rank 0.
 *
 * Returns the value kept, SWEEP_NO_PASS if none passes, or SWEEP_CTL_FAIL if the controller did not take a
 * value of dfi_t_rddata_en. The value kept also goes to DFITMG0, and PRBS_CON1 gets its read enable
 * adjustment.
 */
static int rd_sweep(int ch, uint32_t ctl, uint32_t phy)
{
	unsigned rdlat = rd32(phy + GNR_CON0) & GNR_CON0_CTRL_RDLAT_RANK0_MASK, first = 2 - (rdlat & 1);
	unsigned pass = 0, npass = 0, lo = 0, hi = 0, len = 0, start = 0, run = 0, ttot;

	for (unsigned i = first; i <= SWEEP_MAX; i += 2) {
		int ok;

		if (DFI_RDDATA_EN(rdlat, i) > DFI_T_RDDATA_EN_MAX)
			break;
		wr32(phy + SCHD_TIME_CON0, (rd32(phy + SCHD_TIME_CON0) & ~SCHD_TIME_CON0_PHY_T_RDDATA_EN_MASK) |
		     i << SCHD_TIME_CON0_PHY_T_RDDATA_EN_SHIFT);
		if (PT_FREQ > FREQ_MRR_SWEEP_MAX) {
			ok = rd_train(phy, 1) == 0;
		} else {
			if (set_dfi_rddata_en(ch, ctl, DFI_RDDATA_EN(rdlat, i)))
				return SWEEP_CTL_FAIL;
			ok = (mrr(ctl, 1, 12) & MR12_VREF_CA_MASK) == (PT_MR12 & MR12_VREF_CA_MASK);
		}
		if (ok) {
			pass |= 1u << i;
			npass++;
		}
	}
	if (!pass)
		return SWEEP_NO_PASS;
	/* the longest run; the value after the last one tried ends a run that reaches the top */
	for (unsigned i = first; i <= SWEEP_MAX + 2; i += 2) {
		if (i <= SWEEP_MAX && pass >> i & 1) {
			if (!run++)
				start = i;
			continue;
		}
		if (run > len) {
			len = run; lo = start; hi = i - 2;
		}
		run = 0;
	}
	if (npass != len)
		print("read ch%d: WARNING the passing values are not one run: mask %x, %u..%u used\n", ch, pass, lo, hi);
	ttot = lo + 2 < hi ? lo + 2 : hi;
	/* Cannot happen: every value tried gives an even sum. (The TRM would add 1 to an odd sum, not take 1 off.) */
	if ((rdlat + ttot) & 1)
		ttot--;
	print("read ch%d: rdlat %u, pass %u..%u, ttot %u\n", ch, rdlat, lo, hi, ttot);
	wr32(phy + SCHD_TIME_CON0, (rd32(phy + SCHD_TIME_CON0) & ~SCHD_TIME_CON0_PHY_T_RDDATA_EN_MASK) |
	     ttot << SCHD_TIME_CON0_PHY_T_RDDATA_EN_SHIFT);
	/* prbs_trddata_en_adj = 8, its reset value: written here by the vendor trainer */
	wr32(phy + PRBS_CON1, (rd32(phy + PRBS_CON1) & ~PRBS_CON1_PRBS_TRDDATA_EN_ADJ_MASK) |
	     8 << PRBS_CON1_PRBS_TRDDATA_EN_ADJ_SHIFT);
	if (set_dfi_rddata_en(ch, ctl, DFI_RDDATA_EN(rdlat, ttot)))
		return SWEEP_CTL_FAIL;
	return ttot;
}

/*
 * Write training by the PHY for the ranks in the mask, TRM 7.6.5.4 "Normal Initial Training Setting" in its
 * form for 1066 MHz and above: the PHY finds the window of every data and DM line and keeps centre and left
 * edge (WR_DESKEWC_..., WR_DESKEWL_...) and the cycle delays (WR_BYTEn_CYC_...).
 * Returns 0, or -1 on timeout or if a line has no window.
 *
 * train_and_test() calls this for every point above 532 MHz. For 533 to 1065 MHz the TRM has another setting
 * (CAL_CON5.wrtrn_cyc_mode = 1), which is not implemented, and no point in that band is tested.
 *
 * The DLL: train_entry() froze its lock value. The three writes around the threshold are the TRM's steps for
 * the case that PRBS write training follows, and they end with the DLL running again, so the write training
 * itself runs with the DLL free. The vendor trainer does the same.
 */
static int wr_train_high(int ch, uint32_t phy, unsigned ranks)
{
	/* CAL_WR_PATTERN_CON5..19: the patterns 2 to 4 of CAL_CON4.wrtrn_multi_pattern. The vendor trainer's values. */
	static const uint32_t pat[15] = {
		0xaa55aa55, 0xaa55aa55, 0xaa55aa55, 0xaa55aa55,		/* pattern 2, data */
		0xaa55aa55, 0xaaaa5555, 0xaaaa5555, 0x5555aaaa,		/* pattern 3, data */
		0xaa55aa55, 0x55aa55aa, 0x55aa55aa, 0xaa55aa55,		/* pattern 4, data */
		0x00005555, 0x0000aaaa, 0x00005aa5,			/* patterns 2 to 4, DM */
	};

	/* TRM: 1 unless data mask and DBI are both off in the memory; lp5_init() leaves data mask on (DBICTL.dm_en) */
	wr32(phy + CAL_CON0, rd32(phy + CAL_CON0) | CAL_CON0_WRTRN_DBI_CAL_EN);
	/* TRM, 1066 MHz and above: wrtrn_cyc_en = 1, wrtrn_cyc_mode = 0, wrtrn_cyc_th = 31 */
	wr32(phy + CAL_CON5, (rd32(phy + CAL_CON5) &
	     ~(CAL_CON5_WRTRN_CYC_TH_MASK | CAL_CON5_WRTRN_CYC_EN | CAL_CON5_WRTRN_CYC_MODE)) |
	     31u << CAL_CON5_WRTRN_CYC_TH_SHIFT | CAL_CON5_WRTRN_CYC_EN);
	/*
	 * TRM, if PRBS write training follows: wrtrn_cyc_th = ctrl_lock_value / 4, read with the DLL clock gated.
	 * Bits 10:2 of the lock value are copied in place. Bit 10 lands in binary_en, as in the vendor trainer; the
	 * lock value stays below 0x400 at the frequencies of this function.
	 * Not for LPDDR4X: there the vendor trainer leaves wrtrn_cyc_th at 31 and the DLL gated.
	 */
	if (!mem_lp4) {
		wr32(phy + MDLL_CON0, rd32(phy + MDLL_CON0) | MDLL_CON0_CLKM_CG_EN_SW);
		wr32(phy + CAL_CON5, (rd32(phy + CAL_CON5) & ~(CAL_CON5_BINARY_EN | CAL_CON5_WRTRN_CYC_TH_MASK)) |
		     (rd32(phy + MDLL_CON1) & (CAL_CON5_BINARY_EN | CAL_CON5_WRTRN_CYC_TH_MASK)));
		wr32(phy + MDLL_CON0, rd32(phy + MDLL_CON0) & ~MDLL_CON0_CLKM_CG_EN_SW);
	}
	/* TRM: more accesses per code and more patterns make the result stable. Four patterns, num_repeat = 10. */
	wr32(phy + CAL_CON4, (rd32(phy + CAL_CON4) & ~(CAL_CON4_WRTRN_MULTI_PATTERN | CAL_CON4_NUM_REPEAT_MASK)) |
	     CAL_CON4_WRTRN_MULTI_PATTERN | 10u << CAL_CON4_NUM_REPEAT_SHIFT);
	for (int i = 0; i < 15; i++)
		wr32(phy + CAL_WR_PATTERN_CON5 + 4 * i, pat[i]);
	/* pattern 1: four data words and the DM word */
	wr32(phy + CAL_WR_PATTERN_CON0, 0x00ff55aa); wr32(phy + CAL_WR_PATTERN_CON1, 0xff00aa55);
	wr32(phy + CAL_WR_PATTERN_CON2, 0x00ff55aa); wr32(phy + CAL_WR_PATTERN_CON3, 0xff00aa55);
	wr32(phy + CAL_WR_PATTERN_CON4, 0x5aa5);
	if (phy_train_run(phy, SCHD_TRAIN_CON0_PHY_WRTRN_EN_SHIFT, SCHD_TRAIN_CON0_PHY_WRTRN_RANK_EN_SHIFT, ranks)) {
		print("FAIL wr ch%d: training did not finish\n", ch);
		return -1;
	}
	print("wr ch%d: rank0 centre %08x %08x cycles %x %x, rank1 centre %08x %08x cycles %x %x\n", ch,
	      rd32(phy + WR_DESKEWC_CS0_CON(0)), rd32(phy + WR_DESKEWC_CS0_CON(1)),
	      rd32(phy + WR_BYTE0_CYC_CS0_CODE), rd32(phy + WR_BYTE1_CYC_CS0_CODE),
	      rd32(phy + WR_DESKEWC_CS1_CON(0)), rd32(phy + WR_DESKEWC_CS1_CON(1)),
	      rd32(phy + WR_BYTE0_CYC_CS1_CODE), rd32(phy + WR_BYTE1_CYC_CS1_CODE));
	return train_failed(phy) ? -1 : 0;
}

/*
 * The software register for the left edge of write line i of a rank: 0 to 7 the data lines, 8 DM, 9 the tenth
 * word (ddrphy.h). The block of rank 1 has DVFS0_CON5 where the tenth word would follow; that word is at 0x90c,
 * in front of the block.
 */
static uint32_t sw_wr_left(int rank, int i)
{
	if (!rank)
		return SW_WR_DESKEWL_CS0_CON(i);
	return i < 9 ? SW_WR_DESKEWL_CS1_CON(i) : SW_WR_DESKEWL_CS1_LINE9;
}

/*
 * Write training up to 532 MHz, TRM 7.6.5.4 "Low Frequency Initial Training Setting". Returns 0, or -1 on
 * timeout or if a line has no window.
 *
 * The TRM's steps: train with CAL_CON0.dvfs_wr_train_en = 1, CAL_CON4.dvfs_wr_start_adj = 0 and
 * CAL_CON5.wrtrn_cyc_en = 0. Then store the results, add a quarter of the DLL's lock value and write the sums
 * back through the software registers with wr_cal_mode and wr_sw_mode. Then restore dvfs_wr_start_adj = 0xf
 * and dvfs_wr_train_en = 0.
 *
 * As the vendor trainer does it. Rank 0 alone is trained, and both ranks get its values. What the training
 * leaves is taken as an edge of the window: it goes to the "left" registers as it is, and the centre is the
 * edge plus a quarter of a WCK period. That quarter is half of `unit`: a quarter of the lock value as in the
 * TRM, or half of it in the low speed mode of the DLL, where the lock value counts half a period. The sum is
 * split into a code below `unit` and a number of half periods for the cycle registers (their fields count
 * halves of tWCK). The tenth word of each block is treated like a line (ddrphy.h). The software registers are
 * cleared again after the PHY has taken them over. dvfs_wrtrn_mode, next to dvfs_wr_start_adj, is cleared for
 * the training and set afterwards (0x2f is the reset value of the two).
 *
 * One difference from the vendor trainer: in this routine it writes the tenth left word of rank 1 to 0x934,
 * which the TRM lists as DVFS0_CON5. Here the word goes to 0x90c, where the vendor trainer's PRBS step and its
 * copies of the results have it (sw_wr_left()).
 */
static int wr_train_low(int ch, uint32_t phy)
{
	uint32_t v[10], cyc0 = 0, cyc1 = 0, unit;

	wr32(phy + CAL_CON0, rd32(phy + CAL_CON0) | CAL_CON0_DVFS_WR_TRAIN_EN);
	wr32(phy + CAL_CON4, rd32(phy + CAL_CON4) & ~(CAL_CON4_DVFS_WRTRN_MODE | CAL_CON4_DVFS_WR_START_ADJ_MASK));
	wr32(phy + CAL_CON5, rd32(phy + CAL_CON5) & ~CAL_CON5_WRTRN_CYC_EN);
	/* pattern 1: four data words and the DM word */
	wr32(phy + CAL_WR_PATTERN_CON0, 0x00ff55aa); wr32(phy + CAL_WR_PATTERN_CON1, 0xff00aa55);
	wr32(phy + CAL_WR_PATTERN_CON2, 0x00ff55aa); wr32(phy + CAL_WR_PATTERN_CON3, 0xff00aa55);
	wr32(phy + CAL_WR_PATTERN_CON4, 0x5aa5);
	if (phy_train_run(phy, SCHD_TRAIN_CON0_PHY_WRTRN_EN_SHIFT, SCHD_TRAIN_CON0_PHY_WRTRN_RANK_EN_SHIFT, 1)) {
		print("FAIL wr ch%d: training did not finish\n", ch);
		return -1;
	}

	/*
	 * unit: half a WCK period in fine steps. In the low speed mode of the DLL (ctrl_half) the lock value is
	 * that; otherwise it counts a whole period.
	 */
	unit = rd32(phy + MDLL_CON1) & MDLL_CON1_CTRL_LOCK_VALUE_MASK;
	if (!(rd32(phy + MDLL_CON0) & MDLL_CON0_CTRL_HALF))
		unit /= 2;
	if (!unit) {
		print("FAIL wr ch%d: the DLL lock value gives no unit for the write delays (MDLL_CON1 %08x)\n", ch,
		      rd32(phy + MDLL_CON1));
		return -1;
	}
	for (int i = 0; i < 9; i++)				/* DQ0..7 and DM */
		v[i] = rd32(phy + WR_DESKEWC_CS0_CON(i));
	v[9] = rd32(phy + WR_DESKEWC_CS0_LINE9);
	wr32(phy + CAL_CON0, rd32(phy + CAL_CON0) | CAL_CON0_WR_CAL_MODE);
	wr32(phy + CAL_CON3, rd32(phy + CAL_CON3) | CAL_CON3_WR_SW_MODE);
	for (int i = 0; i < 10; i++) {
		/* per byte: the edge plus a quarter period */
		uint32_t x0 = (v[i] & DESKEW_CODE_MASK) + unit / 2, x1 = (v[i] >> 16 & DESKEW_CODE_MASK) + unit / 2;
		uint32_t c = x0 % unit | (x1 % unit) << 16;

		wr32(phy + sw_wr_left(0, i), v[i]);
		wr32(phy + sw_wr_left(1, i), v[i]);
		wr32(phy + SW_WR_DESKEWC_CS0_CON(i), c); wr32(phy + SW_WR_DESKEWC_CS1_CON(i), c);
		cyc0 |= (x0 / unit & 7) << 3 * i; cyc1 |= (x1 / unit & 7) << 3 * i;
		wr32(phy + SW_WR_BYTE0_CYC_CS0_CODE, cyc0); wr32(phy + SW_WR_BYTE0_CYC_CS1_CODE, cyc0);
		wr32(phy + SW_WR_BYTE1_CYC_CS0_CODE, cyc1); wr32(phy + SW_WR_BYTE1_CYC_CS1_CODE, cyc1);
	}
	print("wr ch%d: unit %u, edges %08x %08x %08x %08x .., cycles %x %x, fail %x %x\n", ch, unit, v[0], v[1], v[2], v[3],
	      cyc0, cyc1, rd32(phy + CAL_FAIL_STAT0) & CAL_FAIL_STAT0_DQ_MASK, rd32(phy + CAL_FAIL_STAT1) & CAL_FAIL_STAT1_DM_MASK);
	resync(phy);
	wr32(phy + CAL_CON3, rd32(phy + CAL_CON3) & ~CAL_CON3_WR_SW_MODE);
	/* dvfs_wrtrn_mode = 1 and dvfs_wr_start_adj = 0xf */
	wr32(phy + CAL_CON4, (rd32(phy + CAL_CON4) & ~(CAL_CON4_DVFS_WRTRN_MODE | CAL_CON4_DVFS_WR_START_ADJ_MASK)) |
	     CAL_CON4_DVFS_WRTRN_MODE | 0xf);
	wr32(phy + CAL_CON0, rd32(phy + CAL_CON0) & ~CAL_CON0_DVFS_WR_TRAIN_EN);
	for (int i = 0; i < 10; i++) {
		wr32(phy + sw_wr_left(0, i), 0);
		wr32(phy + sw_wr_left(1, i), 0);
		wr32(phy + SW_WR_DESKEWC_CS0_CON(i), 0); wr32(phy + SW_WR_DESKEWC_CS1_CON(i), 0);
	}
	wr32(phy + SW_WR_BYTE0_CYC_CS0_CODE, 0); wr32(phy + SW_WR_BYTE0_CYC_CS1_CODE, 0);
	wr32(phy + SW_WR_BYTE1_CYC_CS0_CODE, 0); wr32(phy + SW_WR_BYTE1_CYC_CS1_CODE, 0);
	resync(phy);
	return train_failed(phy) ? -1 : 0;
}

/*
 * Before a training. TRM 7.6.5 "Settings before training" asks for: OFFSETD_CON0.upd_mode = 0, the frequency
 * in DVFS_CON.freq_train, initial reference voltages, and clkm_cg_en_sw = 1. The second and third are part of
 * lp5_init(). (TRM 7.6.4, for LPDDR4, adds that the controller must not ask for updates during training:
 * lp5_init() leaves its periodic update requests off, DFIUPD0.dis_auto_ctrlupd.)
 *
 * From the vendor trainer: the controller sends no ZQ commands and no refresh meanwhile, the delay tracking
 * (cal_vtc_en) is off, and the step size of the search depends on the frequency.
 */
void train_entry(uint32_t ctl, uint32_t phy)
{
	wr32(ctl + ZQCTL0, rd32(ctl + ZQCTL0) | ZQCTL0_DIS_AUTO_ZQ);
	wr32(ctl + RFSHCTL0, rd32(ctl + RFSHCTL0) | RFSHCTL0_DIS_AUTO_REFRESH);
	wr32(ctl + RFSHCTL0, rd32(ctl + RFSHCTL0) ^ RFSHCTL0_REFRESH_UPDATE_LEVEL);	/* one toggle applies it */
	wr32(phy + CAL_CON0, rd32(phy + CAL_CON0) & ~CAL_CON0_CAL_VTC_EN);
	wr32(phy + OFFSETD_CON0, rd32(phy + OFFSETD_CON0) & ~OFFSETD_CON0_UPD_MODE);	/* the PHY asks for updates */
	/* freeze the lock value of the DLL (the TRM's text names MDLL_CON1 here; the field is in MDLL_CON0) */
	wr32(phy + MDLL_CON0, rd32(phy + MDLL_CON0) | MDLL_CON0_CLKM_CG_EN_SW);
	/* rdlvl_incr_adj: 8, 4 or 1 fine steps per step of the search */
	wr32(phy + CAL_CON1, (rd32(phy + CAL_CON1) & ~CAL_CON1_RDLVL_INCR_ADJ_MASK) |
	     (PT_FREQ <= FREQ_STEP8_MAX ? 8u : PT_FREQ <= FREQ_STEP4_MAX ? 4u : 1u) << CAL_CON1_RDLVL_INCR_ADJ_SHIFT);
}

/*
 * After a training: TRM 7.6.5 "Setting after training" and "Update DDRPHY DLL", in the TRM's order, then
 * refresh and ZQ commands from the controller again.
 *
 * Two differences from the TRM's list. cal_vtc_en is set only above 532 MHz, as in the vendor trainer; the TRM
 * has no condition. CAL_CON0.dvfs_wr_train_en = 1, the last item of "Setting after training", is not set here:
 * the field has to be 0 during initial training (TRM DDRPHY_CAL_CON0), and tuning trains again after this
 * function. It is set once, at the end of train_and_test(), above 1065 MHz.
 */
void train_exit(uint32_t ctl, uint32_t phy)
{
	wr32(phy + MDLL_CON0, rd32(phy + MDLL_CON0) & ~MDLL_CON0_CLKM_CG_EN_SW);	/* the DLL locks again */
	wr32(phy + CAL_CON5, rd32(phy + CAL_CON5) & ~CAL_CON5_WRTRN_CYC_MODE);	/* 0 in normal operation */
	if (PT_FREQ > FREQ_WR_LOW_MAX)
		wr32(phy + CAL_CON0, rd32(phy + CAL_CON0) | CAL_CON0_CAL_VTC_EN);	/* track voltage and temperature */
	resync(phy);
	wr32(ctl + ZQCTL0, rd32(ctl + ZQCTL0) & ~ZQCTL0_DIS_AUTO_ZQ);
	wr32(ctl + RFSHCTL0, rd32(ctl + RFSHCTL0) & ~RFSHCTL0_DIS_AUTO_REFRESH);
	wr32(ctl + RFSHCTL0, rd32(ctl + RFSHCTL0) ^ RFSHCTL0_REFRESH_UPDATE_LEVEL);	/* one toggle applies it */
}

/* ---- 2. PRBS fine tuning ---- */

/*
 * Add the offsets of a PRBS run to the two codes of a delay word. v has a code in [9:0] for byte 0 and in
 * [25:16] for byte 1; status (PRBS_CON2 or PRBS_CON3) has the offsets in the same places: an amount of 9 bits,
 * and bit 9 set means subtract. mask is the width of a code: DESKEW_CODE_MASK for the codes of the lines,
 * RD_DQS_CODE_MASK for the read strobe codes, which are 9 bits wide. Each sum is cut to that width without a
 * check of the range.
 */
static uint32_t add_off(uint32_t v, uint32_t status, uint32_t mask)
{
	uint32_t out = 0;

	for (int b = 0; b < 2; b++) {
		uint32_t x = v >> 16 * b & mask, o = status >> 16 * b & PRBS_OFFSET_MASK;

		x = o & PRBS_OFFSET_NEGATIVE ? x - (o & PRBS_OFFSET_AMOUNT_MASK) : x + (o & PRBS_OFFSET_AMOUNT_MASK);
		out |= (x & mask) << 16 * b;
	}
	return out;
}

/* What prbs_run() does. */
enum prbs_mode {
	PRBS_APPLY,		/* a read run and a write run on every rank; the results are applied and printed */
	PRBS_MEASURE_RD,	/* a read run on every rank, to measure the eye; nothing is applied or printed */
	PRBS_MEASURE_WR,	/* the same with a write run */
};

/*
 * PRBS fine tuning. The PHY reads or writes a pseudo-random pattern through the memory's FIFO (PRBS_CON0
 * PRBS_MPC_MODE_APB) and measures, for a rank and per byte, how far the centre of the eye is from the position
 * that read or write training found (PRBS_CON2, PRBS_CON3) and the margins to the left and right of it
 * (PRBS_CON6, PRBS_CON7). The TRM describes these registers and names the step once (7.6.5.4) but gives no
 * procedure: the sequence and the checks are the vendor trainer's.
 *
 * A run counts as failed if it does not finish within 500 ms, if a fail bit of this rank is set for a byte, if
 * a write run fails at its first step, or if a margin is at its maximum. The status registers keep the values
 * of the run before when a run does not finish, so they say nothing then.
 *
 * A failed run is repeated, because the engine now and then reports a failure where the eye is open: the
 * recorded traces of the vendor trainer show its repeats too (it makes up to three runs of a step and reports
 * no error when the third fails too). Here the repeat waits first: PRBS_RETRY_PAUSE_US before the second run
 * and twice as long before each further one, up to 16 times that. In mode PRBS_APPLY there are up to
 * PRBS_TRIES_APPLY runs, since a failure there ends the whole bring-up; the line on the console ends with the
 * number of runs, and with FAIL after it if the last run failed as well. The measuring modes make up to
 * PRBS_TRIES_MEASURE runs: there a failure is the normal answer at a setting with a closed eye. A run that
 * does not finish is not repeated; a line on the console says so: a FAIL line in mode PRBS_APPLY, a warning
 * in the two others, where the caller goes on with an eye of width 0.
 *
 * In mode PRBS_APPLY the results of training are then copied to the software registers, the strobe centres
 * (read) and the line centres (write) with the measured offset added, and written into the PHY with
 * rd_sw_mode / wr_sw_mode. That needs LP_CON0.pcl_pd = 0 (TRM field texts), which lp5_init() leaves so. The
 * PHY's own PRBS offsets are cleared at the end (prbs_sw_mode with PRBS_CON4 and PRBS_CON5 at 0), because
 * they are in the codes now. After a failed run nothing more is applied.
 *
 * w, if not 0: w[rank][byte] gets the width of the eye, left plus right margin, from the last kind of run
 * made; 0 if the run failed.
 *
 * Returns 0, or -1 if a run failed in mode PRBS_APPLY.
 */
static int prbs_run(int ch, uint32_t ctl, uint32_t phy, enum prbs_mode mode, uint16_t w[2][2])
{
	static const uint16_t dqs_c[2] = { RD_DQS_VWMC_CS0_CON0, RD_DQS_VWMC_CS1_CON0 };
	static const uint16_t dqs_l[2] = { RD_DQS_VWML_CS0_CON0, RD_DQS_VWML_CS1_CON0 };
	uint32_t vtc, st[2][2];
	int err = 0;

	vtc = rd32(phy + CAL_CON0) & CAL_CON0_CAL_VTC_EN;	/* before train_entry(), which switches it off */
	train_entry(ctl, phy);
	if (mem_lp4) {
		/*
		 * LPDDR4X, all from the vendor trainer: the scheduler holds back four commands; no activate and
		 * precharge between the FIFO commands (the time between activates is set all the same: 10 ns in
		 * clock periods, which is twice the TRM's formula for the field, then the enable is cleared); the
		 * write latency; and the engine runs without PRBS_MPC_MODE_APB and without phy_train_en.
		 */
		uint32_t trrd = (PT_FREQ * 10 + 999) / 1000 << PRBS_CON8_PRBS_TRRD_SHIFT;

		wr32(phy + SCHD_CMD_GATING0, rd32(phy + SCHD_CMD_GATING0) | SCHD_CMD_GATING0_PREA | SCHD_CMD_GATING0_ACT |
		     SCHD_CMD_GATING0_WR | SCHD_CMD_GATING0_RD);
		wr32(phy + PRBS_CON8, (rd32(phy + PRBS_CON8) & ~PRBS_CON8_PRBS_TRRD_MASK) | trrd);
		wr32(phy + PRBS_CON8, rd32(phy + PRBS_CON8) & ~PRBS_CON8_PRBS_DRAM_ACT_ENABLE);
		wr32(phy + PRBS_CON1, (rd32(phy + PRBS_CON1) & ~PRBS_CON1_PRBS_WRLAT_MASK) | PT_WL << PRBS_CON1_PRBS_WRLAT_SHIFT);
		wr32(phy + PRBS_CON0, rd32(phy + PRBS_CON0) & ~(PRBS_CON0_PRBS_WRITE_CYC_EN | PRBS_CON0_PRBS_MPC_MODE_APB));
	} else {
		wr32(phy + SCHD_TRAIN_CON0, rd32(phy + SCHD_TRAIN_CON0) &
		     ~(SCHD_TRAIN_CON0_PHY_WRLVL_EN | SCHD_TRAIN_CON0_PHY_GTTRN_EN | SCHD_TRAIN_CON0_PHY_RDTRN_EN |
		       SCHD_TRAIN_CON0_PHY_WRTRN_EN));
		wr32(phy + PRBS_CON0, (rd32(phy + PRBS_CON0) & ~PRBS_CON0_PRBS_WRITE_CYC_EN) | PRBS_CON0_PRBS_MPC_MODE_APB);
	}

	/* wr = 0: read runs, wr = 1: write runs */
	for (int wr = mode == PRBS_MEASURE_WR; wr < (mode == PRBS_MEASURE_RD ? 1 : 2); wr++) {
		for (int r = 0; r < (int)nranks; r++) {
			/* TRM PRBS_CON2, PRBS_CON3: in each fail field bit 1 is rank 0 and bit 0 is rank 1 */
			uint32_t fail_bit = PRBS_FAIL_RANK(r), s = 0, left = 0, right = 0;
			int ok = 0, done = 1, tries = 0;

			while (!ok && done && tries < (mode ? PRBS_TRIES_MEASURE : PRBS_TRIES_APPLY)) {
				uint64_t t0;

				if (tries)
					udelay(PRBS_RETRY_PAUSE_US << (tries <= 4 ? tries - 1 : 4));
				tries++;
				t0 = timer_ticks();

				wr32(phy + PRBS_CON1, (rd32(phy + PRBS_CON1) & ~PRBS_CON1_PRBS_CS_MASK) |
				     1u << (PRBS_CON1_PRBS_CS_SHIFT + r));
				if (!mem_lp4)
					wr32(phy + SCHD_TRAIN_CON0, rd32(phy + SCHD_TRAIN_CON0) | SCHD_TRAIN_CON0_PHY_TRAIN_EN);
				wr32(phy + PRBS_CON0, rd32(phy + PRBS_CON0) |
				     (wr ? PRBS_CON0_PRBS_WRITE_START : PRBS_CON0_PRBS_READ_START));
				done = 1;
				while (!(rd32(phy + PRBS_CON0) & PRBS_CON0_PRBS_DONE))
					if (timer_ticks() - t0 > TRAIN_TIMEOUT) {
						done = 0;
						break;
					}
				wr32(phy + PRBS_CON0, rd32(phy + PRBS_CON0) &
				     ~(wr ? PRBS_CON0_PRBS_WRITE_START : PRBS_CON0_PRBS_READ_START));
				s = rd32(phy + (wr ? PRBS_CON3 : PRBS_CON2));
				left = rd32(phy + PRBS_CON6); right = rd32(phy + PRBS_CON7);
				if (!mem_lp4)
					wr32(phy + SCHD_TRAIN_CON0, rd32(phy + SCHD_TRAIN_CON0) & ~SCHD_TRAIN_CON0_PHY_TRAIN_EN);
				ok = done;
				for (int b = 0; b < 2; b++) {
					uint32_t f = s >> 16 * b;

					if ((f >> PRBS_VWMR_FAIL_SHIFT & 3 & fail_bit) ||
					    (f >> PRBS_VWML_FAIL_SHIFT & 3 & fail_bit) ||
					    (wr && (f & PRBS_CON3_PRBS_FAIL_BYTE0)) ||
					    (left >> 16 * b & PRBS_MARGIN_MASK) == PRBS_MARGIN_MASK ||
					    (right >> 16 * b & PRBS_MARGIN_MASK) == PRBS_MARGIN_MASK)
						ok = 0;
				}
				if (ok)
					resync(phy);
			}
			st[wr][r] = s;
			if (w) {
				w[r][0] = ok ? (left & PRBS_MARGIN_MASK) + (right & PRBS_MARGIN_MASK) : 0;
				w[r][1] = ok ? (left >> 16 & PRBS_MARGIN_MASK) + (right >> 16 & PRBS_MARGIN_MASK) : 0;
				if (nranks == 1) {		/* one rank: callers look at both entries */
					w[1][0] = w[0][0]; w[1][1] = w[0][1];
				}
			}
			if (!done && mode)
				print("prbs ch%d %s rank%d: WARNING run did not finish, taken as an eye of width 0\n", ch,
				      wr ? "wr" : "rd", r);
			if (mode)
				continue;
			if (!done)
				print("FAIL prbs ch%d %s rank%d: run did not finish\n", ch, wr ? "wr" : "rd", r);
			else
				print("prbs ch%d %s rank%d: offset %s%u %s%u, eye %u+%u %u+%u, %d run%s%s\n", ch,
				      wr ? "wr" : "rd", r,
				      s & PRBS_OFFSET_NEGATIVE ? "-" : "+", s & PRBS_OFFSET_AMOUNT_MASK,
				      s & PRBS_OFFSET_NEGATIVE << 16 ? "-" : "+", s >> 16 & PRBS_OFFSET_AMOUNT_MASK,
				      left & PRBS_MARGIN_MASK, right & PRBS_MARGIN_MASK,
				      left >> 16 & PRBS_MARGIN_MASK, right >> 16 & PRBS_MARGIN_MASK,
				      tries, tries == 1 ? "" : "s", ok ? "" : " FAIL");
			if (!ok)
				err = -1;
		}
		if (err || mode)
			continue;
		if (!wr) {
			/* read: the results of both ranks to the software registers, the strobe centres with the offset */
			for (int r = 0; r < (int)nranks; r++) {
				/* d + 4 is the strobe centre; the registers of DQ0..7 follow that of DM, 4 apart */
				uint32_t d = r ? SW_RD_DQS_VWML_CS1_CON0 : SW_RD_DQS_VWML_CS0_CON0;
				uint32_t e = r ? SW_RD_DESKEW_CENTER_CS1_CON_DM : SW_RD_DESKEW_CENTER_CS0_CON_DM;
				uint32_t f = r ? SW_RD_DESKEW_LEFT_CS1_CON_DM : SW_RD_DESKEW_LEFT_CS0_CON_DM;

				wr32(phy + d + 4, add_off(rd32(phy + dqs_c[r]), st[0][r], RD_DQS_CODE_MASK));
				wr32(phy + d, rd32(phy + dqs_l[r]));
				wr32(phy + e, rd32(phy + (r ? RD_DESKEW_CENTER_CS1_CON_DM : RD_DESKEW_CENTER_CS0_CON_DM)));
				wr32(phy + f, rd32(phy + (r ? RD_DESKEW_LEFT_CS1_CON_DM : RD_DESKEW_LEFT_CS0_CON_DM)));
				for (int j = 0; j < 8; j++) {
					wr32(phy + e + 4 + 4 * j,
					     rd32(phy + (r ? RD_DESKEW_CENTER_CS1_CON(j) : RD_DESKEW_CENTER_CS0_CON(j))));
					wr32(phy + f + 4 + 4 * j,
					     rd32(phy + (r ? RD_DESKEW_LEFT_CS1_CON(j) : RD_DESKEW_LEFT_CS0_CON(j))));
				}
			}
			wr32(phy + CAL_CON0, rd32(phy + CAL_CON0) | CAL_CON0_RD_CAL_MODE);
			wr32(phy + CAL_CON3, rd32(phy + CAL_CON3) | CAL_CON3_RD_SW_MODE);	/* into the PHY */
			udelay(1);
			wr32(phy + CAL_CON3, rd32(phy + CAL_CON3) & ~CAL_CON3_RD_SW_MODE);
		} else {
			/* write: cycle codes and left edges as they are, the centres with the offset; ten words per block */
			for (int r = 0; r < (int)nranks; r++) {
				wr32(phy + SW_WR_BYTE0_CYC_CODE(r), rd32(phy + WR_BYTE0_CYC_CODE(r)));
				wr32(phy + SW_WR_BYTE1_CYC_CODE(r), rd32(phy + WR_BYTE1_CYC_CODE(r)));
				for (int j = 0; j < 10; j++) {
					uint32_t c = j < 9 ? (r ? WR_DESKEWC_CS1_CON(0) : WR_DESKEWC_CS0_CON(0)) + 12 * j :
						     (r ? WR_DESKEWC_CS1_LINE9 : WR_DESKEWC_CS0_LINE9);
					uint32_t lft = j < 9 ? (r ? WR_DESKEWL_CS1_CON(0) : WR_DESKEWL_CS0_CON(0)) + 12 * j :
						       (r ? WR_DESKEWL_CS1_LINE9 : WR_DESKEWL_CS0_LINE9);

					wr32(phy + (r ? SW_WR_DESKEWC_CS1_CON(0) : SW_WR_DESKEWC_CS0_CON(0)) + 4 * j,
					     add_off(rd32(phy + c), st[1][r], DESKEW_CODE_MASK));
					wr32(phy + sw_wr_left(r, j), rd32(phy + lft));
				}
			}
			wr32(phy + CAL_CON0, rd32(phy + CAL_CON0) | CAL_CON0_WR_CAL_MODE);
			wr32(phy + CAL_CON3, rd32(phy + CAL_CON3) | CAL_CON3_WR_SW_MODE);	/* into the PHY */
			udelay(1);
			wr32(phy + CAL_CON3, rd32(phy + CAL_CON3) & ~CAL_CON3_WR_SW_MODE);
		}
	}
	/* a pulse of wrlvl_mode and ca_cal_mode, as the vendor trainer makes it here; its purpose is not known */
	wr32(phy + CAL_CON0, rd32(phy + CAL_CON0) | (CAL_CON0_WRLVL_MODE | CAL_CON0_CA_CAL_MODE));
	udelay(1);
	wr32(phy + CAL_CON0, rd32(phy + CAL_CON0) & ~(CAL_CON0_WRLVL_MODE | CAL_CON0_CA_CAL_MODE));
	/* as train_exit(), with cal_vtc_en back to what it was and the PRBS offsets cleared before refresh returns */
	wr32(phy + MDLL_CON0, rd32(phy + MDLL_CON0) & ~MDLL_CON0_CLKM_CG_EN_SW);
	wr32(phy + CAL_CON0, (rd32(phy + CAL_CON0) & ~CAL_CON0_CAL_VTC_EN) | vtc);
	resync(phy);
	wr32(phy + CAL_CON3, rd32(phy + CAL_CON3) | CAL_CON3_PRBS_SW_MODE);
	wr32(phy + PRBS_CON4, 0);
	wr32(phy + PRBS_CON5, 0);
	wr32(phy + CAL_CON3, rd32(phy + CAL_CON3) & ~CAL_CON3_PRBS_SW_MODE);
	resync(phy);
	wr32(ctl + ZQCTL0, rd32(ctl + ZQCTL0) & ~ZQCTL0_DIS_AUTO_ZQ);
	wr32(ctl + RFSHCTL0, rd32(ctl + RFSHCTL0) & ~RFSHCTL0_DIS_AUTO_REFRESH);
	wr32(ctl + RFSHCTL0, rd32(ctl + RFSHCTL0) ^ RFSHCTL0_REFRESH_UPDATE_LEVEL);	/* one toggle applies it */
	return err;
}

/* ---- 3. Tuning of the reference voltages and of the receivers ---- */

#define VREF_CODES		64

/*
 * Voltage of each code of the PHY's receiver references (ZQ_CON9, TESTILP5_DQS), in 0.1 % of VDDQ. The TRM
 * refers to an IO data sheet for the meaning of the codes; this table is the vendor trainer's.
 */
static const uint16_t phy_vref_tab[VREF_CODES] = {
	106, 114, 122, 131, 139, 147, 155, 163, 172, 180, 189, 197, 205, 213, 225, 233, 241, 249, 258, 266, 274, 282,
	291, 299, 307, 315, 324, 332, 343, 351, 360, 368, 376, 384, 393, 401, 409, 417, 426, 434, 442, 450, 461, 470,
	478, 486, 495, 503, 511, 519, 527, 536, 544, 552, 561, 569, 580, 588, 597, 605, 613, 621, 630, 638,
};

/* The lowest code whose voltage is at least v (in 0.1 % of VDDQ); 0 if there is none. */
static unsigned vref_code(unsigned v)
{
	for (unsigned c = 0; c < VREF_CODES; c++)
		if (phy_vref_tab[c] >= v)
			return c;
	return 0;
}

/*
 * Reference voltage of the data receivers of both bytes: ZQ_CON9.zq_ds0_vref and zq_ds1_vref. The other bits of
 * the register (fast boost and power down of the two references) stay as they are.
 */
static void rx_vref_set(uint32_t phy, unsigned code)
{
	wr32(phy + ZQ_CON9, (rd32(phy + ZQ_CON9) & ~(ZQ_CON9_ZQ_DS1_VREF_MASK | ZQ_CON9_ZQ_DS0_VREF_MASK)) |
	     code << ZQ_CON9_ZQ_DS1_VREF_SHIFT | code);
	resync(phy);
}

/* Reference voltage of the strobe receivers of both bytes. The fields are not in the TRM: see ddrphy.h. */
static void rx_dqs_vref_set(uint32_t phy, unsigned code)
{
	wr32(phy + TESTILP5_DQS0, (rd32(phy + TESTILP5_DQS0) & ~(TESTILP5_DQS_VREF_MASK | TESTILP5_DQS_BIT3)) |
	     code << TESTILP5_DQS_VREF_SHIFT);
	wr32(phy + TESTILP5_DQS1, (rd32(phy + TESTILP5_DQS1) & ~(TESTILP5_DQS_VREF_MASK | TESTILP5_DQS_BIT3)) |
	     code << TESTILP5_DQS_VREF_SHIFT);
}

/*
 * Read training of the ranks in the mask as a training of its own, with the settings before and after.
 * Returns 0 if it passed, and also if none of the ranks is fitted.
 */
static int rd_retrain(uint32_t ctl, uint32_t phy, unsigned ranks)
{
	int r;

	if (!(ranks & ALL_RANKS))
		return 0;
	train_entry(ctl, phy);
	r = rd_train(phy, ranks);
	train_exit(ctl, phy);
	return r;
}

/* The lines of a channel as rd_width() and TESTILP5_DQ() count them: DQ0..15, then the DM line of each byte. */
#define RX_LINES		18

/*
 * Half the read window of line idx on rank 0, centre minus left edge in fine steps, as the last read training
 * left it. idx: 0..7 the data lines of byte 0, 8..15 those of byte 1, 16 and 17 the DM lines of byte 0 and 1.
 */
static unsigned rd_width(uint32_t phy, unsigned idx)
{
	unsigned hi = idx >= 8 && idx != 16, j = idx & 7;
	uint32_t c = rd32(phy + (idx >= 16 ? RD_DESKEW_CENTER_CS0_CON_DM : RD_DESKEW_CENTER_CS0_CON(j)));
	uint32_t l = rd32(phy + (idx >= 16 ? RD_DESKEW_LEFT_CS0_CON_DM : RD_DESKEW_LEFT_CS0_CON(j)));

	c = c >> 16 * hi & DESKEW_CODE_MASK; l = l >> 16 * hi & DESKEW_CODE_MASK;
	return c > l ? c - l : 0;
}

/* The memory's reference for the data lines, MR14 and MR15: 10 % of VDDQ plus 0.5 % per code, up to 73.5 %. */
/*
 * The memory's reference for its data receivers, MR14, in 0.1 % of VDDQ.
 * LPDDR5: 10 % plus 0.5 % per code. LPDDR4X (JESD209-4-1): OP[5:0] is the code in steps of 0.6 % and OP[6] the
 * range: 15.0 % at code 0 in range 0, 32.9 % in range 1. Codes are made for range 0 only, up to its last code
 * 50 (45 %), and rounded down, which gives the codes the vendor trainer writes.
 */
#define MR14_TO_VREF(code)	(mem_lp4 ? ((code) & 0x40 ? 329u : 150u) + 6 * ((code) & 0x3f) : (code) * 5 + 100)
#define VREF_TO_MR14(v)		(mem_lp4 ? ((v) - 150) / 6 : ((v) - 100) / 5)
#define TX_VREF_MIN		(mem_lp4 ? 150 : 100)
#define TX_VREF_MAX		(mem_lp4 ? 450 : 735)

#define RX_EYE_MIN		25	/* read eye in fine steps that a receiver reference must give on every byte */
#define TX_VREF_SPAN		100	/* the memory's reference is tried this far up and down, in 0.1 % of VDDQ */
#define TX_VREF_STEP		10	/* in these steps */
#define TX_VREF_WINDOW		7	/* passing values in a row whose eye widths are summed */

/*
 * Write the value op to MR14 and MR15, the memory's reference for the data lines of byte 0 and of byte 1, on
 * all ranks. Returns 0, or -1 with a FAIL line if the controller does not send a write.
 *
 * LPDDR4X has one reference for both bytes, MR14; its MR15 is something else (an invert mask for the read
 * calibration pattern) and is left alone. The vendor trainer writes the code to MR15 there as well.
 */
static int tx_vref_write(int ch, uint32_t ctl, unsigned op14, unsigned op15)
{
	if (!ddrctl_mrw(ctl, ALL_RANKS, 14, op14, 0) && (mem_lp4 || !ddrctl_mrw(ctl, ALL_RANKS, 15, op15, 0)))
		return 0;
	print("FAIL tune ch%d: the controller does not send the write of MR14 and MR15 (%x, %x)\n", ch, op14, op15);
	return -1;
}

/*
 * Tuning of one channel after its first training above 1065 MHz. The TRM has none of this; the searches, their
 * order and their limits are the vendor trainer's, and so are the names in the prints. Each candidate setting
 * is judged by the eye that a PRBS run or a read training measures with it:
 *   1. reference of the data receivers: the middle of the range of codes in which every byte's read eye is at
 *      least RX_EYE_MIN steps wide (PRBS read runs);
 *   2. reference of the strobe receivers: the middle of the range around the present code in which read
 *      training passes on every rank;
 *   3. the memory's reference for the data lines: the middle one of the 7 passing values in a row with the
 *      widest write eyes (PRBS write runs); results 1 to 3 are then written;
 *   4. "DQ roc", the receiver offset of every line: the pair of settings with the widest read window;
 *   5. "DQ rds", the receiver duty setting of every line, likewise;
 *   6. "DQS roc", the receiver offset of each strobe: the pair with the widest window on the byte's narrowest
 *      line;
 * then read and write training of each rank with all of it, and PRBS fine tuning.
 * best[], bp[] and bn[] hold, per line (searches 4 and 5) or per byte (6), the widest window so far and the
 * two settings that gave it. A setting whose read training fails is left out: the PHY's window registers
 * say nothing then. The settings of 4 and 6 work without a resync (measured: the window follows the setting
 * at the first training after it), and the vendor trainer makes none there; 5 has one. The fields of the TESTILP5 registers used in 4 to 6 are not in the TRM: ddrphy.h.
 *
 * Returns 0, or -1 with a FAIL line if a search finds nothing, the last training fails or the controller does
 * not send a mode register write.
 */
static int tune_channel(int ch, uint32_t ctl, uint32_t phy)
{
	uint16_t w[2][2];
	unsigned cur, first = 0, last = 0, fails = 0, rx, dqs, lo, hi, tx[2] = { 0, 0 };
	struct { uint16_t v, w[2][2]; } e[2 * TX_VREF_SPAN / TX_VREF_STEP + 1];
	int n = 0, seen = 0, rows = 0;
	uint16_t best[RX_LINES];	/* a width is a difference of two 10-bit codes */
	uint8_t bp[RX_LINES], bn[RX_LINES];

	/* 1. all codes upwards; after a passing code the third failure in a row ends the search */
	cur = rd32(phy + ZQ_CON9) & ZQ_CON9_ZQ_DS0_VREF_MASK;
	for (unsigned c = 0; c < VREF_CODES; c++) {
		rx_vref_set(phy, c);
		prbs_run(ch, ctl, phy, PRBS_MEASURE_RD, w);
		if (w[0][0] >= RX_EYE_MIN && w[0][1] >= RX_EYE_MIN && w[1][0] >= RX_EYE_MIN && w[1][1] >= RX_EYE_MIN) {
			if (!seen)
				first = phy_vref_tab[c];
			last = phy_vref_tab[c]; seen = 1; fails = 0;
		} else if (seen && ++fails == 3) {
			break;
		}
	}
	rx_vref_set(phy, cur);
	if (!seen) {
		print("FAIL tune ch%d: no receiver vref gives an open read eye\n", ch);
		return -1;
	}
	rx = vref_code((first + last) / 2);

	/* 2. from the present code upwards, then downwards, to the first code at which a read training fails */
	cur = (rd32(phy + TESTILP5_DQS0) & TESTILP5_DQS_VREF_MASK) >> TESTILP5_DQS_VREF_SHIFT;
	hi = phy_vref_tab[VREF_CODES - 1]; lo = phy_vref_tab[0];
	for (unsigned c = cur; c < VREF_CODES; c++) {
		rx_dqs_vref_set(phy, c);
		if (rd_retrain(ctl, phy, 1) || rd_retrain(ctl, phy, 2)) {
			hi = phy_vref_tab[c ? c - 1 : 0];
			break;
		}
	}
	for (int c = cur; c >= 0; c--) {
		rx_dqs_vref_set(phy, c);
		if (rd_retrain(ctl, phy, 1) || rd_retrain(ctl, phy, 2)) {
			lo = phy_vref_tab[c < VREF_CODES - 1 ? c + 1 : VREF_CODES - 1];
			break;
		}
	}
	rx_dqs_vref_set(phy, cur);
	rd_retrain(ctl, phy, 1); rd_retrain(ctl, phy, 2);
	if (lo > hi) {
		/* read training failed at the code in use, in both directions: there is no range, the code stays */
		print("tune ch%d: WARNING read training fails at the strobe receiver reference in use, which is kept\n", ch);
		dqs = cur;
	} else {
		dqs = vref_code((lo + hi) / 2);
	}

	/* 3. 10 % of VDDQ up and down from the value of the point, in steps of 1 %, from the top */
	cur = MR14_TO_VREF(PT_MR14);
	for (int v = cur + TX_VREF_SPAN; v >= (int)cur - TX_VREF_SPAN; v -= TX_VREF_STEP) {
		if (v < TX_VREF_MIN || v > TX_VREF_MAX)
			continue;
		if (tx_vref_write(ch, ctl, VREF_TO_MR14(v), VREF_TO_MR14(v)))
			return -1;
		prbs_run(ch, ctl, phy, PRBS_MEASURE_WR, w);
		if (w[0][0] && w[0][1] && w[1][0] && w[1][1]) {
			e[n].v = v;
			for (int i = 0; i < 4; i++)
				e[n].w[i / 2][i % 2] = w[i / 2][i % 2];
			n++;
		}
	}
	if (tx_vref_write(ch, ctl, PT_MR14, PT_MR15))
		return -1;
	if (n < TX_VREF_WINDOW) {
		print("FAIL tune ch%d: write eye too small, %d tx vref values pass\n", ch, n);
		return -1;
	}
	/*
	 * Per rank: the first 7 passing values in a row with the largest sum of eye widths; the middle one of them.
	 * e[] holds the passing values only, from the top: seven of its entries are in a row when the first and
	 * the last are six steps apart.
	 */
	for (int r = 0; r < 2; r++) {
		unsigned bsum = 0;

		for (int i = 0; i + TX_VREF_WINDOW <= n; i++) {
			unsigned sum = 0;

			if (e[i].v - e[i + TX_VREF_WINDOW - 1].v != (TX_VREF_WINDOW - 1) * TX_VREF_STEP)
				continue;
			rows++;
			for (int k = 0; k < TX_VREF_WINDOW; k++)
				sum += e[i + k].w[r][0] + e[i + k].w[r][1];
			if (sum > bsum) {
				bsum = sum; tx[r] = e[i + TX_VREF_WINDOW / 2].v;
			}
		}
	}
	if (!rows) {
		print("FAIL tune ch%d: write eye too small, of %d passing tx vref values no %d are in a row\n", ch, n,
		      TX_VREF_WINDOW);
		return -1;
	}
	print("CH%d RX Vref:%u.%u%%, RX DQS Vref:%u.%u%%, TX Vref:%u.%u%%,%u.%u%%\n", ch, phy_vref_tab[rx] / 10,
	      phy_vref_tab[rx] % 10, phy_vref_tab[dqs] / 10, phy_vref_tab[dqs] % 10, tx[0] / 10, tx[0] % 10, tx[1] / 10, tx[1] % 10);
	rx_vref_set(phy, rx);
	rx_dqs_vref_set(phy, dqs);
	/* both ranks get the value of rank 0, as in the vendor trainer; that of rank 1 is only printed */
	if (tx_vref_write(ch, ctl, VREF_TO_MR14(tx[0]), VREF_TO_MR14(tx[0])))
		return -1;
	/*
	 * LPDDR4X: the new MR14 also goes to the controller's copy, INITMR3 [15:0], as in the vendor trainer. (The
	 * controller wrote the memory's mode registers from these copies in its init.)
	 */
	if (mem_lp4) {
		if (window_open(ch, ctl, "MR14 in INITMR3"))
			return -1;
		wr32(ctl + INITMR3, (rd32(ctl + INITMR3) & ~INITMR3_MR14_MASK) | VREF_TO_MR14(tx[0]));
		if (window_close(ch, ctl, "MR14 in INITMR3"))
			return -1;
	}

	/* 4. "DQ roc": all 8 x 8 pairs on all lines at once, a read training of rank 0 for each */
	for (int i = 0; i < RX_LINES; i++) {
		wr32(phy + TESTILP5_DQ(i), rd32(phy + TESTILP5_DQ(i)) | TESTILP5_DQ_OFFSET_EN);
		best[i] = 0; bp[i] = 0; bn[i] = 0;
	}
	for (unsigned p = 0; p < 8; p++)
		for (unsigned q = 0; q < 8; q++) {
			for (int i = 0; i < RX_LINES; i++)
				wr32(phy + TESTILP5_DQ(i), (rd32(phy + TESTILP5_DQ(i)) & ~TESTILP5_DQ_OFFSET_MASK) |
				     p << TESTILP5_DQ_OFFSET_P_SHIFT | q << TESTILP5_DQ_OFFSET_N_SHIFT);
			if (rd_retrain(ctl, phy, 1))
				continue;
			for (int i = 0; i < RX_LINES; i++) {
				unsigned x = rd_width(phy, i);

				if (x > best[i]) {
					best[i] = x; bp[i] = p; bn[i] = q;
				}
			}
		}
	print("DQ roc:");
	for (int i = 0; i < RX_LINES; i++) {
		wr32(phy + TESTILP5_DQ(i), (rd32(phy + TESTILP5_DQ(i)) & ~TESTILP5_DQ_OFFSET_MASK) |
		     bp[i] << TESTILP5_DQ_OFFSET_P_SHIFT | bn[i] << TESTILP5_DQ_OFFSET_N_SHIFT);
		print(" p%u n%u,", bp[i], bn[i]);
	}
	print("\n");

	/* 5. "DQ rds": 15 settings, one of the two fields at 0 and the other from 0 to 7 */
	for (int i = 0; i < RX_LINES; i++) {
		best[i] = 0; bp[i] = 0; bn[i] = 0;
	}
	for (int k = 0; k < 15; k++) {
		unsigned a = k < 8 ? 0 : k - 7, b = k < 8 ? k : 0;

		for (int i = 0; i < RX_LINES; i++)
			wr32(phy + TESTILP5_DQ(i), (rd32(phy + TESTILP5_DQ(i)) & ~TESTILP5_DQ_DUTY_MASK) | TESTILP5_DQ_DUTY_EN |
			     a << TESTILP5_DQ_DUTY_P_SHIFT | b << TESTILP5_DQ_DUTY_N_SHIFT);
		resync(phy);
		if (rd_retrain(ctl, phy, 1))
			continue;
		for (int i = 0; i < RX_LINES; i++) {
			unsigned x = rd_width(phy, i);

			if (x > best[i]) {
				best[i] = x; bp[i] = a; bn[i] = b;
			}
		}
	}
	print("DQ rds:");
	for (int i = 0; i < RX_LINES; i++) {
		wr32(phy + TESTILP5_DQ(i), (rd32(phy + TESTILP5_DQ(i)) & ~TESTILP5_DQ_DUTY_MASK) | TESTILP5_DQ_DUTY_EN |
		     bp[i] << TESTILP5_DQ_DUTY_P_SHIFT | bn[i] << TESTILP5_DQ_DUTY_N_SHIFT);
		print(" %s%u", bp[i] ? "h" : "l", bp[i] + bn[i]);
	}
	print("\n");
	resync(phy);

	/*
	 * 6. "DQS roc": all 4 x 4 pairs on both strobes at once, a read training of rank 0 for each. First bit 3 of
	 * the receiver test mode of both strobes is set, as the vendor trainer does; the TRM does not say what it is.
	 */
	wr32(phy + TESTIRCV_CON0, rd32(phy + TESTIRCV_CON0) |
	     (TESTIRCV_CON0_DQS0_TESTIRCV_BIT3 | TESTIRCV_CON0_DQS1_TESTIRCV_BIT3));
	best[0] = best[1] = 0; bp[0] = bp[1] = bn[0] = bn[1] = 0;
	for (unsigned p = 0; p < 4; p++)
		for (unsigned q = 0; q < 4; q++) {
			for (int b = 0; b < 2; b++)
				wr32(phy + TESTILP5_DQS(b), (rd32(phy + TESTILP5_DQS(b)) & ~TESTILP5_DQS_OFFSET_MASK) |
				     p << TESTILP5_DQS_OFFSET_P_SHIFT | q << TESTILP5_DQS_OFFSET_N_SHIFT);
			if (rd_retrain(ctl, phy, 1))
				continue;
			for (int b = 0; b < 2; b++) {
				unsigned mn = rd_width(phy, 16 + b);

				for (int j = 0; j < 8; j++)
					if (rd_width(phy, 8 * b + j) < mn)
						mn = rd_width(phy, 8 * b + j);
				if (mn > best[b]) {
					best[b] = mn; bp[b] = p; bn[b] = q;
				}
			}
		}
	for (int b = 0; b < 2; b++)
		wr32(phy + TESTILP5_DQS(b), (rd32(phy + TESTILP5_DQS(b)) & ~TESTILP5_DQS_OFFSET_MASK) |
		     bp[b] << TESTILP5_DQS_OFFSET_P_SHIFT | bn[b] << TESTILP5_DQS_OFFSET_N_SHIFT);
	print("DQS roc: p%u, n%u, p%u, n%u\n", bp[0], bn[0], bp[1], bn[1]);

	/*
	 * Train again with these settings, rank by rank, then the fine tuning. The loop counts rank masks: with
	 * two ranks at most, the mask of a rank is its number plus 1.
	 */
	for (unsigned mask = 1; mask <= nranks; mask++) {
		int bad;

		train_entry(ctl, phy);
		bad = rd_train(phy, mask) | wr_train_high(ch, phy, mask);
		train_exit(ctl, phy);
		if (bad) {
			print("FAIL tune ch%d: training of rank %u after tuning\n", ch, mask - 1);
			return -1;
		}
	}
	return prbs_run(ch, ctl, phy, PRBS_APPLY, 0);
}

/* ---- 4. Print of the training results ---- */

/*
 * One value of the result table: row 0 the left edge, 1 the middle, 2 the right edge, 3 the width of a window.
 * Values of one digit get a space in front, as in the vendor trainer's print, which keeps the columns in line.
 */
static void print_edge(uint32_t left, uint32_t right, int row)
{
	uint32_t v = row == 0 ? left : row == 1 ? (left + right) / 2 : row == 2 ? right : right - left;

	print(v < 16 ? " 0x%x " : "0x%x ", v);
}

/* The tenth word of a write result block, counted from the register of DQ0 (ddrphy.h, "LINE9"). */
#define WR_LINE9_OFFSET		(WR_DESKEWC_CS0_LINE9 - WR_DESKEWC_CS0_CON(0))

/*
 * Print the training results that the PHY holds for channel ch, in the layout of the vendor trainer's result
 * print, so that captures of both can be compared line by line (tools/margins.py). For every rank: the read
 * strobe codes, the read window of DQ0..7 and DM of each byte, the write cycle codes and the write window of
 * the ten words of each byte. The PHY keeps centre and left edge; the right edge is taken as centre plus
 * (centre minus left).
 *
 * The first lines give the lock value of the DLL and the fine step in fs that follows from it: the WCK period
 * divided by the lock value, and by 2 in the DLL's low speed mode. DVFS_CON.dvfs_mode is 0 in every point
 * tools/gen_point.py makes, so `set` is 0 here; the other branch reads the mode bit of a DVFS set, as the
 * vendor trainer's print does.
 */
static void print_results(int ch, uint32_t phy)
{
	static const char *const rows[4] = { "min  ", "mid  ", "max  ", "range" };
	uint32_t lock = rd32(phy + MDLL_CON1) & MDLL_CON1_CTRL_LOCK_VALUE_MASK;
	uint32_t set = rd32(phy + DVFS_CON) >> DVFS_CON_DVFS_MODE_SHIFT;
	uint32_t half = set ? !!(rd32(phy + DVFS0_CON1 + 4 * (set - 1)) & DVFSn_CON1_HALF) :
			      rd32(phy + MDLL_CON0) & MDLL_CON0_CTRL_HALF;

	print("print_train_result-489: ch=%d\n", ch);
	print("DLL_LOCK_VAL:0x%x, tFS:%dfs, dll half %s\n", lock, lock ? 1000000000u / PT_FREQ / lock / (half + 1) : 0, half ? "on" : "off");
	print("RD Training result:\n");
	for (int r = 0; r < (int)nranks; r++) {
		/* centre and left edge of DQ0, and the distance from one line's register to the next */
		uint32_t c0 = r ? RD_DESKEW_CENTER_CS1_CON(0) : RD_DESKEW_CENTER_CS0_CON(0);
		uint32_t l0 = r ? RD_DESKEW_LEFT_CS1_CON(0) : RD_DESKEW_LEFT_CS0_CON(0), st = r ? 4 : 12;
		uint32_t q = rd32(phy + RD_DQS_VWMC_CS0_CON0 + (RD_DQS_VWMC_CS1_CON0 - RD_DQS_VWMC_CS0_CON0) * r);

		print("cs:%d\n", r);
		print("DQS0:0x%x, DQS1:0x%x\n", q & RD_DQS_CODE_MASK, q >> 16 & RD_DQS_CODE_MASK);
		for (int row = 0; row < 4; row++) {
			print("%s:", rows[row]);
			for (int sh = 0; sh < 32; sh += 16) {
				/* DQ0..7, then DM, whose register is the one before DQ0's */
				for (uint32_t i = 0; i < 9; i++) {
					uint32_t c = rd32(phy + (i < 8 ? c0 + st * i : c0 - 4)) >> sh & DESKEW_CODE_MASK;
					uint32_t l = rd32(phy + (i < 8 ? l0 + st * i : l0 - 4)) >> sh & DESKEW_CODE_MASK;

					print_edge(l, 2 * c - l, row);
				}
				print(", ");
			}
			print("\n");
		}
	}
	print("WR Training result:\n");
	for (int r = 0; r < (int)nranks; r++) {
		uint32_t c0 = r ? WR_DESKEWC_CS1_CON(0) : WR_DESKEWC_CS0_CON(0);
		uint32_t l0 = r ? WR_DESKEWL_CS1_CON(0) : WR_DESKEWL_CS0_CON(0);

		print("cs:%d\n", r);
		print("cycle:");
		for (int b = 0; b < 2; b++) {
			/* ten 3-bit fields: whole periods in the upper two bits, a half period in the lowest */
			uint32_t v = rd32(phy + (r ? WR_BYTE0_CYC_CS1_CODE : WR_BYTE0_CYC_CS0_CODE) + 4 * b);

			for (int sh = 0; sh < 30; sh += 3)
				print("%d.%d ", v >> (sh + 1) & 3, (v >> sh & 1) * 5);
			print(", ");
		}
		print("\n");
		for (int row = 0; row < 4; row++) {
			print("%s:", rows[row]);
			for (int sh = 0; sh < 32; sh += 16) {
				/* DQ0..7 and DM, 12 apart, then the tenth word */
				for (uint32_t i = 0; i < 10; i++) {
					uint32_t o = i < 9 ? 12 * i : WR_LINE9_OFFSET;
					uint32_t c = rd32(phy + c0 + o) >> sh & DESKEW_CODE_MASK;
					uint32_t l = rd32(phy + l0 + o) >> sh & DESKEW_CODE_MASK;

					print_edge(l, 2 * c - l, row);
				}
				print(", ");
			}
			print("\n");
		}
	}
}

/* ---- 5. Walking-bit test ---- */

/*
 * 16 words at m with a walking 1, then with a walking 0: the check the vendor trainer makes after its training.
 * Prints the first four wrong words. Returns the number of wrong words.
 */
static int walk_test(int ch, volatile uint32_t *m)
{
	int bad = 0;

	for (int pass = 0; pass < 2; pass++) {
		for (int i = 0; i < 16; i++)
			m[i] = pass ? ~(1u << i) : 1u << i;
		for (int i = 0; i < 16; i++) {
			uint32_t want = pass ? ~(1u << i) : 1u << i, got = m[i];

			if (got != want) {
				if (bad < 4)
					print("mem ch%d: word %d wrote %08x read %08x\n", ch, i, want, got);
				bad++;
			}
		}
	}
	return bad;
}

/* ---- 6. Memory geometry and detection ---- */

/*
 * Bytes of rank r of a channel: 2 bytes wide (16 data lines), times 2 to the number of column, bank and row
 * address bits; 3/4 of that for the densities in between. 0 for a rank or channel that is not fitted.
 */
static uint64_t rank_bytes(const struct lp5_geom *g, int r)
{
	uint64_t n;

	if (!g->present || r >= g->ranks)
		return 0;
	n = 1ull << (1 + g->col + g->bk + g->row[r]);
	return g->row_3_4 ? n / 4 * 3 : n;
}

/* Bytes of all ranks of both channels. */
static uint64_t total_bytes(void)
{
	return rank_bytes(&geom[0], 0) + rank_bytes(&geom[0], 1) + rank_bytes(&geom[1], 0) + rank_bytes(&geom[1], 1);
}

/*
 * Mode register 8 (JESD209-5): OP[1:0] type, OP[5:2] density of a die, OP[7:6] its width.
 * Density codes 0 to 8: 2, 3, 4, 6, 8, 12, 16, 24, 32 Gbit. The odd codes are the 3/4 sizes, which have the row
 * bits of the next full size. 2 Gbit has 13 row bits here, and every doubling one more.
 */
#define MR8_DENSITY(v)		((v) >> 2 & 0xf)
#define MR8_DENSITY_MAX		8		/* 32 Gbit; the codes above are reserved */
/*
 * LPDDR4 (JESD209-4) has the same fields. Its density codes 0 to 6 are 2, 3, 4, 6, 8, 12 and 16 Gbit for one
 * channel of a die, there are 8 banks, and 2 Gbit has 14 row bits.
 */
#define LP4_MR8_DENSITY_MAX	6
#define MR8_IO_WIDTH(v)		((v) >> 6 & 3)
#define MR8_IO_WIDTH_BYTE	1		/* a die with 8 data lines ("byte mode"); 0 = 16 data lines */
#define MR0_BYTE_MODE_LATENCY	2		/* MR0 OP[1]: the die can work with the latencies of byte mode */

/*
 * Mode register mr of rank r for lp5_detect(): its value, or -1 after a FAIL line if the read times out.
 */
static int detect_mrr(int ch, uint32_t ctl, int r, unsigned mr)
{
	int64_t v = mrr(ctl, 1u << r, mr);

	if (v < 0) {
		print("FAIL detect ch%d: the read of MR%u of rank %d timed out\n", ch, mr, r);
		return -1;
	}
	return v & 0xff;
}

/*
 * Read which memory is fitted, after the detection pass of the init. For each channel: find a read delay that
 * works (rd_sweep(), by reads of MR12), then read MR8 of rank 0, decide whether a second rank answers, and
 * work out the geometry. Fills geom[]: present, ranks, mr8, row, col, bk, dbw, row_3_4.
 *
 * A second rank counts as fitted if it answers like rank 0 on three registers: MR12 and MR14, which lp5_init()
 * wrote alike on both ranks, and MR5, the manufacturer's number. Two byte-mode dies make up a rank of 16 data
 * lines, which is one more row bit in terms of this geometry.
 *
 * PWRCTL is cleared for the reads and restored after them; after a FAIL line it stays cleared. Returns 0;
 * DETECT_NO_ANSWER, without a line, if channel 0 has no LPDDR5 memory; or -1 after a FAIL line: a read of MR8
 * or MR0 times out, MR8 has a reserved density code, or a 16-bit rank cannot share the latencies of a
 * byte-mode rank next to it.
 */
int lp5_detect(void)
{
	static const uint32_t ctls[2] = { DDRCTL0_BASE, DDRCTL1_BASE }, phys[2] = { DDRPHY0_BASE, DDRPHY1_BASE };

	for (int ch = 0; ch < 2; ch++) {
		struct lp5_geom *g = &geom[ch];
		uint32_t ctl = ctls[ch], pwrctl;
		int two = 1, bm[2] = { 0, 0 }, t, v;

		train_entry(ctl, phys[ch]);
		t = rd_sweep(ch, ctl, phys[ch]);
		train_exit(ctl, phys[ch]);
		if (t == SWEEP_CTL_FAIL)
			return -1;
		if (t < 0) {
			if (ch == 0)
				return DETECT_NO_ANSWER;	/* no LPDDR5: trainer_main() tries LPDDR4X */
			print("detect ch%d: no answer, channel not used\n", ch);
			g->present = 0;
			continue;
		}
		pwrctl = rd32(ctl + PWRCTL);
		wr32(ctl + PWRCTL, 0);
		if ((v = detect_mrr(ch, ctl, 0, 8)) < 0)
			return -1;
		g->mr8[0] = v;
		for (int i = 0; i < 3 && two; i++) {
			static const uint8_t reg[3] = { 12, 5, 14 };
			int64_t b;

			/* rank 0 has answered above: a read of it that times out is a failure, not a missing rank */
			if ((v = detect_mrr(ch, ctl, 0, reg[i])) < 0)
				return -1;
			b = mrr(ctl, 2, reg[i]);
			if (b < 0 || ((v ^ b) & 0xff))
				two = 0;
		}
#ifdef FORCE_RANKS		/* test aid: FORCE_RANKS=1 uses only rank 0 of two fitted ranks */
		if (FORCE_RANKS == 1)
			two = 0;
#endif
		g->ranks = two ? 2 : 1;
		g->mr8[1] = 0;
		if (two) {
			if ((v = detect_mrr(ch, ctl, 1, 8)) < 0)
				return -1;
			g->mr8[1] = v;
		}
		for (int r = 0; r < g->ranks; r++)
			if (MR8_DENSITY(g->mr8[r]) > (mem_lp4 ? LP4_MR8_DENSITY_MAX : MR8_DENSITY_MAX)) {
				print("FAIL detect ch%d: MR8 of rank %d is %x, a reserved density code\n", ch, r, g->mr8[r]);
				return -1;
			}
		/*
		 * A 3/4-size density has an odd code. The controller has one setting for it
		 * (ADDRMAP12.nonbinary_device_density) and the hand-over word one bit per channel, so both
		 * ranks of a channel must be of the same kind.
		 */
		if (two && ((MR8_DENSITY(g->mr8[0]) ^ MR8_DENSITY(g->mr8[1])) & 1)) {
			print("FAIL detect ch%d: MR8 %x %x: one rank has a 3/4-size density and the other has not, which is not supported\n",
			      ch, g->mr8[0], g->mr8[1]);
			return -1;
		}
		g->col = 10; g->bk = mem_lp4 ? 3 : 4; g->dbw = 1;
		g->row_3_4 = MR8_DENSITY(g->mr8[0]) & 1;
		for (int r = 0; r < 2; r++) {
			g->row[r] = r < g->ranks ? (MR8_DENSITY(g->mr8[r]) + 1) / 2 + (mem_lp4 ? 14 : 13) : 0;
			bm[r] = r < g->ranks && MR8_IO_WIDTH(g->mr8[r]) == MR8_IO_WIDTH_BYTE;
		}
		if (mem_lp4 && two && bm[0] != bm[1]) {
			print("FAIL detect ch%d: LPDDR4X ranks of different die width (MR8 %x %x) are not supported\n",
			      ch, g->mr8[0], g->mr8[1]);
			return -1;
		}
		/* LPDDR5: a 16-bit rank next to a byte-mode rank must accept byte-mode latencies */
		for (int r = 0; r < g->ranks; r++)
			if (!mem_lp4 && !bm[r] && bm[!r] && two) {
				if ((v = detect_mrr(ch, ctl, r, 0)) < 0)
					return -1;
				if (!(v & MR0_BYTE_MODE_LATENCY)) {
					print("FAIL detect ch%d: rank %d is 16-bit, rank %d byte mode, and rank %d cannot use byte-mode latencies\n",
					      ch, r, !r, r);
					return -1;
				}
				print("detect ch%d: rank %d (16-bit) uses byte-mode latencies\n", ch, r);
			}
		for (int r = 0; r < g->ranks; r++)
			if (bm[r]) {
				g->dbw = 0;
				g->row[r]++;
			}
		wr32(ctl + PWRCTL, pwrctl);
		print("detect ch%d: %d rank%s, MR8 %x %x, rows %d %d, %s dies%s, %lu MB\n", ch, g->ranks, g->ranks > 1 ? "s" : "",
		      g->mr8[0], g->mr8[1], g->row[0], g->row[1], g->dbw ? "16-bit" : "8-bit (byte mode)",
		      g->row_3_4 ? ", 3/4 density" : "", (rank_bytes(g, 0) + rank_bytes(g, 1)) >> 20);
	}
	/* one operating point serves both channels, and it is made for one die width */
	if (geom[1].present && geom[1].dbw != geom[0].dbw) {
		print("FAIL detect: the channels differ in die width, which is not supported\n");
		return -1;
	}
	return 0;
}

/* ---- 7. Refresh timing by memory size, and the hand-over ---- */

/*
 * Refresh timing by the size of the dies. The tables of the operating point are computed for the largest
 * class; this replaces three values by those of the fitted memory. From the refresh table of JESD209-5, by
 * density of a die, in ns:
 *                     up to 2 Gbit   3, 4 Gbit   6, 8 Gbit   12, 16 Gbit   24, 32 Gbit
 *   tRFCab (ab)           130           180         210          280           380      all-bank refresh
 *   tRFCpb (pb)            60            90         120          140           190      per-bank refresh
 *   tPBR2PBR (p2p)         60            90          90           90            90      one bank to the next
 * The density of a die is the density field of MR8, in a 16-bit rank and in a byte-mode rank alike: code 0 is
 * 2 Gbit, 1 and 2 are 3 and 4 Gbit, and so on up to 7 and 8, so (code + 1) / 2 is the column of the table.
 * Each rank is looked at by itself and the longest times are taken: two ranks of a channel may differ in
 * density and in die width. ck is the CK frequency in MHz, so ns times ck / 1000, rounded up, is a number of CK
 * periods.
 *
 * Written: RFSHSET1TMG1.t_rfc_min = tRFCpb with per-bank refresh (RFSHMOD0), else tRFCab;
 * DRAMSET1TMG14.t_xsr = tRFCab + 7.5 ns, at least 2 periods; RFSHSET1TMG2.t_pbr2pbr. t_xsr is quasi-dynamic,
 * group 2 or 4 (ddrctl.h): the programming window alone is used, there is no traffic yet.
 *
 * The two refresh registers are dynamic, refresh related: the controller goes on with the values it took over
 * at the end of its reset until RFSHCTL0.refresh_update_level changes (TRM DDRCTL_RFSHCTL0). So one toggle
 * follows the writes. The vendor trainer writes the same three registers in one programming window and has no
 * toggle of its own for them: the bit changes in its next training step, when automatic refresh is switched
 * off, and after its change of the timing set. No training follows this function.
 *
 * Returns 0, or -1 with a FAIL line if the controller does not acknowledge the end of the window.
 */
static int set_refresh(int ch, uint32_t ctl, const struct lp5_geom *g)
{
	static const struct rfc { uint16_t ab, pb, p2p; } tab5[MR8_DENSITY_MAX / 2 + 1] = {
		{ 130, 60, 60 }, { 180, 90, 90 }, { 210, 120, 90 }, { 280, 140, 90 }, { 380, 190, 90 },
	}, tab4[LP4_MR8_DENSITY_MAX / 2 + 1] = {
		/* JESD209-4, by density of one channel of a die: 2 Gbit, 3 and 4, 6 and 8, 12 and 16 */
		{ 130, 60, 60 }, { 180, 90, 90 }, { 280, 140, 90 }, { 380, 190, 90 },
	};
	const struct rfc *tab = mem_lp4 ? tab4 : tab5;
	uint32_t cls = 0, ck = PT_FREQ / PT_CKR, ab, pb, p2p, rfc, xsr;

	/* lp5_detect() has refused the density codes above MR8_DENSITY_MAX */
	for (int r = 0; r < g->ranks; r++)
		if ((MR8_DENSITY(g->mr8[r]) + 1u) / 2 > cls)
			cls = (MR8_DENSITY(g->mr8[r]) + 1u) / 2;
	ab = tab[cls].ab; pb = tab[cls].pb; p2p = tab[cls].p2p;
	rfc = ((rd32(ctl + RFSHMOD0) & RFSHMOD0_PER_BANK_REFRESH ? pb : ab) * ck + 999) / 1000;
	xsr = ((ab + 7) * ck + ck / 2 + 999) / 1000;
	if (xsr < 2)
		xsr = 2;
	if (window_open(ch, ctl, "refresh timing"))
		return -1;
	wr32(ctl + RFSHSET1TMG1, (rd32(ctl + RFSHSET1TMG1) & ~RFSHSET1TMG1_T_RFC_MIN_MASK) | rfc);
	wr32(ctl + DRAMSET1TMG14, (rd32(ctl + DRAMSET1TMG14) & ~DRAMSET1TMG14_T_XSR_MASK) | xsr);
	wr32(ctl + RFSHSET1TMG2, (rd32(ctl + RFSHSET1TMG2) & ~RFSHSET1TMG2_T_PBR2PBR_MASK) |
	     ((p2p * ck + 999) / 1000) << RFSHSET1TMG2_T_PBR2PBR_SHIFT);
	if (window_close(ch, ctl, "refresh timing"))
		return -1;
	wr32(ctl + RFSHCTL0, rd32(ctl + RFSHCTL0) ^ RFSHCTL0_REFRESH_UPDATE_LEVEL);	/* one toggle applies them */
	return 0;
}

/*
 * The address decoding in SYS_SGRF (soc.h), as the vendor trainer leaves it. The TRM does not describe these
 * registers; all values are from the vendor trainer's writes and its configuration for the 8 GB board.
 */
#define STRIDE_TYPE		3	/* kind of interleaving of two equal channels */
#define MAP_MODE_STRIDE		0x1f8	/* SYS_SGRF_DDR_MAP_MODE: two channels interleaved */
#define MAP_MODE_2CH		0x88	/* two channels, one after the other */
#define MAP_MODE_1CH		0x48	/* one channel */
#define MAP_PLAIN		2	/* map word 0 without interleaving */
#define MAP_INTERLEAVED		3	/* low bits of map word 0 with interleaving */

/* Rockchip's numbers for the memory types. */
#define DDR_TYPE_LPDDR4X	8u
#define DDR_TYPE_LPDDR5		9u

/*
 * The description of the memory for the next stages in PMU1_GRF_OS_REG2 and OS_REG3, Rockchip's "sys_reg"
 * layout in its version 3. U-Boot, TF-A and Linux read it. The TRM only calls these registers for the operating
 * system. The positions are those of U-Boot's arch/arm/include/asm/arch-rockchip/sdram_common.h (listed in
 * research/prior-art.md); for the 8 GB board the values written here are the vendor trainer's.
 * ch is the channel, 0 or 1.
 */
#define SYS_REG2_DDRTYPE_SHIFT		13		/* [15:13] the low three bits of the memory type */
#define SYS_REG2_NUM_CH_SHIFT		12		/* number of channels - 1 */
#define SYS_REG2_ROW_3_4_SHIFT(ch)	(30 + (ch))	/* 3/4 density */
#define SYS_REG2_CHINFO_SHIFT(ch)	(28 + (ch))	/* the channel is fitted */
/* The other fields of OS_REG2 come once per channel, in the 16 bits from SYS_REG2_CH_SHIFT(ch) up. */
#define SYS_REG2_CH_SHIFT(ch)		(16 * (ch))
#define SYS_REG2_CH_RANK_SHIFT		11		/* ranks - 1 */
#define SYS_REG2_CH_COL_SHIFT		9		/* [10:9] column address bits - 9 */
#define SYS_REG2_CH_BK_SHIFT		8		/* bank field: 0 for 8 banks (LPDDR4), else 1 */
#define SYS_REG2_CH_CS0_ROW_SHIFT	6		/* [7:6] row bits of rank 0 - 13, low two bits */
#define SYS_REG2_CH_CS1_ROW_SHIFT	4		/* [5:4] the same for rank 1 */
#define SYS_REG2_CH_BW_SHIFT		2		/* [3:2] 2 >> bw; bw 1 = 16 data lines */
#define SYS_REG2_CH_DBW_SHIFT		0		/* [1:0] 2 >> dbw; dbw of struct lp5_geom */
#define SYS_REG3_VERSION_SHIFT		28		/* [31:28] version of the layout */
#define SYS_REG3_DDRTYPE_HIGH_SHIFT	12		/* [13:12] the bits of the memory type above the low three */
#define SYS_REG3_CS0_ROW_HIGH_SHIFT(ch)	(5 + 2 * (ch))	/* third bit of the row field of rank 0 */
#define SYS_REG3_CS1_ROW_HIGH_SHIFT(ch)	(4 + 2 * (ch))	/* third bit of the row field of rank 1 */
#define SYS_REG3_CS1_COL_SHIFT(ch)	(2 * (ch))	/* [1:0], [3:2] column address bits of rank 1 - 9 */

/* PMU1_GRF_OS_REG6, as the vendor trainer writes it: bit 0 = WCK to CK ratio 4:1, bit 1 = 16-bank mode. */
#define OS_REG6_16BANK_SHIFT		1

/*
 * PMU0_GRF_OS_REG18, a short form of the same that the vendor trainer leaves for its own resume path; its
 * OS_REG19 has MR8 of rank 0, one byte per channel. Positions from the vendor trainer's writes.
 */
#define RESUME_TYPE_SHIFT		27		/* [31:27] memory type */
#define RESUME_DBW_SHIFT(ch)		(12 + (ch))	/* dbw of struct lp5_geom */
#define RESUME_CS1_ROW_MORE_SHIFT(ch)	(8 + (ch))	/* rank 1 has one row bit more than rank 0 */
#define RESUME_CS0_ROW_MORE_SHIFT(ch)	(4 + (ch))	/* rank 0 has one row bit more than rank 1 */
#define RESUME_RANKS_SHIFT(ch)		(ch)		/* ranks - 1 */
#define RESUME_NO_CHANNEL		0xffff8000u	/* ORed in for a channel that is not fitted; untested */

/*
 * Hand-over to the next boot stage, from the detected geometry: the address decoding of the two channels, and
 * the description of the memory in the OS registers. Returns 0, or -1 if the decoding does not take the update.
 *
 * Address decoding. Two channels with the same address-map layout (ddr_config, set by lp5_init()) and the same
 * rows are interleaved ("stride"): all memory then appears from DRAM_BASE. Otherwise channel 0 starts at
 * DRAM_BASE and channel 1 at DRAM_CH1_BASE, which is the map lp5_init() sets first; that case is untested.
 * lp5_init() produces the layouts 2 and 6 and lp4_init() the layouts 4 and 0; only these four are implemented
 * and tested. The mask, the shift and the cases for other numbers are never reached; they are not a complete
 * copy of what the vendor trainer does for its other layouts. hash5[] holds the eight words of the vendor
 * trainer's configuration for LPDDR5, of which the layouts 2 and 6 use three. The first of the five mask
 * words, map[2], is 0 for these layouts; it is printed with the others.
 * Layout 0, LPDDR4X with one rank, was never seen from the vendor trainer (lp4init.c, lp4_ctl_addrmap()): its
 * words are those of layout 4 without the last one, which is how layout 2 differs from layout 6.
 *
 * OS registers: see the definitions above. OS_REG4 and OS_REG5 are written as 0. The 16-bank mode in OS_REG6 is
 * read from the PHY of channel 0 (CAL_CON0.LP5_16bank_mode); Linux reads this register for LPDDR5
 * (research/prior-art.md).
 */
static int handover(void)
{
	static const uint32_t hash5[8] = { 0, 0, 0x800, 0x2000, 0x44000, 0x88000, 0, 0 };
	/* LPDDR4X: words 3 to 6 from the map the vendor trainer leaves for layout 4; the others are not known */
	static const uint32_t hash4[8] = { 0, 0, 0, 0x800, 0x1000, 0x2000, 0x400000, 0 };
	const uint32_t *hash = mem_lp4 ? hash4 : hash5, type = mem_lp4 ? DDR_TYPE_LPDDR4X : DDR_TYPE_LPDDR5;
	const struct lp5_geom *g0 = &geom[0], *g1 = &geom[1];
	uint32_t c = g0->ddrconfig, stride = STRIDE_TYPE, map[7] = { 0 }, mask, s, r2 = 0, r3 = 3u << SYS_REG3_VERSION_SHIFT;
	uint32_t w, m = 0;
	int nch = 1 + g1->present;

	w = type << RESUME_TYPE_SHIFT;
	/* interleaved only when both channels have the same layout and every rank the same size */
	if (!g1->present || g1->ddrconfig != c || g1->row[0] != g0->row[0] || g1->row[1] != g0->row[1] ||
	    g1->row_3_4 != g0->row_3_4 || rank_bytes(g1, 0) != rank_bytes(g0, 0) || rank_bytes(g1, 1) != rank_bytes(g0, 1))
		stride = 0;
	mask = c == 0 ? 0x0ffffc00 : c > 4 && c != 8 ? 0x1ffff000 : 0x0ffff800;
	/* map[0] goes to SYS_SGRF_DDR_MAP_MODE, map[1] to map[6] are the six map words */
	map[0] = HIWORD(0xfff, stride ? MAP_MODE_STRIDE : nch == 2 ? MAP_MODE_2CH : MAP_MODE_1CH);
	if (!stride) {
		map[1] = MAP_PLAIN;
		print("handover: WARNING channels are not interleaved (stride 0); this layout is untested\n");
	} else {
		map[1] = c << SGRF_MAP_DDRCONFIG_SHIFT | stride << SGRF_MAP_STRIDE_SHIFT | MAP_INTERLEAVED;
		s = c == 2 || c == 6 || c == 8 || c == 9 ? 8 : 7;
		map[3] = (mask & hash[3]) | 1u << s;
		map[4] = (mask & hash[4]) | 2u << s;
		map[5] = (mask & hash[5]) | 4u << s;
		map[6] = c == 0 || c == 2 || c == 8 ? 0 : (mask & hash[6]) | 8u << s;
	}
	if (sgrf_set_map(map))
		return -1;
	print("handover: stride %u, ddr_config %u, masks %x %x %x %x %x\n", stride, c, map[2], map[3], map[4], map[5], map[6]);

	for (int ch = 0; ch < 2; ch++) {
		const struct lp5_geom *g = &geom[ch];
		int sh = SYS_REG2_CH_SHIFT(ch);

		if (!g->present) {
			w |= RESUME_NO_CHANNEL;
			continue;
		}
		/* type and number of channels are the same from both channels */
		r2 |= (type & 7) << SYS_REG2_DDRTYPE_SHIFT | (uint32_t)(nch - 1) << SYS_REG2_NUM_CH_SHIFT |
		      (uint32_t)g->row_3_4 << SYS_REG2_ROW_3_4_SHIFT(ch) | 1u << SYS_REG2_CHINFO_SHIFT(ch);
		r3 |= (type >> 3) << SYS_REG3_DDRTYPE_HIGH_SHIFT;
		r2 |= ch ? (uint32_t)(g->ranks - 1) << (SYS_REG2_CH_RANK_SHIFT + SYS_REG2_CH_SHIFT(1)) :
			   (uint32_t)(g->ranks == 2) << SYS_REG2_CH_RANK_SHIFT;
		r2 |= ((g->col - 9) & 3u) << (SYS_REG2_CH_COL_SHIFT + sh) | (uint32_t)(g->bk != 3) << (SYS_REG2_CH_BK_SHIFT + sh) |
		      (2u >> 1) << (SYS_REG2_CH_BW_SHIFT + sh) | (2u >> g->dbw) << (SYS_REG2_CH_DBW_SHIFT + sh);
		r3 |= ((g->col - 9) & 3u) << SYS_REG3_CS1_COL_SHIFT(ch);
		r2 |= ((g->row[0] - 13) & 3u) << (SYS_REG2_CH_CS0_ROW_SHIFT + sh);
		r3 |= ((g->row[0] - 13) >> 2 & 1u) << SYS_REG3_CS0_ROW_HIGH_SHIFT(ch);
		if (g->row[1]) {
			r2 |= ((g->row[1] - 13) & 3u) << (SYS_REG2_CH_CS1_ROW_SHIFT + sh);
			r3 |= ((g->row[1] - 13) >> 2 & 1u) << SYS_REG3_CS1_ROW_HIGH_SHIFT(ch);
		}
		w |= (uint32_t)(g->ranks - 1) << RESUME_RANKS_SHIFT(ch) | (uint32_t)g->dbw << RESUME_DBW_SHIFT(ch);
		if (g->ranks == 2 && g->row[1] - 1 == g->row[0])
			w |= 1u << RESUME_CS1_ROW_MORE_SHIFT(ch);
		if (g->ranks == 2 && g->row[0] == g->row[1] + 1)
			w |= 1u << RESUME_CS0_ROW_MORE_SHIFT(ch);
		m |= (uint32_t)g->mr8[0] << 8 * ch;
	}
	wr32(PMU1_GRF_OS_REG(2), r2);
	wr32(PMU1_GRF_OS_REG(3), r3);
	wr32(PMU1_GRF_OS_REG(4), 0);
	wr32(PMU1_GRF_OS_REG(5), 0);
	/* LPDDR4X: 0, as the vendor trainer leaves it */
	wr32(PMU1_GRF_OS_REG(6), mem_lp4 ? 0 :
	     (PT_CKR == 4) | !!(rd32(DDRPHY0_BASE + CAL_CON0) & CAL_CON0_LP5_16BANK_MODE) << OS_REG6_16BANK_SHIFT);
	wr32(PMU0_GRF_OS_REG(18), w);
	wr32(PMU0_GRF_OS_REG(19), m);
	print("handover: OS_REG2 %08x, OS_REG3 %08x, %lu MB\n", r2, r3, total_bytes() >> 20);
	return 0;
}

/* ---- 8. Address test and full pattern test ---- */

/* XORed with the address to make the test word: no two words of the memory get the same value. */
#define TEST_PATTERN		0x5a5aa5a5f00f0ff0ull

/*
 * Address-in-address test: write a word made from its own address every step bytes over [base, base + size),
 * then read all of them back. Finds address lines and map errors that put two addresses on one cell. Prints
 * the first six wrong words. Returns the number of wrong words.
 */
static int addr_test(uint64_t base, uint64_t size, uint64_t step)
{
	int bad = 0;

	for (uint64_t a = base; a < base + size; a += step)
		*(volatile uint64_t *)a = a ^ TEST_PATTERN;
	for (uint64_t a = base; a < base + size; a += step) {
		uint64_t got = *(volatile uint64_t *)a, want = a ^ TEST_PATTERN;

		if (got != want) {
			if (bad < 6)
				print("mem: at %lx wrote %lx read %lx\n", a, want, got);
			bad++;
		}
	}
	return bad;
}

#ifdef MEMTEST_FULL
#if MEMTEST_FULL < 1
#error "MEMTEST_FULL is the number of passes of the pattern test: at least 1"
#endif
#ifdef RETENTION
#define RETENTION_BASE		(DRAM_BASE + 0x10000000ul)	/* the second 256 MB of the memory */
#define RETENTION_SIZE		0x10000000ul

/*
 * Retention check: write 256 MB, verify at once, leave the memory alone for RETENTION seconds, verify again.
 * Data that fades during the wait shows in the second count only. Prints the address of every fourth of the
 * first 400 wrong words of a round. Returns the sum of both counts. first is the size of the memory that
 * starts at DRAM_BASE: with less than the test uses, it returns 1 after a FAIL line and writes nothing.
 */
static int retention_test(uint64_t first)
{
	int bad = 0;

	if (first < RETENTION_BASE - DRAM_BASE + RETENTION_SIZE) {
		print("FAIL retention: the check uses the second 256 MB of the memory, and there are %lu MB\n", first >> 20);
		return 1;
	}

	for (uint64_t a = RETENTION_BASE; a < RETENTION_BASE + RETENTION_SIZE; a += 8)
		*(volatile uint64_t *)a = a ^ a << 29 ^ TEST_PATTERN;
	for (int round = 0; round < 2; round++) {
		int n = 0;

		if (round)
			for (int i = 0; i < RETENTION * 1000; i++)
				udelay(1000);
		for (uint64_t a = RETENTION_BASE; a < RETENTION_BASE + RETENTION_SIZE; a += 8)
			if (*(volatile uint64_t *)a != (a ^ a << 29 ^ TEST_PATTERN)) {
				if (n < 400 && n % 4 == 0)
					print("bad %lx\n", a);
				n++;
			}
		print("retention: verify %d: %d wrong words\n", round, n);
		bad += n;
	}
	return bad;
}
#else

/*
 * Full pattern test of the size bytes of memory from base, MEMTEST_FULL passes: every 64-bit word is written
 * with a value made from its address and read back, a gigabyte at a time (less at the end, if the size is
 * not a whole number of gigabytes); odd passes use the inverse. About 5 minutes a pass for 8 GB: the data
 * cache is off. train_and_test() calls it for each piece of the memory map.
 * Returns the number of wrong words.
 */
static int full_test(uint64_t base, uint64_t size)
{
	int bad = 0;

	for (int pass = 0; pass < MEMTEST_FULL; pass++) {
		uint64_t inv = pass & 1 ? ~0ull : 0;

		for (uint64_t from = base, to; from < base + size; from = to) {
			to = base + size - from > 1ul << 30 ? from + (1ul << 30) : base + size;
			for (uint64_t a = from; a < to; a += 8)
				*(volatile uint64_t *)a = (a ^ a << 29 ^ TEST_PATTERN) ^ inv;
			for (uint64_t a = from; a < to; a += 8) {
				uint64_t want = (a ^ a << 29 ^ TEST_PATTERN) ^ inv, got = *(volatile uint64_t *)a;

				if (got != want) {
					if (bad < 8)
						print("memtest: at %lx wrote %lx read %lx\n", a, want, got);
					bad++;
				}
			}
			print("memtest: pass %d, %lx to %lx done, %d wrong words so far\n", pass, from, to, bad);
		}
	}
	return bad;
}
#endif
#endif

/* ---- 9. The sequence ---- */

/* SCHD_TRAIN_CON1.periodic_time: the interval of periodic training in periods of the PHY's 24 MHz clock; 1 s. */
#define PERIODIC_WRTRN_TIME	24000000

#define ADDR_TEST_STEP		0x10000		/* the address test takes one word in every 64 KiB */
#define ADDR_TEST_DENSE		0x100000	/* and, of interleaved memory, every word of the first and last megabyte */

/*
 * Training of the operating point, tests, tuning and hand-over, for the channels that lp5_detect() found.
 * Returns 0, or -1 after a FAIL line or a memory test with wrong words.
 *
 *   1. Per channel, between train_entry() and train_exit(): the read-delay sweep; above 799 MHz read training
 *      of all ranks; write training (the low-frequency kind up to 532 MHz). Then a print of MR5, MR8 and MR4
 *      of each rank. From 1600 MHz: PRBS fine tuning, and the lock value of the DLL at training time made the
 *      reference of the delay tracking.
 *   2. Walking-bit test at the start of each fitted channel; the channels are not interleaved yet.
 *   3. Above 1065 MHz, unless built with NO_TUNE: tune_channel().
 *   4. The result table between the lines "results begin" and "results end" (tools/margins.py reads it), and
 *      per channel the refresh timing for the fitted memory.
 *   5. Above 1065 MHz: periodic write training in the PHY, and the enables of DVFS write training.
 *   6. Hand-over, then the address test over the memory as the next stage sees it.
 *   7. With MEMTEST_FULL: the full pattern test.
 */
int train_and_test(void)
{
	static const uint32_t ctl[2] = { DDRCTL0_BASE, DDRCTL1_BASE }, phy[2] = { DDRPHY0_BASE, DDRPHY1_BASE };
	static volatile uint32_t *const mem[2] = { (volatile uint32_t *)DRAM_BASE, (volatile uint32_t *)DRAM_CH1_BASE };
	int err = 0;

	for (int ch = 0; ch < 2; ch++) {
		if (!geom[ch].present)
			continue;
		int t;

		nranks = geom[ch].ranks;
		train_entry(ctl[ch], phy[ch]);
		t = rd_sweep(ch, ctl[ch], phy[ch]);
		if (t == SWEEP_NO_PASS)
			print("FAIL read ch%d: no read delay works\n", ch);
		if (t < 0) {
			train_exit(ctl[ch], phy[ch]);
			return -1;
		}
		if (PT_FREQ > FREQ_MRR_SWEEP_MAX && rd_train(phy[ch], ALL_RANKS)) {
			print("FAIL read ch%d: read training, fail status %x %x\n", ch,
			      rd32(phy[ch] + CAL_FAIL_STAT0) & CAL_FAIL_STAT0_DQ_MASK, rd32(phy[ch] + CAL_FAIL_STAT1) & CAL_FAIL_STAT1_DM_MASK);
			err = -1;
		}
		if (PT_FREQ <= FREQ_WR_LOW_MAX ? wr_train_low(ch, phy[ch]) : wr_train_high(ch, phy[ch], ALL_RANKS)) {
			print("FAIL wr ch%d: write training, fail status %x %x\n", ch,
			      rd32(phy[ch] + CAL_FAIL_STAT0) & CAL_FAIL_STAT0_DQ_MASK, rd32(phy[ch] + CAL_FAIL_STAT1) & CAL_FAIL_STAT1_DM_MASK);
			err = -1;
		}
		train_exit(ctl[ch], phy[ch]);
		/* the loop counts rank masks: with two ranks at most, the mask of a rank is its number plus 1 */
		for (unsigned mask = 1; mask <= nranks; mask++)
			print("read ch%d rank%u: MR5 %lx, MR8 %lx, MR4 %lx\n", ch, mask - 1, (uint64_t)mrr(ctl[ch], mask, 5),
			      (uint64_t)mrr(ctl[ch], mask, 8), (uint64_t)mrr(ctl[ch], mask, 4));
		if (!err && PT_FREQ >= FREQ_PRBS_MIN) {
			uint32_t lock;

			if (prbs_run(ch, ctl[ch], phy[ch], PRBS_APPLY, 0))
				err = -1;
			/*
			 * The delay tracking compares the lock value of the DLL with the one at training time,
			 * MDLL_CON1.ctrl_lock_value_init. That value is written back as the reference from software
			 * (MDLL_CON2) and taken over with a pulse of lock_value_init_override. The TRM describes the
			 * fields; the step is the vendor trainer's, after its PRBS run.
			 */
			lock = rd32(phy[ch] + MDLL_CON1) >> MDLL_CON1_CTRL_LOCK_VALUE_INIT_SHIFT;
			wr32(phy[ch] + MDLL_CON2, (rd32(phy[ch] + MDLL_CON2) & ~MDLL_CON2_SW_CTRL_LOCK_VALUE_INIT_MASK) | lock);
			wr32(phy[ch] + MDLL_CON1, rd32(phy[ch] + MDLL_CON1) | MDLL_CON1_LOCK_VALUE_INIT_OVERRIDE);
			wr32(phy[ch] + MDLL_CON1, rd32(phy[ch] + MDLL_CON1) & ~MDLL_CON1_LOCK_VALUE_INIT_OVERRIDE);
			print("train ch%d: DLL lock %x\n", ch, lock);
		}
	}
	if (err)
		return err;
	for (int ch = 0; ch < 2; ch++) {
		int bad;

		if (!geom[ch].present)
			continue;
		bad = walk_test(ch, mem[ch]);
		print("mem ch%d: walking-bit test at %lx, %d wrong words\n", ch, (uint64_t)(uintptr_t)mem[ch], bad);
		if (bad)
			err = -1;
	}
	if (err)
		return err;
	if (TUNE && PT_FREQ > FREQ_WR_MID_MAX)
		for (int ch = 0; ch < 2; ch++) {
			nranks = geom[ch].ranks;
			if (geom[ch].present && tune_channel(ch, ctl[ch], phy[ch]))
				return -1;
		}
	print("results begin\n");
	for (int ch = 0; ch < 2; ch++) {
		nranks = geom[ch].ranks;
		if (geom[ch].present) {
			print_results(ch, phy[ch]);
			if (set_refresh(ch, ctl[ch], &geom[ch]))
				err = -1;
		}
	}
	print("results end\n");
	if (err)
		return err;
	/*
	 * Periodic write training by the PHY, TRM 7.6.5.5 and the last step of the procedure in 7.6.5: once a second
	 * for each rank fitted. For a run the PHY asks for the bus over the PHY master interface, and the
	 * controller puts the memory into self-refresh meanwhile (it needs DFIPHYMSTR.dfi_phymstr_en, which
	 * lp5_init() sets). The order of the three writes is the TRM's. Only above 1065 MHz, as the vendor trainer.
	 * It is on because the TRM lists it and the vendor trainer enables it. Whether the memory needs it to keep
	 * its data is open: on the ROCK 4D the 30 s retention check passes with this code with the step and without
	 * it, while earlier code lost data without it, and the cause of that loss is not found (docs/rock4d.md).
	 */
	if (PT_FREQ > FREQ_WR_MID_MAX)
		for (int ch = 0; ch < 2; ch++) {
			uint32_t ranks = (1u << geom[ch].ranks) - 1;

			if (!geom[ch].present)
				continue;
			wr32(phy[ch] + SCHD_TRAIN_CON0,
			     rd32(phy[ch] + SCHD_TRAIN_CON0) | ranks << SCHD_TRAIN_CON0_PERIODIC_WRTRN_EN_SHIFT);
			wr32(phy[ch] + SCHD_TRAIN_CON1, PERIODIC_WRTRN_TIME);
			wr32(phy[ch] + SCHD_TRAIN_CON1, PERIODIC_WRTRN_TIME | SCHD_TRAIN_CON1_PERIODIC_EN);
		}
	/*
	 * DVFS write training, TRM 7.6.5.6: SCHD_TRAIN_CON0.dvfs_wrtrn_en for each rank fitted, then
	 * CAL_CON0.dvfs_wr_train_en, which is also the last item of "Setting after training" in TRM 7.6.5. From
	 * then on the PHY takes a write training that is not a periodic one as a DVFS write training, which
	 * searches only near the earlier result. The field has to be 0 during initial training (TRM
	 * DDRPHY_CAL_CON0), so it is set here, after the last training, and not in train_exit().
	 * Place, order and condition are the vendor trainer's: these are its last writes to each PHY, made when
	 * periodic training is on in both channels, and only above 1065 MHz. Between the two it also sets
	 * dvfs_wrtrn_en for the PHY's frequency sets DVFS0 and DVFS1 (DVFSn_SCHD_TIME_CON3). The TRM asks for
	 * that only if those sets are used; this trainer runs on the base set alone and leaves them.
	 */
	if (PT_FREQ > FREQ_WR_MID_MAX)
		for (int ch = 0; ch < 2; ch++) {
			uint32_t ranks = (1u << geom[ch].ranks) - 1;

			if (!geom[ch].present)
				continue;
			wr32(phy[ch] + SCHD_TRAIN_CON0,
			     rd32(phy[ch] + SCHD_TRAIN_CON0) | ranks << SCHD_TRAIN_CON0_DVFS_WRTRN_EN_SHIFT);
			wr32(phy[ch] + CAL_CON0, rd32(phy[ch] + CAL_CON0) | CAL_CON0_DVFS_WR_TRAIN_EN);
		}
	if (handover())
		return -1;
	if (geom[1].present && (rd32(SYS_SGRF_DDR_MAP(0)) >> SGRF_MAP_STRIDE_SHIFT & SGRF_MAP_STRIDE_MASK)) {
		/* interleaved: all of it appears from DRAM_BASE */
		uint64_t size = total_bytes();
		int bad = addr_test(DRAM_BASE, size, ADDR_TEST_STEP);

		bad += addr_test(DRAM_BASE, ADDR_TEST_DENSE, 8) + addr_test(DRAM_BASE + size - ADDR_TEST_DENSE, ADDR_TEST_DENSE, 8);
		print("mem: address test over %lu MB, %d wrong words\n", size >> 20, bad);
		if (bad)
			err = -1;
	} else {
		/* not interleaved: channel 0 from DRAM_BASE, channel 1 from DRAM_CH1_BASE */
		for (int ch = 0; ch < 2; ch++) {
			uint64_t size = rank_bytes(&geom[ch], 0) + rank_bytes(&geom[ch], 1);
			int bad = size ? addr_test((uint64_t)(uintptr_t)mem[ch], size, ADDR_TEST_STEP) : 0;

			if (size)
				print("mem ch%d: address test over %lu MB, %d wrong words\n", ch, size >> 20, bad);
			if (bad)
				err = -1;
		}
	}
#ifdef MEMTEST_FULL
	if (!err) {
		/* the same pieces as the address test above */
		int il = geom[1].present && (rd32(SYS_SGRF_DDR_MAP(0)) >> SGRF_MAP_STRIDE_SHIFT & SGRF_MAP_STRIDE_MASK);
#ifdef RETENTION
		int bad = retention_test(il ? total_bytes() : rank_bytes(&geom[0], 0) + rank_bytes(&geom[0], 1));
#else
		uint64_t mb = 0;
		int bad = 0;

		for (int ch = 0; ch < (il ? 1 : 2); ch++) {
			uint64_t size = il ? total_bytes() : rank_bytes(&geom[ch], 0) + rank_bytes(&geom[ch], 1);

			if (size)
				bad += full_test((uint64_t)(uintptr_t)mem[ch], size);
			mb += size >> 20;
		}
		print("memtest: %lu MB tested, %d wrong words\n", mb, bad);
#endif
		if (bad)
			err = -1;
	}
#endif
	return err;
}

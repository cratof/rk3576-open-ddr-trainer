/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * What the init of the two memory types shares: lp5init.c defines it, lp4init.c uses it as well. These steps
 * are the same for LPDDR5 and LPDDR4X in the vendor trainer's sequence; where they need a value that depends
 * on the memory type they read it from the point table through pt (build/lp5_point.h).
 */
#ifndef INIT_H
#define INIT_H

#include "io.h"

/* The blocks and the SoC-side signals of one channel. */
struct chan {
	int ch;				/* 0 or 1: the number of the channel in console lines */
	uint32_t ctl, phy, cru;		/* bases: DDR controller, DDR PHY, DDRn_CRU (the PHY's PLLs, clock mux, resets) */
	/*
	 * DDR_GRF_CHx_PHY_CON0: ddrphy2xclkgate_enable, the dfi_init_complete override, dvfs_clk_mode. The TRM
	 * step list also names a "PHY_CON1", which is not in the register list (see soc.h).
	 */
	uint32_t grf_phy_con0;
	uint32_t grf_con2;		/* DDR_GRF_CHx_CON2: pre_dfi0_cs_combo, the chip selects driven from the GRF */
	uint32_t rst_reg;		/* CRU_SOFTRST_CON21 (channel 0) or CON22 (channel 1), with the two bits: */
	uint32_t rst_dfi;		/*   resetn_dfi: the "rst_n of DDRPHY" of step 8 */
	uint32_t rst_presetn_ctl;	/*   presetn_ddr_upctl, the controller's APB reset: "presetn of DDRCTL", step 14 */
	/*
	 * CRU_SOFTRST_CON25 or CON26: resetn_ddr_upctl (the controller core) and aresetn_ddr_upctl_0..4 (its five
	 * AXI ports), bits 6:1. They are written with the mask RST_UPCTL_ALL, 0x7f, as the vendor trainer does:
	 * bit 0 is reserved in the TRM.
	 */
	uint32_t rst_ctl;
};

extern const struct chan chans[2];

/* For wait_bits(): the register belongs to no channel. */
#define NO_CHAN		(-1)

int wait_bits(int ch, uint32_t addr, uint32_t mask, uint32_t want, const char *what);
int window_close(const struct chan *c, const char *step);
int window_open(const struct chan *c, const char *step);
int soc_prepare(void);
void pll_bypass(const struct chan *c);
void chan_reset(const struct chan *c);
void ctl_perf_config(const struct chan *c);
void phy_zq_config(const struct chan *c);
int ctl_release(const struct chan *c);
int dll_lock(const struct chan *c);
int mem_zq_calibrate(const struct chan *c);
int phy_zq_calibrate(const struct chan *c);
int pll_switch(const struct chan *c, int div_reset);
void bus_settings(void);

#endif

/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * TRM-only bring-up, part 1 of 4: clocks and resets of both DDR channels at 24 MHz.
 * Follows steps 2 to 14 of "2-channel Interleaving LPDDR5 Initialization" in the RK3576 TRM
 * (part 2, 7.6.3). No DDRCTL register is programmed and no command reaches the memory yet.
 * Reference only, not built: see README.md. ddrctl_config() (ddrctl.c) runs next.
 */
#include "io.h"
#include "soc.h"

struct channel {
	uint32_t cru;		/* DDRn_CRU */
	uint32_t grf_phy_con0;	/* DDR_GRF_CHx_PHY_CON0 */
	uint32_t grf_phy_stat;	/* DDR_GRF_CHx_PHY_STATUS0 */
	uint32_t phy;
	uint32_t rst_presetn_ctl, rst_presetn_ctl_bit;	/* presetn_ddr_upctl */
	uint32_t rst_dfi, rst_dfi_bit;			/* resetn_dfi: "rst_n of DDRPHY" */
	uint32_t rst_ctl;				/* resetn_ddr_upctl and aresetn 0..4 */
};

static const struct channel channels[2] = {
	{ DDR0_CRU_BASE, DDR_GRF_BASE + 0x530, DDR_GRF_BASE + 0x538, DDRPHY0_BASE,
	  CRU_SOFTRST_CON(21), 3, CRU_SOFTRST_CON(21), 6, CRU_SOFTRST_CON(25) },
	{ DDR1_CRU_BASE, DDR_GRF_BASE + 0x534, DDR_GRF_BASE + 0x53c, DDRPHY1_BASE,
	  CRU_SOFTRST_CON(22), 0, CRU_SOFTRST_CON(22), 2, CRU_SOFTRST_CON(26) },
};

#define DDRCRU_CLKSEL0		0x300
#define DDRCRU_SOFTRST0		0xa00
#define  RST_PRESETN_PHY	(1u << 4)
#define  RST_PHY2X		(1u << 2)	/* "RESETn of DDRPHY" */
#define  RST_PHY2XDIV		(1u << 1)	/* div_rst_n */
#define GRF_PHY2XCLKGATE_EN	(1u << 3)
#define GRF_ST_PHY2XCLKGATE	(1u << 2)
#define RST_CTL_CORE_AND_AXI	0x7eu		/* resetn_ddr_upctl, aresetn_ddr_upctl_0..4 */

#define PHY_GNR_CON0		0x000
#define  GNR_DDR_MODE_MASK	(3u << 24)
#define  GNR_DDR_MODE_LPDDR5	(2u << 24)
#define PHY_CLKMODE_CON		0xa94
#define  CLKMODE_PHY_CLK_2X	(1u << 3)
#define  CLKMODE_LP5_1_1_4	4u		/* DFI clock : CK : WCK = 1:1:4 */

#define TEN_CYCLES_US		2		/* 10 cycles of the 24 MHz clk_phy2x, with margin */

static int clkgate(const struct channel *c, int on)
{
	wr_masked(c->grf_phy_con0, GRF_PHY2XCLKGATE_EN, on ? GRF_PHY2XCLKGATE_EN : 0);
	udelay(TEN_CYCLES_US);
	return !!(rd32(c->grf_phy_stat) & GRF_ST_PHY2XCLKGATE) == !!on ? 0 : -1;
}

int clkrst_init(void)
{
	int err = 0;

	/*
	 * The PHY's APB clock must not be faster than clk_dfi, which comes from the 24 MHz
	 * clk_phy2x for now. pclk_ddr_root = xin24m / 4 = 6 MHz (reset: gpll / 6).
	 * Doubtful, see README.md: in 1:1:4 mode clk_dfi is probably 3 MHz here, so 6 MHz breaks
	 * the rule of step 2. src/lp5init.c divides by 8.
	 */
	wr_masked(CRU_CLKSEL_CON(76), 0x7f, 2u << 5 | 3);

	for (int ch = 0; ch < 2; ch++) {
		const struct channel *c = &channels[ch];
		uint32_t v;

		/* 2: clk_phy2x from the A PLL, which is in bypass at reset: 24 MHz */
		if (rd32(c->cru + DDRCRU_CLKSEL0) & 1 || !(rd32(c->cru + 0x00) & 0x8000)) {
			print("FAIL ch%d: clk_phy2x is not the bypassed A PLL\n", ch);
			return -1;
		}
		/* 3: APB resets of PHY and controller off */
		wr_masked(c->cru + DDRCRU_SOFTRST0, RST_PRESETN_PHY, 0);
		wr_masked(c->rst_presetn_ctl, 1u << c->rst_presetn_ctl_bit, 0);
		/* 4 */
		wr_masked(c->cru + DDRCRU_SOFTRST0, RST_PHY2X, 0);
		udelay(TEN_CYCLES_US);
		/* 5 */
		err |= clkgate(c, 1);
		/* 6 */
		wr_masked(c->cru + DDRCRU_SOFTRST0, RST_PHY2XDIV, 0);
		udelay(TEN_CYCLES_US);
		/* 7: hold the controller core and its AXI ports in reset */
		wr_masked(c->rst_ctl, RST_CTL_CORE_AND_AXI, RST_CTL_CORE_AND_AXI);
		/* 8: release the PHY at 24 MHz */
		wr_masked(c->rst_dfi, 1u << c->rst_dfi_bit, 0);
		udelay(TEN_CYCLES_US);
		/* 9, 10 */
		err |= clkgate(c, 0);
		wr_masked(c->cru + DDRCRU_SOFTRST0, RST_PHY2XDIV, RST_PHY2XDIV);
		udelay(TEN_CYCLES_US);
		/* 11: LPDDR5, clock ratio 1:1:4 */
		v = rd32(c->phy + PHY_GNR_CON0);
		wr32(c->phy + PHY_GNR_CON0, (v & ~GNR_DDR_MODE_MASK) | GNR_DDR_MODE_LPDDR5);
		v = rd32(c->phy + PHY_CLKMODE_CON);
		wr32(c->phy + PHY_CLKMODE_CON, (v & ~7u) | CLKMODE_PHY_CLK_2X | CLKMODE_LP5_1_1_4);
		/* 12, 13: clk_dfi now runs and clocks the controller */
		wr_masked(c->cru + DDRCRU_SOFTRST0, RST_PHY2XDIV, 0);
		udelay(TEN_CYCLES_US);
		err |= clkgate(c, 1);
		/* 14: controller APB reset is already off (step 3) */

		/*
		 * Not in the TRM's step list: after power-on both channels' pads are held in
		 * retention by software (PMU0_GRF_SOC_CON4 reads 0xff). Release this channel, so
		 * that the reset pulse and commands of the following stages reach the memory.
		 */
		wr_masked(PMU0_GRF_SOC_CON4, 0x5u << ch, 0);

		print("clkrst ch%d: ddrcru rst %x, ctl rst %x, grf con0 %x stat %x, phy gnr %08x clkmode %x\n",
		      ch, rd32(c->cru + DDRCRU_SOFTRST0), rd32(c->rst_ctl), rd32(c->grf_phy_con0),
		      rd32(c->grf_phy_stat), rd32(c->phy + PHY_GNR_CON0), rd32(c->phy + PHY_CLKMODE_CON));
		if ((rd32(c->phy + PHY_GNR_CON0) & GNR_DDR_MODE_MASK) != GNR_DDR_MODE_LPDDR5 ||
		    (rd32(c->phy + PHY_CLKMODE_CON) & 0xf) != (CLKMODE_PHY_CLK_2X | CLKMODE_LP5_1_1_4) ||
		    rd32(c->cru + DDRCRU_SOFTRST0) & (RST_PRESETN_PHY | RST_PHY2X | RST_PHY2XDIV))
			err = -1;
	}
	if (err)
		print("FAIL clkrst: a readback or the clock gate status is wrong\n");
	return err;
}

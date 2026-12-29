/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * RK3576 block base addresses, and the registers of the system blocks (CRU, GRF, PMU, SGRF) that the payload
 * uses. The registers of the DDR controller and of the DDR PHY are in ddrctl.h and ddrphy.h.
 *
 * Block names and bases are those of the address map in the RK3576 TRM V1.2 part 1; register and field names
 * are those of its register chapters. Three kinds of entries have another origin and say so:
 *   - IOC_BASE, STIMER_BASE and DDR_FIREWALL_BASE, which are not the TRM's names for these addresses;
 *   - blocks that the TRM lists in the address map without describing their registers (SYS_SGRF, FW_SYSSGRF,
 *     PMU0_SGRF, CCI, INTERCONNECT): their registers are named here after what the code does with them;
 *   - registers whose function is not identified: they carry their offset as name.
 * Registers marked "write-mask" take a write enable for each bit in their upper half: see HIWORD() in io.h.
 */
#ifndef SOC_H
#define SOC_H

/* ---- Memory ---- */

#define SRAM_BASE		0x3ff80000u	/* SYSTEM_SRAM, 512 KB: the payload is loaded here (link.ld) */
/* Two words left by the boot ROM: the boot strap ADC reading in bits 31:16, and the number of the boot source. */
#define BROM_SARADC_WORD	(SRAM_BASE + 0x08)
#define BROM_BOOTSOURCE		(SRAM_BASE + 0x10)

/* MSCH_DDR_PORT in the TRM: start of the memory (channel 0, or both channels interleaved). */
#define DRAM_BASE		0x40000000ul
/* Where channel 1 starts while the channels are not interleaved. */
#define DRAM_CH1_BASE		0x440000000ul

/* ---- CRU, 0x27200000: clocks and resets of the system. All registers used here are write-mask. ---- */

#define CRU_BASE		0x27200000u
#define CRU_CLKSEL_CON(n)	(CRU_BASE + 0x300 + 4 * (n))
#define CRU_SOFTRST_CON(n)	(CRU_BASE + 0xa00 + 4 * (n))

/* CRU_CLKSEL_CON60: the clock of UART0. After reset it is the 24 MHz oscillator divided by 128. */
#define  SCLK_UART0_DIV_MASK		0xffu		/* [7:0] sclk_uart0_div: divides by value + 1 */
#define  SCLK_UART0_DIV(n)		((n) - 1u)
#define  SCLK_UART0_SEL_MASK		(7u << 8)	/* [10:8] sclk_uart0_sel: 3 = 24 MHz oscillator */
#define  SCLK_UART0_SEL_OSC		(3u << 8)

/*
 * CRU_CLKSEL_CON76: root clocks of the DDR subsystem. pclk_ddr_root is the source of the PHYs' APB clock,
 * which TRM 7.6.3 step 2 wants no faster than clk_dfi.
 */
#define  PCLK_DDR_ROOT_DIV_MASK		0x1fu		/* [4:0] pclk_ddr_root_div: divides by value + 1 */
#define  PCLK_DDR_ROOT_SEL_MASK		(3u << 5)	/* [6:5] pclk_ddr_root_sel: 0 GPLL, 1 CPLL, 2 oscillator */
#define  PCLK_DDR_ROOT_SEL_OSC		(2u << 5)
#define  ACLK_DDR_ROOT_DIV_MASK		(0x1fu << 7)	/* [11:7] aclk_ddr_root_div */
#define  ACLK_DDR_ROOT_SEL		(1u << 12)	/* aclk_ddr_root_sel: 0 GPLL, 1 CPLL */

/* CRU_SOFTRST_CON21 (channel 0) and CRU_SOFTRST_CON22 (channel 1): a bit set to 1 holds the logic in reset. */
#define  RST_DFI_CH0			(1u << 6)	/* CON21 resetn_dfi_ch0: DFI side of controller and PHY */
#define  RST_PRESETN_UPCTL_CH0		(1u << 3)	/* CON21 presetn_ddr_upctl_ch0: APB side of the controller */
#define  RST_DFI_CH1			(1u << 2)	/* CON22 resetn_dfi_ch1 */
#define  RST_PRESETN_UPCTL_CH1		(1u << 0)	/* CON22 presetn_ddr_upctl_ch1 */

/* CRU_SOFTRST_CON25 (channel 0) and CRU_SOFTRST_CON26 (channel 1): the controller's core and five AXI ports. */
#define  RST_UPCTL_CORE			(1u << 1)	/* resetn_ddr_upctl_chN */
#define  RST_UPCTL_AXI			(0x1fu << 2)	/* aresetn_ddr_upctl_0..4_chN */
#define  RST_UPCTL_ALL			0x7fu		/* the six above and bit 0, which the TRM lists as reserved */

/* ---- DDR0_CRU 0x27228000, DDR1_CRU 0x27230000: PLLs, clock mux and resets of one DDR PHY each ---- */

#define DDR0_CRU_BASE		0x27228000u
#define DDR1_CRU_BASE		0x27230000u

/*
 * Offsets from DDRn_CRU_BASE. Each block has two PLLs: DnAPLL at 0x000 and DnBPLL at 0x020. PLL_CON0 to
 * PLL_CON6 below are the registers of the A PLL; the payload never touches the B PLL.
 * Output = (m + k / 65536) * 2 * 24 MHz / (p * 2^s) (TRM DDRPLL description).
 */
/* DnAPLL_CON0, write-mask: bit 15 bp (bypass: output = 24 MHz), [9:0] m. */
#define PLL_CON0		0x000
#define  PLL_BYPASS			(1u << 15)
#define  PLL_M_MASK			0x3ffu		/* [9:0] m */
/* DnAPLL_CON1, write-mask: bit 13 resetb, [8:6] s, [5:0] p. */
#define PLL_CON1		0x004
#define  PLL_RESETB			(1u << 13)
#define  PLL_S_SHIFT			6		/* [8:6] s */
#define  PLL_S_P_MASK			0x1ffu		/* [8:6] s and [5:0] p together */
/* DnAPLL_CON2, a plain register without write enables: [15:0] k, the fraction. */
#define PLL_CON2		0x008
/* DnAPLL_CON6: bit 15 lock. */
#define PLL_CON6		0x018
#define  PLL_LOCK			(1u << 15)
/* DDRnCRU_CLKSEL_CON00, write-mask: bit 0 clk_ddrphy2x_chN_sel, 0 = DnAPLL, 1 = DnBPLL. */
#define DCRU_CLKSEL0		0x300
#define  CLK_DDRPHY2X_SEL		(1u << 0)	/* clk_ddrphy2x_chN_sel: 0 = the A PLL, 1 = the B PLL */
/* DDRnCRU_SOFTRST_CON00, write-mask: a bit set to 1 holds the logic in reset. Bits 2 and 1 are set after reset. */
#define DCRU_SOFTRST0		0xa00
#define  RST_PRESETN_PHY		(1u << 4)	/* presetn_ddrphy_chN: APB side of the PHY */
#define  RST_PRESETN_CRU		(1u << 3)	/* presetn_ddr_cru_chN: this block itself */
#define  RST_PHY2X			(1u << 2)	/* resetn_ddrphy2x_chN: the PHY's clk_phy2x domain */
#define  RST_PHY2XDIV			(1u << 1)	/* resetn_ddrphy2xdiv_chN: the PHY's clock divider */

/* ---- DDR_GRF, 0x26012000: glue signals between SoC, controllers and PHYs. Channel A is channel 0. ---- */

#define DDR_GRF_BASE		0x26012000u

/* Per-channel registers: channel B has the same register 0x100 higher. Write-mask unless noted. */
/* CON2: [7:0] pre_dfi0_cs_combo_P0..P3, the chip selects driven from here. */
#define DDR_GRF_CHA_CON2	(DDR_GRF_BASE + 0x008)
#define DDR_GRF_CHB_CON2	(DDR_GRF_BASE + 0x108)
#define  GRF_CS_COMBO_MASK		0xffu
/* CON13: [12:8] awqos_urgent_en, [4:0] arqos_urgent_en, one bit per AXI port. */
#define DDR_GRF_CHA_CON13	(DDR_GRF_BASE + 0x034)
#define DDR_GRF_CHB_CON13	(DDR_GRF_BASE + 0x134)
/* CON14, a plain register: [30:16] press_aw_th, [14:0] press_ar_th. */
#define DDR_GRF_CHA_CON14	(DDR_GRF_BASE + 0x038)
#define DDR_GRF_CHB_CON14	(DDR_GRF_BASE + 0x138)
/* CON15: [12:8] press_cg_en, [4:0] press_en. */
#define DDR_GRF_CHA_CON15	(DDR_GRF_BASE + 0x03c)
#define DDR_GRF_CHB_CON15	(DDR_GRF_BASE + 0x13c)
/* CON16: [12:8] press_rdwr_order, [6:2] press_queue_wait_limit, [1:0] press_policy. */
#define DDR_GRF_CHA_CON16	(DDR_GRF_BASE + 0x040)
#define DDR_GRF_CHB_CON16	(DDR_GRF_BASE + 0x140)
/* CON19: [14:12] pa_mask_urgent_en, bit 8 pa_mask_cg_en, [4:0] pa_mask_rdwr_order. */
#define DDR_GRF_CHA_CON19	(DDR_GRF_BASE + 0x04c)
#define DDR_GRF_CHB_CON19	(DDR_GRF_BASE + 0x14c)
/* STATUS19, read only: [5:0] st_hif_refresh_req_bank, the bank refreshed next. */
#define DDR_GRF_CHA_STATUS19	(DDR_GRF_BASE + 0x22c)

/*
 * DDR_GRF_CHx_PHY_CON0: signals of the PHY that the SoC can drive in place of the controller.
 * The step list in TRM 7.6.3 also names a "PHY_CON1"; the register list has only these two, 4 apart.
 */
#define DDR_GRF_CHA_PHY_CON0	(DDR_GRF_BASE + 0x530)
#define DDR_GRF_CHB_PHY_CON0	(DDR_GRF_BASE + 0x534)
#define  GRF_PHY_DVFS_CLK_MODE_MASK	3u		/* [1:0] dvfs_clk_mode */
#define  GRF_PHY2XCLKGATE_ENABLE	(1u << 3)	/* ddrphy2xclkgate_enable: 1 = clk_phy2x reaches the PHY */
#define  GRF_DFI_INIT_COMPLETE_SEL	(1u << 4)	/* 1 = the controller sees the next bit, not the PHY's signal */
#define  GRF_DFI_INIT_COMPLETE		(1u << 5)	/* dfi_init_complete: the value shown to the controller */
#define  GRF_DFI_INIT_START_SEL		(1u << 6)	/* 1 = the PHY sees the next bit, not the controller's signal */
#define  GRF_DFI_INIT_START		(1u << 7)	/* dfi_init_start: the value shown to the PHY */
#define  GRF_PHY_CLKM_CG_EN		(1u << 13)	/* ctrl_clkm_cg_en: gate the clock of the PHY's master DLL */
#define  GRF_PHY_PCLK_CG_EN		(1u << 14)	/* ddrphy_pclk_cg_en: gate the PHY's APB clock */

/*
 * DDR_GRF_COMMON_CON5, a plain register: write and low-priority-read credit thresholds, with their enables in
 * bits 31 and 15.
 */
#define DDR_GRF_COMMON_CON5	(DDR_GRF_BASE + 0x554)

/* ---- PMU0_GRF 0x26024000, PMU1_GRF 0x26026000: general registers of the PMU ---- */

#define PMU0_GRF_BASE		0x26024000u
/* PMU0_GRF_SOC_CON0, write-mask: [2:1] clk_deepslow_sel. */
#define PMU0_GRF_SOC_CON0	(PMU0_GRF_BASE + 0x00)
/*
 * PMU0_GRF_SOC_CON4, write-mask, reset value 0xff: retention of the DDR pads. Four pairs, bit 0 of each pair
 * for channel 0 and bit 1 for channel 1. [1:0] ddr_io_reton_sftena and [3:2] ddr_io_rstiov_sftena: 1 = in
 * retention, 0 = out of it. [5:4] ddr_io_reton_sel and [7:6] ddr_io_rstiov_sel: 1 = the bit above decides,
 * 0 = the hardware decides.
 */
#define PMU0_GRF_SOC_CON4	(PMU0_GRF_BASE + 0x10)
#define  DDR_IO_RETON_SFTENA		(3u << 0)
#define  DDR_IO_RSTIOV_SFTENA		(3u << 2)
#define  DDR_IO_RETON_SEL		(3u << 4)
#define  DDR_IO_RSTIOV_SEL		(3u << 6)
/* PMU0_GRF_OS_REG18, 19 at 0x48, 0x4c: for software, no hardware function. */
#define PMU0_GRF_OS_REG(n)	(PMU0_GRF_BASE + 4 * (n))

#define PMU1_GRF_BASE		0x26026000u
/* PMU1_GRF_SOC_CON7, a plain register: uart0rx_low_dly, a time in 24 MHz periods. */
#define PMU1_GRF_SOC_CON7	(PMU1_GRF_BASE + 0x1c)
/* PMU1_GRF_OS_REG2..6 at 0x208..0x218: for software, no hardware function. */
#define PMU1_GRF_OS_REG(n)	(PMU1_GRF_BASE + 0x200 + 4 * (n))

/* ---- Secure GRFs. The TRM gives these blocks a row in the address map and no register description. ---- */

#define PMU0_SGRF_BASE		0x26000000u
/*
 * Offset 0x004: soc_prepare() clears bit 2, written as write-mask. Function not identified. (The TRM's HPTIMER
 * chapter names a PMU0_SGRF_SOC_CON1 as the home of the timer's lp_ena switch, without giving its offset.)
 */
#define PMU0_SGRF_0004		(PMU0_SGRF_BASE + 0x004)

/*
 * SYS_SGRF: the address decoding in front of the two memory channels. The names are descriptive: what is known
 * about these registers comes from the order and the values of the vendor trainer's writes.
 */
#define SYS_SGRF_BASE		0x26004000u
/*
 * Six map words. Word 0: [11:8] number of the address-map layout ("ddr_config"), [7:4] kind of interleaving of
 * the two channels ("stride", 0 = none), [3:0] 3 with interleaving and 2 without. Words 1 to 5: masks for the
 * interleaving, 0 without it.
 */
#define SYS_SGRF_DDR_MAP(n)	(SYS_SGRF_BASE + 4 * (n))
#define  SGRF_MAP_STRIDE_SHIFT		4
#define  SGRF_MAP_STRIDE_MASK		0xfu
#define  SGRF_MAP_DDRCONFIG_SHIFT	8
/* Written with enables 0xfff before the map words: 0x1f8 interleaved, 0x88 two channels, 0x48 one. */
#define SYS_SGRF_DDR_MAP_MODE	(SYS_SGRF_BASE + 0x38)
/* Written as write-mask: [2:0] cleared before and set after the map words, [6:4] set last. */
#define SYS_SGRF_DDR_MAP_UPDATE	(SYS_SGRF_BASE + 0x6c)
#define  SGRF_MAP_UPDATE_REQ		0x07u
#define  SGRF_MAP_UPDATE_COMMIT		0x70u
/* [13:12] become 3 after the request. */
#define SYS_SGRF_DDR_MAP_STATUS	(SYS_SGRF_BASE + 0x240)
#define  SGRF_MAP_UPDATE_ACK		(3u << 12)
/* soc_prepare() sets bits 15 and 2:0, written as write-mask. Function not identified. */
#define SYS_SGRF_0300		(SYS_SGRF_BASE + 0x300)

/* FW_SYSSGRF: by its name the firewall settings of the secure GRF. Functions not identified. */
#define FW_SYSSGRF_BASE		0x26005000u
/* soc_prepare() sets bits 14:12 by read and write. */
#define FW_SYSSGRF_0004		(FW_SYSSGRF_BASE + 0x004)
/* Written with 0xffff3fff. */
#define FW_SYSSGRF_0140		(FW_SYSSGRF_BASE + 0x140)
/* Written as write-mask: bits 5:3 are a request, set and then cleared. */
#define FW_SYSSGRF_0A80		(FW_SYSSGRF_BASE + 0xa80)
/* Bits 5:3 become 1 after the request. */
#define FW_SYSSGRF_0AB0		(FW_SYSSGRF_BASE + 0xab0)

/* ---- Bus blocks ---- */

#define CCI_GRF_BASE		0x26010000u
/*
 * CCI_GRF_CCI_CON3, write-mask: [2:0] arqos_hs_ctrl, [5:3] awqos_hs_ctrl, [10:8] awcache_buf_sel_m0..2,
 * [14:12] awcache_buf_m0..2.
 */
#define CCI_GRF_CCI_CON3	(CCI_GRF_BASE + 0x0c)

#define NPU_GRF_BASE		0x26018000u
/* NPU_GRF_URGENT_CON0..3, write-mask: urgent control of the bus units. */
#define NPU_GRF_URGENT_CON(n)	(NPU_GRF_BASE + 0x6c + 4 * (n))

/* CCI, the cache coherent interconnect: 1 MB in the address map, no register description in the TRM. */
#define CCI_BASE		0x27500000u
/* sgrf_set_map() sets bit 29 after the address map changed. Function not identified. */
#define CCI_0000		(CCI_BASE + 0x000)

/*
 * INTERCONNECT: 512 KB in the address map, no register description in the TRM. bus_settings() in lp5init.c
 * writes seven of its registers by offset.
 */
#define INTERCONNECT_BASE	0x27f00000u

/* Address from TF-A's platform_def.h (FIREWALL_DDR_BASE there); the TRM address map has no entry for it. */
#define DDR_FIREWALL_BASE	0x27f80000u

/* ---- DDR controllers and PHYs: registers in ddrctl.h and ddrphy.h ---- */

#define DDRCTL0_BASE		0x28000000u
#define DDRCTL1_BASE		0x29000000u
#define DDRPHY0_BASE		0x2a020000u
#define DDRPHY1_BASE		0x2a030000u

/* ---- Console and timer ---- */

#define UART0_BASE		0x2ad40000u

#define IOC_BASE		0x26040000u	/* PMU0_IOC in the TRM; PMU1_IOC follows at 0x26042000 */
/* PMU1_IOC_GPIO0D_IOMUX_SEL_H (PMU1_IOC + 0x10), write-mask: the function of GPIO0_D4 and GPIO0_D5, 0 = GPIO. */
#define IOC_GPIO0D_IOMUX_H	(IOC_BASE + 0x2010)
#define  GPIO0D4_SEL_MASK		0x0fu		/* [3:0] gpio0d4_sel */
#define  GPIO0D4_SEL_UART0_TX_M0	0x09u
#define  GPIO0D5_SEL_MASK		0xf0u		/* [7:4] gpio0d5_sel */
#define  GPIO0D5_SEL_UART0_RX_M0	0x90u

/* HPTIMER in the TRM (part 1 chapter 16); STIMER, "secure timer", is U-Boot's name. Registers in timer.c. */
#define STIMER_BASE		0x27400000u

#endif

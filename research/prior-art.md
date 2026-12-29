# Open RK3576 DDR trainer: prior art and public sources

This is the survey made on 2026-12-25, at the start of the work and before
Rockchip's trainer was studied. It describes that day and is not updated.
From 2026-12-26 on the trainer's disassembly and its register writes on hardware
were used as well: `SOURCES.md` lists the sources.

Scope of the survey: web research only. Only public documents and open-source
code were read for it, and no Rockchip DDR binary was downloaded, disassembled
or analysed for it. Where a source is derived from a Rockchip binary, or its
provenance is unclear, this is stated and the source was not read in detail.
Statements such as "not read" describe that day.

"Verified" below means the URL was fetched during this research and the stated
content was seen. "Unverified" means it comes from a search-result summary or
from a third party's claim.

## Summary: the most important findings

1. **The RK3576 TRM is publicly downloadable, both parts, and Part 2 has a full
   DDR chapter.** Khadas hosts `rockchip-rk3576-trm-part1-v1.2.pdf` (40 MB) and
   `rockchip-rk3576-trm-part2-v1.2.pdf` (81 MB), V1.2 dated 2024-06-24, on its
   product download server. Part 2 Chapter 7 "Dynamic Memory Interface (DMC)"
   has register descriptions for DDRCTL and DDRPHY, and application notes with
   the LPDDR5 initialisation sequence (7.6.3) and the LPDDR5 training procedure
   (7.6.5: command bus training, DQS clean, read DQ calibration, write DQ
   calibration, periodic training, DVFS training). Part 1 has the address map,
   system boot, CRU (with DDR0_CRU, DDR1_CRU, DDRPLL), DDR_GRF, PMU1_GRF and
   PMU chapters.
2. **No open-source code initialises or trains LPDDR5 on any Rockchip SoC.**
   In mainline U-Boot and in Rockchip's own `next-dev` U-Boot, the files
   `sdram_rk3576.c`, `sdram_rk3588.c`, `sdram_rk3568.c`, `sdram_rk3528.c`,
   `sdram_rk3562.c`, `sdram_rk3506.c`, `sdram_rv1126b.c`, `sdram_rv1103b.c` are
   stubs. Mainline `sdram_rk3576.c` is 36 lines and only reads the DRAM size
   from PMU1_GRF OS_REG2.
3. **Full open Rockchip training code exists only for older SoCs**: RK3399
   (LPDDR4, Cadence Denali controller and PHY), RV1126 (DDR3/DDR4/LPDDR3/LPDDR4),
   PX30, RK3328, RK3288, RK322x, RK3188, RK3066, RK3368. RV1126 is the newest
   and the closest in code structure (same `sdram_common`, same OS_REG
   encoding, same "loader params" idea), but its controller generation and PHY
   differ from RK3576.
4. **An RFC for an open RK3576 TPL DRAM init was posted to the U-Boot list in
   May 2026** ("arm: rockchip: rk3576: BLOB-free TPL DRAM init", 14 patches).
   By its author's own
   statements it has never run on hardware, its timing tables are TRM reset
   values, and it is on hold. It is written from the TRM, not from the blob,
   but its companion repository also dumps parameter values out of the blob
   with Rockchip's `ddrbin_tool`. A similar RFC for RK3568 (LPDDR4, tested on
   hardware by its author) was posted a week earlier.
5. **TF-A `plat/rockchip/rk3576` (BSD-3-Clause, Rockchip copyright) gives a
   complete base-address map**, including DDRCTL0/1, DDRPHY0/1, DDRPHY0/1 CRU,
   DDR_GRF, HWLP0/1, DDR firewall, plus a small `dmc` suspend file with a few
   DDRCTL, DDRPHY and DDR_GRF register offsets and bit names.
6. **Controller and PHY vendor are not named in the TRM pages read.** The
   controller is called "DDRCTL"; its register names (`DDRCTL_DRAMSET1TMG0`,
   `PWRCTL`, `STAT`) and TF-A's macro `UMCTL_BASE_CH` are consistent with a
   Synopsys DesignWare controller, but no primary source confirms it. The PHY
   vendor is unknown. The TRM says the DDRPHY has a built-in training engine;
   the RFC author states no PHY training firmware is needed.
7. **Boot convention**: `rkbin` `RK3576MINIALL.ini` gives the 0x471 (DDR) load
   address `0x3FF81000` and `0x3FFC0000` for the "boost" loader. System SRAM is
   512 KB at `0x3FF80000`. U-Boot `mkimage` uses the V2 header (magic "RKNS",
   SHA-256 per image) and tag "RK35" for rk3576, with a TPL size limit of
   `0x80000 - 0x1000`. The TPL returns to the boot ROM with 0 to continue.
8. **What later stages need from the TPL**: PMU1_GRF OS_REG2 (`0x26026208`) and
   OS_REG3 (`0x2602620c`) in the Rockchip `sys_reg` encoding (version, DDR
   type 9 = LPDDR5, channels, ranks, rows, columns, bus width). Mainline U-Boot
   also looks for an ATAG `DDR_MEM` list at `0x401FE000` and falls back to
   OS_REG if it is missing. Linux `rockchip-dfi` also reads OS_REG4 and OS_REG6
   (LPDDR5 bank mode and CKR).
9. **A full LPDDR5/5X functional description is downloadable without login**:
   SK hynix `H58G56CK8BX146` datasheet Rev 1.0, 619 pages, on a distributor
   site. It covers power-up and initialisation, ZQ calibration, command bus
   training modes 1 and 2, WCK2CK levelling, read DQ calibration, WCK-DQ
   training, RDQS modes, all mode registers and the command truth table. Its
   pages are marked "SK hynix Confidential". Micron product datasheets on
   distributor sites are short addenda that point to "General LPDDR5
   Specifications 1-3", which were not found.
10. **LPDDR manufacturer ID 6 = Hynix** is confirmed by Linux
    `drivers/memory/jedec_ddr.h` (`LPDDR2_MANID_HYNIX 6`, Samsung 1, Micron
    255). That table is for LPDDR2; the SK hynix LPDDR5 datasheet says MR5 uses
    the JEP166 codes. JEP166 itself was not read.

## 1. RK3576 documentation and memory map

### Sources

| URL | Content | Licence | Confidence |
|---|---|---|---|
| https://dl.khadas.com/products/edge-2l/datasheet/ | Directory index with `rockchip-rk3576-trm-part1-v1.2.pdf` (40,000,071 bytes), `rockchip-rk3576-trm-part2-v1.2.pdf` (81,034,667 bytes), `rockchip-rk3576-datasheet-v1.5.pdf`, `rk3576-brief-datasheet-v1.3.pdf` | Rockchip copyright. No open licence. | Verified: index fetched, both TRM files answer HTTP 200/206 as `application/pdf`. The bookmark tree and a few overview pages were read by HTTP range requests; the full files were not downloaded. |
| https://github.com/DeciHD/rockchip_docs/tree/main/rk3576 | Third-party mirror with the same two TRM files (same byte sizes), datasheet V1.5, RK3576M and RK3576S datasheets | Same Rockchip copyright; the repo states the files were collected from public sites | Verified (file listing only) |
| https://rockchip.fr/ | Community TRM index, lists "Rockchip RK3576 TRM V1.2 Part1" | Same | Unverified (search result only) |
| https://www.rock-chips.com/uploads/pdf/2024.3.18/192/RK3576%20Brief%20Datasheet%20V1.2-20240311.pdf | Official brief datasheet, 0.9 MB | Rockchip copyright | Verified reachable; content not read |
| https://lists.infradead.org/pipermail/linux-rockchip/2024-October/052040.html | Kernel maintainers note that some RK3576 PHY register documents are confidential and not in "trm-part1" | Mailing list | Verified |
| https://github.com/ARM-software/arm-trusted-firmware/blob/master/plat/rockchip/rk3576/rk3576_def.h | Full base-address list | BSD-3-Clause, (c) 2025 Rockchip | Verified |
| https://github.com/torvalds/linux/blob/master/arch/arm64/boot/dts/rockchip/rk3576.dtsi | Device tree; GRFs, CRU, UARTs, timers, watchdog, SRAM | GPL-2.0+ OR MIT | Verified |
| https://github.com/u-boot/u-boot/tree/master/arch/arm/mach-rockchip/rk3576 | `rk3576.c` (SGRF, firewall, IOC writes in `arch_cpu_init`), `Kconfig` (boot mode reg, STIMER base), `syscon_rk3576.c` | GPL-2.0+ | Verified |
| https://github.com/u-boot/u-boot/blob/master/drivers/ram/rockchip/sdram_rk3576.c | 36 lines; `get_info` returns `rockchip_sdram_size(0x26026000 + 0x208)`. No init code. | GPL-2.0+ | Verified |
| https://github.com/u-boot/u-boot/blob/master/drivers/clk/rockchip/clk_rk3576.c and `arch/arm/include/asm/arch-rockchip/cru_rk3576.h` | CRU driver and register struct. PLL id enum includes `DPLL`. | GPL-2.0+ | Verified. `arch-rockchip/grf_rk3576.h` does not exist in mainline (404). |
| https://github.com/rockchip-linux/u-boot/blob/next-dev/arch/arm/include/asm/arch-rockchip/grf_rk3576.h | Register structs for all RK3576 GRFs including `rk3576_ddr_grf_reg` and `rk3576_pmu1_grf_reg` | GPL-2.0+ | Verified |
| https://github.com/rockchip-linux/u-boot/blob/next-dev/arch/arm/mach-rockchip/rk3576/rk3576.c | More base addresses (IOCs, SGRFs, CRUs) | GPL-2.0+ | Verified |
| https://github.com/torvalds/linux/blob/master/drivers/clk/rockchip/clk-rk3576.c | Clock tree. DDR-related gates: `pclk_ddr_root`, `pclk_ddr_mon_ch0/1`, `hclk_ddr_root`, `fclk_ddr_cm0_core`, `clk_ddr_timer*`, `tclk_wdt_ddr` | GPL-2.0+ | Verified. No DDR PLL is modelled; the vendor kernel takes the DDR clock from SCMI (`SCLK_DDR`). |
| https://github.com/rockchip-linux/kernel/blob/develop-6.1/arch/arm64/boot/dts/rockchip/rk3576.dtsi | Vendor dtsi: `dmc` node (`rockchip,rk3576-dmc`, clock `scmi_clk SCLK_DDR`), `dfi@2a000000` | GPL-2.0+ OR MIT | Verified |

### TRM chapter map (from the PDF bookmarks, verified)

Part 1 (39 chapters). Relevant ones:

- Chapter 1 System Overview: 1.1 Address Mapping, 1.2 System Boot.
- Chapter 2 CRU: 2.3.3.3 DDRPLL Introduction, 2.4 CRU registers (title notes
  "register of autocs is internal only, secure register is internal only"),
  2.5 PPLL_CRU, 2.6 SECURE_CRU, 2.7 PMU1_CRU, **2.8 DDR0_CRU, 2.9 DDR1_CRU**,
  2.13.1 PLL Usage (start-up, bypass, P/M/S/K setting guide).
- Chapter 5 GRF: 5.3 PMU0_GRF, 5.4 PMU1_GRF, 5.5 SYS_GRF, **5.9 DDR_GRF**,
  5.10 CENTER_GRF and others.
- Chapter 6 PMU: 6.5.7.1 "VD_DDR power off/on operation".
- Chapter 14 TIMER, 15 WDT, 16 HPTIMER, 33 UART.
- No SGRF or firewall chapter appears in the bookmarks.

Part 2 (26 chapters). **Chapter 7 Dynamic Memory Interface (DMC)**:

- 7.1 Overview, 7.2 Block Diagram, 7.3 Function Description (7.3.1 DDRCTL,
  7.3.2 DDRPHY, 7.3.3 DFI Scramble, 7.3.4 DDR Monitor).
- 7.4 Register Description: 7.4.1-7.4.3 DDRCTL (address mapping, summary,
  detail), 7.4.4-7.4.6 DDRPHY, 7.4.7 DFI Scramble, 7.4.8-7.4.10 DDRMON.
- 7.6 Application Notes: 7.6.1 Quasi Dynamic Registers of DDRCTL,
  7.6.2 2-channel Interleaving LPDDR4/4X Initialization,
  **7.6.3 2-channel Interleaving LPDDR5 Initialization**,
  7.6.4 LPDDR4/4X Training Procedure,
  **7.6.5 LPDDR5 Training Procedure** (7.6.5.1 Command Bus Training,
  7.6.5.2 DQS Clean Procedure, 7.6.5.3 Read DQ Calibration, 7.6.5.4 Write DQ
  Calibration, 7.6.5.5 Periodic Training, 7.6.5.6 DVFS Training),
  7.6.6 DDR Monitor.

The register and application-note pages themselves were not read in this
research; only the bookmarks, the front pages and the 7.1-7.3 overview
pages were.

Facts from the TRM overview pages (text extraction was imperfect, so treat
exact wording as approximate):

- Four blocks make up the DMC: the controller for LPDDR4, LPDDR4X and LPDDR5
  (DDRCTL), the PHY, a DDR monitor and a DFI scrambler. There are two identical
  channels, which can be interleaved; 32 data bits in total, up to 16 GB,
  2 ranks per channel.
- Stated speed: LPDDR4 up to LPDDR4-4266, LPDDR5 up to LPDDR5-4800.
- Frequency ratio 1:2:2 (LPDDR4/4X) or 1:1:2 / 1:1:4 (LPDDR5).
- DDRCTL has 5 AXI ports; 16-bank and BG mode for LPDDR5.
- DDRPHY: a fully digital DLL; the PHY itself does DQS cleaning and read,
  write, DVFS and periodic training.
- Each channel has 2 PLLs for fast frequency change: D0APLL/D0BPLL for
  channel 0, D1APLL/D1BPLL for channel 1, muxed to `clk_phy2x`.
- DDRCTL0 base `0x28000000`, DDRCTL1 base `0x29000000` (7.4.1).
- System boot (Part 1, 1.2): boot ROM is 32 KB at 0; PMU_SRAM 32 KB at
  `0x3FE70000`; SYSTEM_SRAM 512 KB at `0x3FF80000`; a remap field can map
  PMU_SRAM or SYSTEM_SRAM to address 0.

### Base addresses collected from open code

All values below were read in the cited open-source files.

| Block | Address | Source |
|---|---|---|
| Boot ROM | `0x00000000`, 32 KB | TRM Part 1 ch. 1 |
| PMU SRAM | `0x3FE70000`, 32 KB | TF-A `rk3576_def.h` (`PMUSRAM_BASE`), TRM |
| System SRAM | `0x3FF80000`, 512 KB | TF-A (`SRAM_BASE`), U-Boot `CFG_IRAM_BASE`, TRM. Linux dtsi exposes `sram@3ff88000` size `0x78000`. |
| DRAM start | `0x40000000` | U-Boot `CFG_SYS_SDRAM_BASE`, TF-A `RK_DRAM_BASE` |
| UART0 (debug, 1500000 baud) | `0x2AD40000` | U-Boot `generic-rk3576_defconfig` (`CONFIG_DEBUG_UART_BASE`, clock 24 MHz, reg shift 2), Linux dtsi |
| UART1 | `0x27310000` | Linux dtsi, TF-A |
| UART2..UART9 | `0x2AD50000` .. `0x2ADC0000` (step `0x10000`) | Linux dtsi, TF-A |
| CRU | `0x27200000` | TF-A, U-Boot |
| PHP_CRU | `0x27208000` | TF-A |
| SECURE_CRU | `0x27210000` (U-Boot names `RK3576_SCRU_BASE 0x27214000`) | TF-A, U-Boot |
| PMU1_CRU | `0x27220000` | TF-A |
| DDRPHY0_CRU (TRM "DDR0_CRU") | `0x27228000` | TF-A |
| DDRPHY1_CRU (TRM "DDR1_CRU") | `0x27230000` | TF-A |
| PMU0_SGRF / PMU1_SGRF | `0x26000000` / `0x26002000` | TF-A |
| PMU1_SGRF firewall | `0x26003000` | TF-A, U-Boot |
| SYS_SGRF / SYS_SGRF firewall | `0x26004000` / `0x26005000` | TF-A, U-Boot |
| SYS_GRF | `0x2600A000` | Linux dtsi, TF-A |
| **DDR_GRF** | `0x26012000` | TF-A. Not present in the mainline Linux dtsi. |
| CENTER_GRF | `0x26014000` | TF-A |
| PMU0_GRF | `0x26024000` | Linux dtsi, TF-A |
| **PMU1_GRF** | `0x26026000` | Linux dtsi, TF-A, U-Boot |
| PMU1_GRF OS_REG(n) | `0x26026200 + 4*n`, 16 registers | TF-A `PMU1GRF_OS_REG`, Rockchip U-Boot `grf_rk3576.h` |
| PMU0_GRF OS_REG(n) | Rockchip U-Boot struct puts `os_reg[8]` at offset `0x40`; TF-A defines `PMU0GRF_OS_REG(i)` as `i*4` and uses indices 16 and 17. Boot mode register `0x26024040` (U-Boot Kconfig) | The two definitions agree: index 16 is offset `0x40`. |
| PMU0_IOC / PMU1_IOC / TOP_IOC | `0x26040000` / `0x26042000` / `0x26044000` | TF-A (Linux names `0x26040000` "ioc_grf") |
| VCCIO_IOC / VCCIO6_IOC / VCCIO7_IOC | `0x26046000` / `0x2604A000` / `0x2604B000` | TF-A |
| PMU (PMU0/PMU1/PMU2) | `0x27360000` / `0x27370000` / `0x27380000` | TF-A |
| DDR firewall | `0x27F80000` (`FIREWALL_DDR_BASE`; also `FW_CCI2DDR`), `0x27F90000` center2ddr, `0x27FA0000` sysmem, `0x27FB0000` vop2ddr | TF-A |
| **DDRCTL0 / DDRCTL1** | `0x28000000` / `0x29000000` (16 MB apart) | TF-A, TRM 7.4.1 |
| DDR monitor 0 / 1 | `0x2A000000` / `0x2A010000` | TF-A, Linux `rockchip-dfi` (stride `0x10000`) |
| **DDRPHY0 / DDRPHY1** | `0x2A020000` / `0x2A030000` | TF-A |
| HWLP0 / HWLP1 | `0x2A060000` / `0x2A070000` | TF-A (used in DDR low-power save/restore) |
| Secure timers STIMER0 / STIMER1 | `0x2A4A0000` / `0x2A4B0000` | TF-A |
| Secure watchdog | `0x2A4C0000` | TF-A |
| HPTIMER (U-Boot `ROCKCHIP_STIMER_BASE`) | `0x27400000` | U-Boot Kconfig, TF-A |
| PMU timer / PMU watchdog | `0x27350000` / `0x27340000` | TF-A |
| Non-secure timers | `0x2ACC0000`, `0x2ACD0000` | Linux dtsi, TF-A |
| Non-secure watchdog | `0x2ACE0000` | Linux dtsi, TF-A |
| OTP (non-secure) | `0x2A580000` | Linux dtsi, TF-A |
| GPIO0 | `0x27320000` | TF-A |

Other facts from open code:

- Rockchip U-Boot `struct rk3576_ddr_grf_reg`: `cha_con[20]` at 0x000,
  `chb_con[20]` at 0x100, `cha_status[12]` at 0x200, `chb_status[12]` at 0x300,
  `cha_phy_con` 0x530, `chb_phy_con` 0x534, `cha_phy_status` 0x538,
  `chb_phy_status` 0x53c, `common_con[6]` at 0x540, `status` at 0x580.
- TF-A `drivers/dmc/suspend.c` and `dmc_rk3576.h` name: DDRPHY `LP_CON0`
  (0x0018; bits `DS_IO_PD`, `PCL_PD`, `DQS_ENABLE`, `WCK_ENABLE`,
  `CTRL_DQS_DRV_OFF`, `CTRL_SCHEDULER_EN`), DDRPHY `DFI_LP_CON0` (0x0e04),
  DDRCTL `STAT` (0x10014; operating mode and self-refresh state fields),
  `PWRCTL` (0x10180), `CLKGATECTL` (0x1018c), and comments describing some
  DDR_GRF_CHA_CON0/1/6 and PHY_CON0 fields (clock-gate enables, `rd_lat_delay`,
  `wr_lat_delay`).
- TF-A `soc.h`: `DDRCRU_MODE_CON` 0x280, `DDRCRU_CLKSEL_CON(i)` 0x300+4i,
  `DDRCRU_CLKGATE_CON(i)` 0x800+4i, `DDRCRU_SOFTRST_CON(i)` 0xa00+4i.
- TF-A `pmu.h`: `PMU0_DDR_RET_CON`, `PMU1_DDR_PWR_CON`, `PMU1_DDR_AXIPWR_CON`
  and bit names such as `pmu_ddr_sref_c_en`, `pmu_ddr_ioret_en`,
  `pmu_ddr_rstiov_en`, `pmu_ddr_gating_c_en`.
- Mainline U-Boot `rk3576.c` `arch_cpu_init()` shows what SPL does after the
  TPL: sets firewall/SGRF master-domain registers so non-secure masters can
  access DRAM and peripherals. Whether the TPL must also program the DDR
  firewall is not established from open sources.

## 2. Whose DDR controller and PHY IP

| Evidence | What it shows | Confidence |
|---|---|---|
| TRM Part 2 ch. 7 overview (see section 1) | Names the blocks only "DDRCTL" and "DDRPHY". The words Synopsys, DesignWare, uMCTL, Cadence, Samsung, Innosilicon do not occur on the 7.1-7.3 pages read. | Verified for those pages only |
| TRM 7.4.2 first register name `DDRCTL_DRAMSET1TMG0`; TF-A register names `PWRCTL`, `STAT`, `CLKGATECTL` at 0x10000+; TF-A macro `UMCTL_BASE_CH` | The names follow Synopsys DesignWare DDR controller naming (older uMCTL2 uses `DRAMTMG0`, `PWRCTL` at 0x30, `STAT` at 0x4, as seen in STM32MP1 and Microchip headers). The 0x10000 block layout differs from uMCTL2, so this is a newer generation. | Inference from naming; no primary source names the vendor |
| U-Boot RFC cover letter (section 4) | States "Synopsys uMCTL2 DDRCTL and Synopsys LPDDR4/4X/5 combo PHY" | Author's claim, no evidence given; the same RFC contains an address statement that contradicts `rkbin` (section 5) |
| TF-A DDRPHY register names `LP_CON0`, `DFI_LP_CON0`; RFC lists PHY register groups GNR, CAL, LP, MDLL, ZQ, DVFS, CBT, SCHD_TRAIN, WCK2CKSYNC | These are not Synopsys PHY utility block names. A coreboot Exynos7 patch (https://mail.coreboot.org/pipermail/coreboot-gerrit/2016-May/044991.html) also has an `LP_CON0` PHY register, which is a weak hint only. | PHY vendor: **unknown** |
| Hacker News comment (https://news.ycombinator.com/item?id=50685656) | A commenter says Rockchip pairs third-party controllers, often Synopsys, with PHYs from Innosilicon or its own; RK3399 used Cadence Denali | Unverified opinion. RK3399 Denali is confirmed by `denali_ctl` / `denali_phy` names in U-Boot `sdram_rk3399.c`. |

Conclusion: controller is probably a Synopsys DesignWare DDR controller of the
LPDDR5 generation, not confirmed. PHY vendor is not established. For the
trainer this matters less than it seems, because the TRM documents both
register sets directly.

## 3. Open DDR init code for Rockchip SoCs

Mainline U-Boot `drivers/ram/rockchip/` (https://github.com/u-boot/u-boot/tree/master/drivers/ram/rockchip), all verified by fetching:

| File | Lines | Memory types named in file | Licence | Notes |
|---|---|---|---|---|
| `sdram_rk3399.c` | 3202 | DDR3, LPDDR2, LPDDR3, LPDDR4 | GPL-2.0+ OR BSD-3-Clause | Cadence Denali controller and PHY; register values come from `.inc` tables |
| `sdram_rv1126.c` | 3550 | DDR3, DDR4, LPDDR2, LPDDR3, LPDDR4 | GPL-2.0 | Uses `sdram_pctl_px30.c`; per-frequency `.inc` tables; "loader_params" header; multiple FSPs. Newest fully open Rockchip trainer. |
| `sdram_px30.c` + `sdram_pctl_px30.c` + `sdram_phy_px30.c` | 761 + 205 + 205 | DDR3, DDR4, LPDDR2, LPDDR3 | GPL-2.0 | Controller with uMCTL2-style register names; shared by RK3328 and RV1126 (pctl) |
| `sdram_rk3328.c` | 621 | DDR4, LPDDR3 (and DDR3) | GPL-2.0+ OR BSD-3-Clause | |
| `sdram_rk3288.c` | 1131 | DDR2, DDR3, LPDDR2, LPDDR3 | GPL-2.0+ OR BSD-3-Clause | |
| `sdram_rk322x.c`, `sdram_rk3188.c`, `sdram_rk3066.c`, `dmc-rk3368.c` | 854, 961, 891, 1004 | DDR2/DDR3/LPDDR2/LPDDR3 | GPL-2.0+ OR BSD-3-Clause (rk3368: GPL-2.0) | |
| `sdram_common.c` | 444 | up to LPDDR4 | GPL-2.0 | Capacity detection, OS_REG encoding helpers |
| `sdram_rk3308.c`, `sdram_rk3128.c`, `sdram_rk3506.c`, `sdram_rk3528.c`, `sdram_rk3568.c`, `sdram_rk3576.c`, `sdram_rk3588.c` | 36-58 each | none | GPL-2.0+ | **Size readers only.** No init. |

Rockchip's own U-Boot, branch `next-dev`
(https://github.com/rockchip-linux/u-boot/tree/next-dev/drivers/ram/rockchip), verified:

| File | Content |
|---|---|
| `sdram_rk3576.c`, `sdram_rv1126b.c` | 13-line stub: `sdram_init()` returns -1 under `CONFIG_TPL_BUILD` |
| `sdram_rk3588.c`, `sdram_rk3568.c`, `sdram_rk3562.c`, `sdram_rk3528.c`, `sdram_rk3506.c`, `sdram_rv1103b.c`, `sdram_rv1106.c` | Stubs of the same kind (157-641 bytes) |
| `sdram_rv1126.c` (107 kB), `sdram_rk3399.c` (94 kB), `sdram_px30.c`, `sdram_rk3328.c`, `sdram_rk3308.c`, `sdram_rv1108*.c`, `sdram_rk3288.c`, older | Full source, GPL-2.0 or GPL-2.0+ |
| `rockchip_dmc.c`, `dmc_fsp.c` | U-Boot-proper helpers (not TPL) |
| `arch/arm/include/asm/arch-rockchip/sdram_common.h` (17 kB) | Layout of the parameter header the closed DDR binaries use (`sdram_head_info_index_v2/v4/v6` with `lp5_index`, `ddr5_index`, `lp4x_index`, skew and dq-map indexes; `struct lp4_info`, `global_info` etc.). GPL-2.0+. Useful to understand `ddrbin_param.txt`. |
| `sdram_rk3568.h` | 58 lines of constants only |

Answers:

- **Any open LPDDR5 code for Rockchip?** No. The `LPDDR5 = 9` and `DDR5 = 10`
  type codes exist in `sdram.h`, and `rockchip_sdram_size()` has an LPDDR5
  branch, but there is no LPDDR5 init or training code anywhere in either tree.
- **Closest relative to RK3576?** By code structure: RV1126 (`sdram_rv1126.c`),
  because it is the newest Rockchip-written trainer, supports LPDDR4 with
  multiple frequency set points and uses the same `sdram_common` and OS_REG
  conventions. By hardware: RK3588, which is equally closed. RV1126's PHY
  (`sdram_phy_rv1126.h`, numbered `PHY_REGx` registers) is a different design
  from the RK3576 PHY, and its controller is the older uMCTL2 register layout.
- **Nothing newer is open**: rk3506, rk3528, rk3562, rk3568, rk3576, rk3588,
  rv1103b, rv1106, rv1126b are all stubs in both trees.

## 4. Existing open RK3588 / RK3576 DDR efforts and Rockchip's public hints

### Efforts

| URL | Content | Licence | Provenance and confidence |
|---|---|---|---|
| https://patchwork.ozlabs.org/project/uboot/list/?series=505758 | "[RFC PATCH v1 00/14] arm: rockchip: rk3576: BLOB-free TPL DRAM init", posted 2026-05-25. Adds `sdram_pctl_rk3576.h` (303 lines), `sdram_phy_rk3576.h` (363), `sdram_rk3576.h` (235), `sdram_rk3576.c` (655) and two `.inc` tables. Names ArmSoM Sige5 as test board. | GPL-2.0+ (U-Boot) | Verified (cover letter and commit messages read; the register headers and driver body were **not read in detail**). Derived from the TRM according to the commit messages, which cite TRM Part 2 sections 7.3.1, 7.4.3 (pp. 585-800), 7.4.6 (pp. 808-980), 7.6.2 (LPDDR4, 37 steps), 7.6.3 (LPDDR5, 42 steps), 7.6.4-7.6.5. Not derived from blob disassembly. Author states: timing tables are TRM reset defaults and "NOT correct"; "Not compile-tested on real hardware yet"; LPDDR5 MR values not calculated; PHY Vref/ODT left at reset. Maintainer reply (2026-05-25) asks to keep it TPL-only and simple, drop OF_PLATDATA and DT additions, restore replaced copyright notices, and wait for the RK3568 series. Author reply (2026-06-24) says the series is held until it trains DRAM and the RK3568 series settles. **Treat as unproven.** |
| https://github.com/OpenHorse/rk3576-dram-init | Companion repository: patch series v1, v2, v3; `docs/rk3576-ddr-research.md`, `docs/rkbin-param-gap-analysis.md`; `tools/ddr-extract/`. Last push 2026-07-03. README states the driver "does not yet bring up DRAM on real hardware". | GPL-2.0 | Verified (README and the first 40 lines of `tools/ddr-extract/README.md` read). The driver is TRM-derived. `tools/ddr-extract` reads the parameter block of the Rockchip blob with `ddrbin_tool.py`; the repo says no blob-derived data is committed. `docs/*.md` and the patches were **not read in detail**; the gap-analysis document is by its description derived from blob parameter values, so treat it as **blob-data-derived, not read**. |
| U-Boot mailing list, 2026-05-17, found by its subject in https://patchwork.ozlabs.org/project/uboot/list/ | "[PATCH RFC 00/18] rockchip: rk3568: add DRAM controller driver and initialize DRAM at TPL stage", 2026-05-17. `sdram_rk3568.c` +4384 lines, PHY headers, 20 `.inc` tables. Tested by the author on RK3568 with 4 GB LPDDR4. Reuses `sdram_pctl_px30`. | GPL-2.0+ | Verified (cover letter). Provenance is not stated in the cover letter; header comments cite the RK3568 and RK3562 TRMs and carry Rockchip and Edgeble copyright lines from the RV1126 driver. Different controller generation and PHY from RK3576, LPDDR4 only. Useful as a model of how upstream wants a TPL DRAM driver structured. |
| https://github.com/ARM-software/arm-trusted-firmware/tree/master/plat/rockchip/rk3576 | Upstream TF-A BL31 for RK3576: `rk3576_def.h`, `drivers/dmc/{dmc_rk3576.h,suspend.c}`, `drivers/pmu`, `drivers/secure/firewall.{c,h}`, `drivers/soc`, `scmi/rk3576_clk.c` | BSD-3-Clause, (c) 2025 Rockchip | Verified. See section 1 for the register names it exposes. No self-refresh entry sequence beyond low-power enable save/restore. |
| https://www.collabora.com/news-and-blog/blog/2024/02/21/almost-a-fully-open-source-boot-chain-for-rockchips-rk3588/ | States the DDR training blob is the remaining closed piece for RK3588 | Blog | Verified. No plan or code. |
| https://news.ycombinator.com/item?id=50685656 | A commenter says they use open-source DDR training code for Rockchip SoCs from RV1103/6 to RK3588 and that the RK3588 TRM has about 500 pages on the controller | Forum | Unverified claim. No repository was found by searching. If such code exists its provenance is unknown. |
| https://forum.radxa.com/t/rkddr-a-rockchip-ddr-editor/26808 | "Rkddr: a rockchip ddr editor" (tool that edits parameters inside the DDR blob) | Unknown | **Blob-format-derived, not read in detail.** |
| https://github.com/petabyt/rk | Bare-metal RK3588 project; search summary says it still depends on Rockchip's DDR image | Unknown | Unverified, not read |
| coreboot `src/soc/rockchip/` (https://github.com/coreboot/coreboot/tree/main/src/soc/rockchip) | Only `rk3288` and `rk3399` (each with `sdram.c`) | GPL-2.0-only | Verified via tree listing. No RK35xx. |
| barebox `arch/arm/mach-rockchip/` (https://github.com/barebox/barebox/tree/master/arch/arm/mach-rockchip) | `rk3576.c`, `dmc.c`. `dmc.c` decodes PMU GRF OS_REG2/3 (`0x208`/`0x20c`) for rk3576 to get RAM size. No DDR init. | GPL-2.0+ | Verified |
| U-Boot `doc/board/rockchip/rockchip.rst` | Documents building RK3576 boards with `ROCKCHIP_TPL=rkbin/bin/rk35/rk3576_ddr_lp4_2112MHz_lp5_2736MHz_*.bin` | GPL-2.0+ | Verified |

### rkbin public text files

Repository: https://github.com/rockchip-linux/rkbin. Only text files were
fetched individually; the repository was not cloned and no binary was
downloaded.

| File | Content | Confidence |
|---|---|---|
| `RKBOOT/RK3576MINIALL.ini` | Loader packaging description. See section 5. | Verified |
| `doc/release/RK3576_EN.md` | Release notes for all rk3576 binaries | Verified |
| `tools/ddrbin_param.txt` | 777-line template of every parameter name the tool can set | Verified |
| `tools/ddrbin_tool_user_guide.txt` | 574-line explanation of the parameters | Verified (first 330 lines read) |
| `tools/ddrbin_tool.py` | Python source, "(C) 2024 Rockchip", no SPDX line. Patches or dumps the parameter block of a DDR binary. | Only the first 30 lines were read. It describes the blob's parameter layout; **not read further**. |
| `specific/Rockchip_Specific_PCB_Template_and_DDR_bin_Configuration_Table.md` | Not read in detail; no RK3576 match found by grep | Verified exists |

DDR binary names for RK3576 (current): `rk3576_ddr_lp4_2112MHz_lp5_2736MHz_v1.13.bin`
plus `_ultra`, `_eyescan`, `_mos`, `_ultra_mos` variants, and
`specific/rk3576/rk3576_ddr_lp4_1560MHz_lp5_1968MHz_full_space_test_v1.13.bin`.

Hints from the RK3576 release notes about what the closed trainer does
(wording from the notes):

- v1.13 (2026-04-29): "Optimize LPDDR5 CA vref configuration process"; "Fix
  derate mr4 TUF usage logic"; "Correct the tpbr2pbr configuration for Micron
  LPDDR5 Y5BP"; fix for LPDDR5 capacities that are multiples of 3.
- v1.10 (2025-06-26): "Add LPDDR5 master die check"; "Add LPDDR4(X) RZQI
  check"; "Fix refresh_margin" (LPDDR5 unstable at high temperature at some
  frequencies).
- v1.07 (2024-09-26): "Fix rd_dqs_vref_training" (results unreasonable on a few
  chips); LPDDR5 "ultra suspend" resume fix.
- v1.05 / v1.04 (2024): fix for "some LPDDR5 read eye skewed to the left";
  "Improve LPDDR5 534MHz high temperature stability"; eyescan binary added;
  fix for probabilistic failure to detect LPDDR4(X) CS1.
- v1.03 (2024-04-16): default LPDDR5 frequency changed to 2736 MHz; the kernel
  dmc OPP table must match.
- v1.00 SPL note: "BootROM load ddr.bin fail in SD card" fixed.

LPDDR5-related parameter names in `ddrbin_param.txt` (all are blank in the
template; **default values for RK3576 are not published as text**, they live
inside the binary):

- Global: `start tag=0x12345678`, `lp5_freq`, `uart id`, `uart iomux`,
  `uart baudrate`, `sr_idle`, `pd_idle`, `first scan channel`, `channel mask`,
  `stride type`, `standby_idle`, `dis_noc_probe_suspend`, `ext_temp_ref`,
  `link_ecc_en`, `per_bank_ref_en`, `derate_en`, `auto_precharge_en`,
  `res_space_remap_all`, `res_space_remap_portion`, `rd_vref_scan_en`,
  `wr_vref_scan_en`, `eye_2d_scan_en`, `dis_train_print`, `ssmod_downspread`,
  `ssmod_div`, `ssmod_spread`, `ddr_2t`, `pstore_base_addr`, `pstore_buf_size`,
  `uboot_log_en`, `atf_log_en`, `optee_log_en`, `spl_log_en`, `tpl_log_en`,
  `lp5_vdd2_rail`, `zq_check`, `periodic_interval`, `trfc_mode`,
  `first_init_dram_type`, `dfs_disable`, `pageclose`, `boot_fsp`.
- Frequencies: `lp5_f1_freq_mhz` .. `lp5_f5_freq_mhz` (with `lp5_freq` as f0).
- Drive strength: `phy_lp5_dq_drv_when_odten_ohm`, `phy_lp5_ca_drv_when_odten_ohm`,
  `phy_lp5_clk_drv_when_odten_ohm`, `lp5_dq_drv_when_odten_ohm`, and the same
  four with `odtoff`; `phy_lp5_cs_drv_odten`, `phy_lp5_cs_drv_odtoff`;
  `lp5_drv_pu_cal_odten`, `lp5_drv_pu_cal_odtoff`;
  `phy_lp5_drv_pull_dn_en_odten`, `phy_lp5_drv_pull_dn_en_odtoff`.
- ODT: `phy_lp5_odt_ohm`, `lp5_odt_ohm`, `lp5_ca_odt_ohm`, `lp5x_cs_odt_ohm`,
  `lp5_wck_odt`, `lp5_wck_odt_en_freq`, `lp5_odte_ck`, `lp5_odte_cs_en`,
  `lp5_odtd_ca_en`, `lp5_nt_odt`, `phy_lp5_odten_freq_mhz`,
  `lp5_dq_odten_freq_mhz`, `lp5_ca_odten_freq_mhz`.
- Slew rate and clock phase: `phy_lp5_dq_sr_when_odten`, `phy_lp5_ca_sr_when_odten`,
  `phy_lp5_clk_sr_when_odten`, `phy_lp5_clk_compensate_phase_odten_ps`, and the
  same with `odtoff`.
- Vref: `phy_lp5_dq_vref_when_odten`, `lp5_dq_vref_when_odten`,
  `lp5_ca_vref_when_odten`, the same three with `odtoff`;
  `lp5_read_train_vref_offset_mv`, `lp5_read_train_vref_offset_en_freq_mhz`,
  `lp5_write_train_vref_offset_mv`, `lp5_write_train_vref_offset_en_freq_mhz`;
  `phy_lp5_vref0_l_mv`, `phy_lp5_vref0_h_mv`, `phy_lp5_vref1_l_mv`,
  `phy_lp5_vref1_h_mv`; `phy_lp5_dfe_en_freq_mhz`.
- DBI: `lp5_dbi_rd`, `lp5_dbi_wr`.
- Masks: `lp5_ch_mask0/1`, `lp5_bank_mask0..3`, `lp5_rank_mask0/1`.
- CA skew: `lp5_skew_freq_mhz`, `lp5_ca0_a_skew` .. `lp5_ca6_a_skew`,
  `lp5_ckn_a_skew`, `lp5_ckp_a_skew`, `lp5_cs0_a_skew`, `lp5_cs1_a_skew`, the
  same for `_b`, and `lp5_resetn_skew`.
- Board template and pin swap: `lp5_5x_template_available`,
  `lp5_5x_template_quad_channel`, `lp5_5x_template_pcb_layer`,
  `lp5_5x_template_dram_ball`, `lp5_5x_template_max_rank`,
  `lp5_5x_ca_swap_cha_a0..a5`, `lp5_5x_ca_swap_chb_a0..a5`,
  `lp5_5x_byte0_swap..byte3_swap`, `lp5_5x_byteN_dqM_swap` for N=0..7, M=0..7.

From the user guide (verified):

- `first_init_dram_type` codes: 0 DDR4, 2 DDR2, 3 DDR3, 5 LPDDR2, 6 LPDDR3,
  7 LPDDR4, 8 LPDDR4X, 9 LPDDR5, 10 DDR5 (same codes as `sdram.h`).
- `uart baudrate` is 115200 or 1500000; `uart id` 0xf disables the UART.
- `lp5_vdd2_rail`: 0 = dual VDD2 rail (1.05 V and 0.9 V), 1 = single rail
  (1.05 V). Supported on RK3576 from V1.13.
- `zq check` supported on RK3576 from V1.11.
- `boot_fsp` selects which FSP frequency the system boots at.
- `periodic_interval`: 0 disables periodic training; unit 100 ms.
- The binary initialises the frequencies in order f1, f2, f3, then f0, and
  boots at f0; the kernel dmc OPP table must list the same frequencies.
- RK3576 is absent from the guide's per-platform support table and frequency
  table (RK3588 lists LP5 400-2750 MHz). So which parameters the tool can
  change for RK3576 is not documented.

## 5. Boot ROM hand-over and what later stages expect

| URL | Content | Licence | Confidence |
|---|---|---|---|
| https://github.com/rockchip-linux/rkbin/blob/master/RKBOOT/RK3576MINIALL.ini | `[CODE471_OPTION] Path1=...rk3576_ddr_...bin`, `Sleep=1`; `[CODE472_OPTION] Path1=...usbplug...`; `[LOADER_OPTION]` LOADER1=FlashBoost (`rk3576_boost`), LOADER2=FlashData (the DDR bin), LOADER3=FlashBoot (SPL); `[LOADER1_PARAM] LOAD_ADDR=0x3FFC0000`; `[LOADER2_PARAM] LOAD_ADDR=0x3FF81000`; `NEWIDB=true`, `ALIGN=8`, `471_RC4_OFF=true`, `RC4_OFF=true`, `CRC_OFF=true`; `[BOOT1_PARAM] WORD_2=0x100` | rkbin licence | Verified |
| https://github.com/u-boot/u-boot/blob/master/tools/rkcommon.c | `spl_infos[]`: `{ "rk3576", "RK35", 0x80000 - 0x1000, false, RK_HEADER_V2 }`. V2 header: magic `0x534E4B52` ("RKNS"), `size_and_nimage = (2 << 16) + 384`, `boot_flag` = SHA-256, up to 4 `image_entry` (size in 512-byte sectors and sector offset, `address = 0xFFFFFFFF`, counter, SHA-256 hash), header hash. First image starts at sector 4 (0x800). Sizes aligned to 2048 bytes. | GPL-2.0+ | Verified |
| https://github.com/u-boot/u-boot/blob/master/arch/arm/dts/rockchip-u-boot.dtsi | `idbloader.img` = `mkimage -n rk3576 -T rksd` over (external TPL or `u-boot-tpl`) + `u-boot-spl`. With `CONFIG_ROCKCHIP_MASKROM_IMAGE`: `u-boot-rockchip-usb471.bin` = the TPL alone, `u-boot-rockchip-usb472.bin` = SPL + payload. | GPL-2.0+ | Verified |
| https://github.com/u-boot/u-boot/blob/master/arch/arm/mach-rockchip/bootrom.c and `arch-rockchip/boot0.h` | All Rockchip boot ROMs enter with a valid stack pointer; context is saved with `setjmp`; returning 0 tells the boot ROM to load the next stage; a non-zero return enters download mode. `boot0.h` reserves the first 4 bytes of the image for the tag. `BROM_BOOTSOURCE_ID_ADDR = CFG_IRAM_BASE + 0x10`. | GPL-2.0+ | Verified |
| https://github.com/u-boot/u-boot/blob/master/arch/arm/mach-rockchip/Kconfig | `SPL_TEXT_BASE` default `0x40000000` for RK3576 (SPL runs from DRAM, so DRAM must work when the TPL returns); `ROCKCHIP_RK3576` implies `ROCKCHIP_EXTERNAL_TPL` | GPL-2.0+ | Verified |
| https://github.com/rockchip-linux/rkdeveloptool | `main.cpp` handles `0x471` / `0x472` requests | GPL-2.0 | Verified (grep only) |
| https://github.com/u-boot/u-boot/blob/master/arch/arm/include/asm/arch-rockchip/sdram.h and `sdram_common.h` | `sys_reg2` / `sys_reg3` bit layout and `SYS_REG_ENC_*` / `SYS_REG_DEC_*` macros; `DDR_SYS_REG_VERSION 2` | GPL-2.0+ | Verified |
| https://github.com/u-boot/u-boot/blob/master/arch/arm/mach-rockchip/sdram.c | `rockchip_sdram_size()` reads `reg` and `reg + 4`; ATAG parser | GPL-2.0+ | Verified |
| https://github.com/rockchip-linux/u-boot/blob/next-dev/arch/arm/include/asm/arch-rockchip/rk_atags.h | Full list of ATAG types and structs | GPL-2.0+ | Verified |
| https://github.com/torvalds/linux/blob/master/include/soc/rockchip/rk3588_grf.h and `drivers/devfreq/event/rockchip-dfi.c` | Kernel's view of OS_REG2/3/4/6 (used for RK3576 too: `rk3576_variant.init = rk3588_dfi_init`) | GPL-2.0+ | Verified |

Facts:

- **Load address of the 0x471 stage: `0x3FF81000`** (from the `.ini`;
  "FlashData" is the DDR binary). `0x3FFC0000` is the load address of the
  "boost" loader (LOADER1). The U-Boot RFC of section 4 describes these the
  other way round ("boost stub (0x3ff81000)", "SPL load address (0x3ffc0000)",
  `TPL_TEXT_BASE = 0x3ff82000`); that does not match the `.ini`.
- **Tag**: U-Boot associates "RK35" with rk3576. In the V2 branch of
  `rkcommon_set_header()` the tag is not written into the image by `mkimage`
  (only the V1 branch copies it). Whether the RK3576 boot ROM checks the first
  4 bytes of the 0x471 payload is **not established** from open sources.
  U-Boot's own TPL builds keep 4 reserved bytes at the start either way.
- **Entry**: execution starts in SRAM at the load address (after the 4-byte
  slot, per `boot0.h`), AArch64, with the boot ROM's stack. Exception level
  and exact register state at entry are not documented in the open sources
  read.
- **Return**: return 0 to the boot ROM to load the next stage.
- **Size limit**: `0x80000 - 0x1000` bytes for the first stage (U-Boot). The
  SRAM is 512 KB at `0x3FF80000`.
- **`WORD_2=0x100` in `[BOOT1_PARAM]`** and the `Sleep=1` after 0x471 are
  packaging parameters whose meaning is not documented in text.

What later stages read:

- **PMU1_GRF OS_REG2 (`0x26026208`) and OS_REG3 (`0x2602620c`)**: read by
  mainline U-Boot (`sdram_rk3576.c`), barebox, TF-A (`dmc_save` reads the
  channel count from OS_REG2) and Linux `rockchip-dfi`.
  - `sys_reg2`: [31] row_3_4_ch1, [30] row_3_4_ch0, [29:28] chinfo, [27]
    rank_ch1, [26:25] cs0_col_ch1, [24] bk_ch1, [23:22] cs0_row_ch1 low,
    [21:20] cs1_row_ch1 low, [19:18] bw_ch1, [17:16] dbw_ch1, [15:13] ddrtype
    low bits, [12] channel count - 1, [11] rank_ch0 low, [10:9] cs0_col_ch0,
    [8] bk_ch0, [7:6] cs0_row_ch0 low, [5:4] cs1_row_ch0 low, [3:2] bw_ch0,
    [1:0] dbw_ch0.
  - `sys_reg3`: [31:28] version, [16] cs3_delta_row, [15] cs2_delta_row, [14]
    rank_ch0 high, [13:12] ddrtype high bits, [7] cs0_row_ch1 high, [6]
    cs1_row_ch1 high, [5] cs0_row_ch0 high, [4] cs1_row_ch0 high, [3:2]
    cs1_col_ch1, [1:0] cs1_col_ch0.
  - DDR type codes: DDR4 0, DDR3 3, LPDDR2 5, LPDDR3 6, LPDDR4 7, LPDDR4X 8,
    LPDDR5 9, DDR5 10. LPDDR5 = 9 needs the high bits in `sys_reg3[13:12]`,
    which Linux only uses when the version field is >= 3.
- **OS_REG4 (`0x210`) and OS_REG6 (`0x218`)**: Linux `rockchip-dfi` reads
  OS_REG4 for bus width and channel info of channels 2 and 3, and for LPDDR5
  reads OS_REG6 bit 0 (CKR: 0 = 2:1, 1 = 4:1) and bits [2:1] (LPDDR5 bank
  mode). The full layout of OS_REG4-6 is not documented in open code.
- **ATAGs**: base `CFG_SYS_SDRAM_BASE + 0x200000 - 0x2000` = `0x401FE000`,
  8 KB. Each tag: `u32 size` (in 32-bit words, header included), `u32 magic`,
  data. Mainline U-Boot only needs `ATAG_DDR_MEM` (`0x54410052`):
  `u32 count; u32 version; u64 bank[20]; u32 flags; u32 data[2]; u32 hash;`
  where `bank[]` holds `count` base addresses followed by `count` sizes, and
  `hash` is a "js_hash" (seed `0x47C6A7E6`) over the tag data. If no valid tag
  is found U-Boot falls back to the OS_REG size and reserves the first 2 MB.
  Rockchip's U-Boot defines more tags the vendor DDR binary can write:
  `ATAG_CORE 0x54410001`, `ATAG_SERIAL 0x54410050`, `ATAG_BOOTDEV 0x54410051`,
  `ATAG_TOS_MEM 0x54410053`, `ATAG_RAM_PARTITION 0x54410054`,
  `ATAG_ATF_MEM 0x54410055`, `ATAG_PUB_KEY 0x54410056`,
  `ATAG_SOC_INFO 0x54410057`, `ATAG_BOOT1_PARAM 0x54410058`,
  `ATAG_PSTORE 0x54410059`, `ATAG_FWVER 0x5441005a`, `ATAG_CONSOLE 0x5441005b`,
  `ATAG_MOS 0x5441005c`. Which of these the vendor SPL, vendor BL31 or OP-TEE
  require was not checked.
- **TF-A**: upstream BL31 reads `PMU0_GRF OS_REG(17)` for a warm-boot magic
  (`0x76543210`), uses `PMU0_GRF OS_REG(16)` (= `0x26024040`, the boot-mode
  register) and passes boot-mode requests to the boot ROM through
  `PMU1_GRF OS_REG(0)`. It reserves a "DDR share memory" region at
  `0x40100000`, 64 KB. Runtime DDR frequency scaling goes through SCMI/SIP
  into the vendor BL31; upstream BL31 has no DDR frequency code.

## 6. Public LPDDR5 knowledge

### DRAM datasheets and standards

| URL | Content | Licence | Confidence |
|---|---|---|---|
| https://www.uttc.com.tw/wp-content/uploads/2026/02/H58G56CK8BX146_Rev1.0-3.pdf | SK hynix H58G56CK8BX146, "4GB LPDDR5x", 315-ball, Rev 1.0 (Mar 2024), 619 pages, 15 MB. Contains: 4.1 Power-up, Initialization and Power-off Procedure (4.1.1 Voltage Ramp and Device Initialization, 4.1.3 Reset Initialization with Stable Power); 4.2.1 ZQ Calibration; 4.2.2 Command Bus Training (modes 1 and 2, with and without DVFSQ); 4.2.3 CA VREF Training; 4.2.4 DQ VREF Training; 4.2.5 WCK2CK Leveling; duty-cycle adjuster sections; 4.2.9 Read DQ Calibration; 4.2.10 WCK-DQ Training; 4.2.11 RDQS Toggle Mode; 4.2.12 Enhanced RDQS Training Mode; 4.2.14 Rx Offset Calibration Training; 6 Mode Register Definition (LPDDR5 and LPDDR5X assignment tables and per-register definitions); 7.1 Command Truth Table; 7.2 WCK2CK Synchronization; read/write preamble and timing. | Pages marked "SK hynix Confidential". Hosted publicly by a distributor. No open licence. | Verified: downloaded without login, converted to text, section headings read. Details not studied. |
| https://www.szrayson.com/static/upload/file/20240719/1721368769839452.pdf | Rayson RS768M32LG5D2FDB / RS1536M32LG5D4FDB LPDDR5 datasheet Rev 1.1 (2024-07-18). Short. Product-specific mode register contents only; MR5 listed as "1111 1111b : Micron"; refers to "General LPDDR5 Specifications 1" for the rest. | Front page says the information must be kept confidential and not posted; hosted on the vendor's own public site | Verified |
| https://mm.digikey.com/Volume0/opasdata/d220001/medias/docus/8885/441b-y31m-qdp-8dp-auto-lpddr5.pdf | Micron MT62F512M64D4 / MT62F1G64D8 automotive LPDDR5, 19 pages. Features, package, product-specific MR values. Refers to "General LPDDR5/LPDDR5X Specifications 1: Mode Registers", "2: AC/DC and Interface Specifications", "3: Features and Functionalities". | Marked "Micron Confidential and Proprietary"; hosted by a distributor | Verified |
| https://mm.digikey.com/Volume0/opasdata/d220001/medias/docus/8885/315b-441b-561b-y52q-sdp-ddp-lpddr5x.pdf, https://mm.digikey.com/Volume0/opasdata/d220001/medias/docus/7182/MT62F512M32D1.pdf, https://www.farnell.com/datasheets/4796116.pdf, https://www.farnell.com/datasheets/4530575.pdf | Further Micron LPDDR5/5X product datasheets (0.36-1.5 MB) | Micron | Reachable as PDF (verified); content not read. By size they are addenda of the same kind. |
| https://www.uttc.com.tw/wp-content/uploads/2026/01/43-46LQ16512B.pdf | ISSI IS43/46LQ16512B. **This is LPDDR4/LPDDR4X, not LPDDR5** (a search result mislabelled it). 2.6 MB. | ISSI | Verified. Not useful for LPDDR5. |
| https://www.jedec.org/standards-documents/docs/jesd209-5c | JEDEC JESD209-5 page | JEDEC | Fetch returned HTTP 403; price and access conditions not verified |

Manufacturer ID:

- Linux `drivers/memory/jedec_ddr.h` (GPL-2.0-only, verified):
  `LPDDR2_MANID_SAMSUNG 1`, `ELPIDA 3`, `NANYA 5`, `HYNIX 6`, `WINBOND 8`,
  `MICRON 255`. So **0x06 = Hynix is confirmed for the LPDDR2 table.**
- The SK hynix LPDDR5 datasheet lists MR5 (05H, read-only) as "LPDDR5
  Manufacturer ID ... See JEP166, LPDDR5 Manufacturer ID Codes". JEP166 covers
  LPDDR through LPDDR5 according to its catalogue title (unverified, search
  result). The Rayson datasheet shows 0xFF = Micron for LPDDR5, which matches
  the LPDDR2 table.
- Linux `Documentation/devicetree/bindings/memory-controllers/ddr/jedec,sdram-props.yaml`
  (verified): compatible strings of the form `lpddrX-YY,ZZZZ` where YY is the
  manufacturer ID from MR5 and ZZZZ the revision ID from MR6 and MR7.

### Open implementations for other vendors (algorithm references)

| URL | Content | Licence | Confidence and relevance |
|---|---|---|---|
| https://github.com/u-boot/u-boot/blob/master/drivers/ram/rockchip/sdram_rv1126.c | Rockchip-written LPDDR4 init and training flow with FSPs (see section 3) | GPL-2.0 | Verified. Closest in style to what an RK3576 trainer would look like. |
| https://github.com/coreboot/coreboot/tree/main/src/soc/mediatek/mt8183 | `dramc_pi_basic_api.c`, `dramc_pi_calibration_api.c` (96 kB), `dramc_init_setting.c`, `emi.c`: complete software LPDDR4X training (CBT, write levelling, gating, RX/TX windows, MR reads). MR5 is read as "Vendor id". | GPL-2.0-only | Verified (file fetched, header and a few lines read). Software-driven training on a different PHY; useful for the algorithmic flow. Later MediaTek SoCs (mt8195 etc.) only have `emi.c` in tree. |
| https://github.com/coreboot/coreboot/tree/main/src/soc/mediatek/mt8173 | LPDDR3 training | GPL-2.0-only | Verified (tree listing) |
| https://github.com/coreboot/coreboot/blob/main/util/spd_tools/src/spd_gen/lp5.go and `spd/lp5/memory_parts.json` | LPDDR5 SPD generator and a table of 54 LPDDR5/5X parts (Micron MT62F..., SK hynix H9JCNNN..., H58G..., Samsung K3LK..., others) with their attributes | GPL-2.0-or-later | Verified. Useful as an open table of LPDDR5 part geometry and speed data; includes H58G56CK8BX146. |
| https://github.com/nxp-imx/imx-oei/tree/master/oei/ddr | NXP i.MX9 "OEI" DDR init: `ddr_init.c`, `ddrphy_train.c`, `ddrphy_utils.c`, quick-boot files, `msb_ddr5.h` | See repo `LICENSE.txt` (not read) | Verified (directory listing only). Synopsys PHY with vendor training firmware, so the training algorithm itself is not in source. |
| https://github.com/ARM-software/arm-trusted-firmware/tree/master/drivers/st/ddr | STM32MP2 DDR driver with Synopsys `phy/phyinit` in source | BSD-3-Clause (TF-A) | Verified (directory listing). DDR4/LPDDR4 PHY init flow with firmware images; shows a phyinit step structure. |
| https://github.com/ARM-software/arm-trusted-firmware/tree/master/drivers/nxp/ddr/phy-gen2 | NXP Layerscape Synopsys gen2 PHY: `phy.c`, `csr.h`, `messages.h`, `pie.h`, `ddr4fw.h` | BSD-3-Clause | Verified (directory listing). DDR4. |
| https://github.com/u-boot/u-boot/tree/master/drivers/ddr/imx | `imx8m`, `imx8ulp`, `imx9`, `phy` | GPL-2.0+ | Verified (directory listing). LPDDR4 mostly; PHY firmware is a blob. |
| https://github.com/u-boot/u-boot/tree/master/drivers/ram | Other RAM drivers: `k3-ddrss` (TI, Cadence), `starfive`, `stm32mp1`, `sunxi`, `renesas`, `sifive`, `thead`, `cadence`, `mediatek`, `aspeed` | GPL-2.0+ | Verified (directory listing). None checked for LPDDR5. |
| https://github.com/torvalds/linux/blob/master/drivers/devfreq/event/rockchip-dfi.c | DDR monitor driver with LPDDR5 handling for RK3588/RK3576 | GPL-2.0-only | Verified. Not init, but confirms OS_REG usage and DDRMON registers. |

## Not found / does not exist

- **Open LPDDR5 init or training source for any Rockchip SoC.** Searched
  mainline U-Boot, Rockchip `next-dev` U-Boot, TF-A, coreboot, barebox. Not
  present.
- **A working open RK3576 or RK3588 DDR trainer.** The only RK3576 effort found
  is the unproven RFC in section 4. Nothing found for RK3588 beyond an
  unsupported forum claim.
- **`arch/arm/include/asm/arch-rockchip/grf_rk3576.h` in mainline U-Boot**:
  404. It exists only in Rockchip's `next-dev` tree.
- **RK3576 TRM on Rockchip's own sites, Radxa, ArmSoM or Firefly document
  servers**: not found by search. The Khadas server and third-party mirrors
  are the only locations found.
- **SGRF and firewall register documentation**: no such chapter in the TRM
  bookmarks. TF-A `drivers/secure/firewall.{c,h}` is the only open description.
- **Default values of the `ddrbin_param.txt` parameters for RK3576**: not
  published as text.
- **Documentation of the RK3576 boot ROM entry state** (exception level,
  registers, whether the "RK35" tag is checked for the 0x471 payload, meaning
  of `WORD_2`): not found in open sources. TRM Part 1 section 1.2 "System
  Boot" was only skimmed and may say more.
- **Statement of the DDR controller or PHY IP vendor from Rockchip**: not
  found.
- **Micron "General LPDDR5/LPDDR5X Specifications 1/2/3"**: referenced by every
  Micron product datasheet, not found as a public download.
- **Official, login-free LPDDR5 datasheets from Samsung, CXMT, Nanya, Winbond
  or ISSI**: none found. The ISSI hit was LPDDR4.
- **JEDEC JESD209-5 access conditions and JEP166 content**: the JEDEC site
  returned HTTP 403 to automated fetches; not verified.
- **Layout of PMU1_GRF OS_REG4, OS_REG5 and OS_REG6** beyond the few bits Linux
  reads: not found.
- **U-Boot mailing-list archive pages** (`lists.denx.de`) were unreachable and
  `lore.kernel.org` presented a bot check, so the RFC threads were read through
  the Patchwork API instead. Replies that Patchwork does not attach to the
  cover letter or to patch 11/18 of the RK3568 series may have been missed.
- **The issue referenced by the RFC** was not fetched.

## Notes on method

- GitHub files were fetched one by one from `raw.githubusercontent.com`; the
  `rkbin` repository was not cloned and none of its binaries were fetched.
- The two TRM PDFs were not downloaded in full. Their bookmark trees and a
  handful of pages (front pages, Part 2 section 7.1-7.4.1, Part 1 sections 1.1,
  1.2 and one CRU page) were read with HTTP range requests. Text extraction
  from those pages was imperfect.
- The SK hynix datasheet (15 MB) was downloaded in full to a temporary
  directory to confirm its table of contents.

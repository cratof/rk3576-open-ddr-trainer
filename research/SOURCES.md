# Sources

What the code and the notes in this repository were made from.

**Until 2026-12-26** the code and the notes were written from documents and open-source code only: the public
TRM, memory datasheets and the open code in the tables below. For one of the datasheets no public download
is known; the table marks it. Rockchip's trainer was run unchanged on the board in that time and its
console output was read (`memory.md` uses it). The notes of that time are `prior-art.md`, `ddrctl-fields.md`,
`ddrphy-init.md`, `lpddr5-params.md`, `memory.md` and `questions-for-analysis.md`; the code of that time is in
`trm-only-bringup/`.

**From 2026-12-26 on** Rockchip's trainer `ddr-v1.15-b56024d209` was studied as well: its disassembly, and
the register writes it makes on hardware. The notes from that are `blob-sequence.md` and `blob/`, the recorded
writes are in `traces/`. The trainer in `src/` follows what was learned there.

**From 2026-12-30 on, LPDDR4X.** The LPDDR4X support was made from recordings on LPDDR4X boards: the register
writes of Rockchip's trainer on one board and the register values it leaves on two more (`traces/`), next to
the notes of the two phases above. No LPDDR4 or LPDDR4X datasheet was read, and JEDEC JESD209-4 itself was
not read. The latency table and the timing parameters in `tools/lp4model.py` carry their JEDEC names and
were written down from knowledge of the standard, not from a document. What confirms them is that the model
reproduces the values Rockchip's trainer wrote, at four frequencies and for both die widths
(`python3 tools/lp4model.py check`). The note of that time is `lpddr4/first-look.md`.

Not in this repository: Rockchip's binary, its disassembly, the TRM and the datasheets. `tools/trm.py` and
`tools/annot.py` read the text of both TRM parts, made with `pdftotext -layout`, from
`ref/trm/rockchip-rk3576-trm-part1-v1.2.txt` and `ref/trm/rockchip-rk3576-trm-part2-v1.2.txt` (`ref/` is
ignored by git).

## Documents

| Source | Used for | Licence or notice |
|---|---|---|
| RK3576 TRM V1.2, parts 1 and 2, from `https://dl.khadas.com/products/edge-2l/datasheet/` | DDR0/1_CRU, DDR_GRF, CRU resets and clocks, DDRCTL and DDRPHY registers, LPDDR5 init (Part 2, 7.6.3) and training (7.6.5) | Rockchip copyright. Not included; the notes cite it by section, table and register name |
| SK hynix H58G56CK8BX146 LPDDR5/5X datasheet Rev 1.0, from `https://www.uttc.com.tw/wp-content/uploads/2026/02/H58G56CK8BX146_Rev1.0-3.pdf` | found in the survey (`prior-art.md` section 6) as a public description of LPDDR5 power-up, mode registers and training. The parameter note `lpddr5-params.md` is made from the datasheet below, not from this one | Pages marked "SK hynix Confidential"; publicly downloadable. Not included |
| SK hynix H9JCNNNFA5MLYR-N6E datasheet Rev 1.00 | the memory of the first 8 GB board: addressing, power-up, mode registers, timings (`lpddr5-params.md`, `memory.md`) | Pages marked "SK hynix Confidential". No public download is known. Not included |

JEDEC JESD209-5 itself was not read. The LPDDR5 rules in the notes come from the H9JCNNNFA5MLYR-N6E datasheet,
which restates it.

## Open-source code

Read for addresses, register layouts and conventions.

| Source | Used for | Licence |
|---|---|---|
| Linux: `rk3576.dtsi`, `rk3576-pinctrl.dtsi`, `clk-rk3576.c`, `pinctrl-rockchip.c` | UART0 address, pins and clock | GPL-2.0 (dtsi: GPL-2.0+ OR MIT) |
| Linux: `drivers/devfreq/event/rockchip-dfi.c`, `include/soc/rockchip/rk3588_grf.h` | which OS registers later stages read | GPL-2.0-only and GPL-2.0+ |
| U-Boot: `arch/arm/mach-rockchip/rk3576/`, `configs/*rk3576*` | debug UART settings, secure timer start | GPL-2.0+ |
| U-Boot: `arch/arm/include/asm/arch-rockchip/sdram.h`, `sdram_common.h`, `arch/arm/mach-rockchip/sdram.c` | the `sys_reg` encoding of the memory description in OS_REG2 and OS_REG3 | GPL-2.0+ |
| U-Boot: `tools/rkcommon.c`, `arch/arm/mach-rockchip/bootrom.c` | image header, return convention of the first boot stage | GPL-2.0+ |
| Rockchip's U-Boot (`next-dev`): `grf_rk3576.h`, `rk_atags.h`, `sdram_common.h` | GRF register structs, ATAGS layout, layout of the trainer's parameter block | GPL-2.0+ |
| TF-A `plat/rockchip/rk3576/rk3576_def.h` | base addresses of the DDR blocks | BSD-3-Clause |
| rkdeveloptool `RKBoot.h` | loader container layout for `tools/mkldr.py` | GPL-2.0 |

`prior-art.md` lists these and the other public sources that were looked at, with their URLs.

## Rockchip's packages and trainer

| Source | Used for | Licence or notice |
|---|---|---|
| rkbin text files: `RKBOOT/RK3576MINIALL.ini`, `doc/release/RK3576_EN.md`, `tools/ddrbin_param.txt`, `tools/ddrbin_tool_user_guide.txt` | load address of the first boot stage (`0x3ff81000`), names and meaning of the trainer's parameters, release notes (`prior-art.md` sections 4 and 5) | rkbin `LICENSE` |
| Rockchip DDR trainer `ddr-v1.15-b56024d209`, taken from a stock loader; from 2026-12-26 | what the trainer does: order of steps, formulas, values written on the test boards, and constant tables read from its data: the receiver reference table and the address hash words in `src/train.c`; in `tools/lp5model.py` the per-band PHY settings, the PHY's WCK2CK synchronisation settings, the MR1 values and the two termination parameters of the 8 GB board (`blob/`, `blob-sequence.md`, `traces/`) | Rockchip binary; rkbin distributes these trainers under the same `LICENSE`. Not included |
| U-Boot RFC "arm: rockchip: rk3576: BLOB-free TPL DRAM init" and its companion repository (`prior-art.md` section 4) | survey only | GPL-2.0+. Read on 2026-12-25: the cover letter, the commit messages, the companion repository's README and the start of one tool README. Its driver code, register headers and tables were not read then, and nothing in this repository cites them |

## Own material

| Source | Used for |
|---|---|
| Own earlier observations of the RK3576 boot ROM in Maskrom mode (not included) | how the boot ROM loads and calls the `0x471` stage |

The code in this repository is GPL-2.0-or-later (`LICENSE`).

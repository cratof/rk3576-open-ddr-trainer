# TRM-only bring-up at 24 MHz (reference, not built)

This folder holds the first bring-up code of the project. It was written on 2026-12-25 from the RK3576 TRM and
the memory datasheet alone, before the vendor trainer was studied. It follows the TRM's "2-channel Interleaving
LPDDR5 Initialization" (part 2, section 7.6.3) from step 2 to step 30 with the DDR PLLs in bypass, so that the
PHY runs from the 24 MHz oscillator.

**What it reaches:** both controllers report normal operating mode (`STAT.operating_mode` = 1, step 30).

**Where it stops:** the memory does not answer mode register reads after that, so nothing can be trained.
`research/questions-for-analysis.md` records the state and the questions that were open at that point;
`research/blob-sequence.md` shows what the vendor trainer does differently up to its first read (it does not
read at 24 MHz at all).

It is superseded by `src/lp5init.c`, which follows the vendor trainer's order of the same steps and is what the
payload runs. The files here are kept because they map the TRM steps one by one, with the step number at each
write. They are not compiled by the Makefile, not tested and not maintained. They use `src/io.h`, `src/soc.h`,
`src/ddrctl.h` and the two helpers `ddrctl_sw_done()` and `ddrctl_mrw()` of the payload; when this folder was
made they passed a syntax check against those headers (`clang -fsyntax-only -Isrc`, with the generated table
on the include path), which later changes of the headers can break.

## Files

| File | TRM 7.6.3 steps | What it does |
|---|---|---|
| `clkrst.c`, `clkrst_init()` | 2 to 14 | clocks and resets of both channels, PHY set to LPDDR5 and clock ratio 1:1:4, DDR pads released from retention |
| `gen_ddrctl.py` | | computes the 37 controller register values for CK 24 MHz from the datasheet timings and writes `ddrctl_p24.inc` |
| `ddrctl.c`, `ddrctl_config()` | 15 to 21 | writes that table while the controller core is in reset, checks the readback, releases the core and enables the ports |
| `dfiinit.c`, `dfi_init()` | 24 to 27 | master DLL off with the forced lock value, DFI init handshake |
| `meminit.c`, `mem_start()` | 28 to 30 | chip select pulse for power-down exit, write of MR18, wait for normal operating mode |

Steps 22 and 23 (PHY latencies and I/O settings) are not done: the PHY registers other than the memory type, the
clock mode and the DLL stay at their reset values.

## How it ran

The payload's `trainer_main()` called the four functions in the order of the table after the console, timer and
survey steps, and returned 2, 3, 4 or 5 to the boot ROM when the first, second, third or fourth of them failed.
The Makefile generated the table (`gen_ddrctl.py p24 build/ddrctl_p24.inc`), and the build option `-DSTAGES24`
selected this path in place of `lp5_init()`.

## Known differences from the working init

These are differences that can be read from the two sources. None of them was tested as the cause of the
missing answer. The largest one is not in the list because it is not a difference in a step: the working init
reads from the memory only after the switch to the PLL frequency and the DLL lock (steps 34 to 38 of the
TRM), and the reads that got no answer were made at 24 MHz, right after the code of this folder.

- **PHY APB clock.** Step 2 requires PCLK not to be faster than clk_dfi. `clkrst.c` sets pclk_ddr_root to
  24 MHz / 4 = 6 MHz on the assumption that clk_dfi is 24 MHz. With the PHY in 1:1:4 mode clk_dfi is more likely
  3 MHz (clk_phy2x is twice WCK, and WCK is four times the DFI clock). `src/lp5init.c` uses 24 MHz / 8 = 3 MHz.
- **Controller resets.** `ddrctl.c` uses the mask 0x7e for CRU_SOFTRST_CON25/26 (the six resets the TRM lists);
  `src/lp5init.c` writes 0x7f as the vendor trainer does.
- **PHY registers.** `src/lp5init.c` programs the PHY's latencies, scheduler timings, drive strength,
  termination and reference voltages (steps 22 and 23) before the DFI init handshake.
- **Mode registers.** `meminit.c` writes MR18 only; `src/lp5init.c` writes the full set (MR1 to MR3, MR10 to
  MR15, MR17, MR18, MR20, MR25, MR41).
- **Controller values.** `gen_ddrctl.py` derives its 37 values from the datasheet for one fixed geometry (two
  ranks, 16 row bits); `tools/gen_point.py` produces the values of the working init.

## Notes this code was written from

| Note | Used for |
|---|---|
| `research/ddrctl-fields.md` | the controller fields and the rules `gen_ddrctl.py` applies |
| `research/ddrphy-init.md` | the PHY side of steps 22 to 33 and what the TRM leaves open there |
| `research/lpddr5-params.md`, `research/memory.md` | the memory timings and the memory part of the first 8 GB board |

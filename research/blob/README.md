# Analysis of the Rockchip trainer ddr-v1.15-b56024d209: overview

Made on 2026-12-26 from the trainer's disassembly and from register writes recorded on the 8 GB board
(`traces/`). The notes describe what the trainer does, in our own words: which registers it writes, with
which values and formulas, in which order, and what it waits for. They contain no disassembly listing:
calculations are restated as formulas or short pseudocode. Of the constant tables the calculations depend
on, the notes give the values that the open trainer's source and tools use, or name the place in the source
that has them, and describe the rest by what they hold. The binary and its disassembly are not in this repository.

| File | Covers |
|---|---|
| `1-main-detect.md` | entry, main flow, memory detection, per-channel reset and init, what is left for the next stage |
| `2-ctl-phy-config.md` | every controller and PHY configuration register with its formula; RL/WL/nWR tables; the values at the two traced points, which the model `tools/lp5model.py` is checked against |
| `3-training.md` | the training routine `859bc`, the `ttot` sweep, read and write training, vref and duty-cycle scans, PRBS, report format |
| `4-freq-change.md` | PLL, the frequency change sequence, set points F0-F3, DLL relock |
| `5-scan-handover-data.md` | eye scan (not in a normal boot), memory test, stride and hash, OS registers, ATAGS, the parameter block |
| `map.txt` | index of the trainer's functions: address, size in instructions, callers, callees and the string literals each one uses. Generated from the disassembly and the binary by `tools/blobmap.py` |
| `../blob-sequence.md` | measured order of events up to the first read (the first result, before these notes) |

How to read them:

- Code addresses are `0x3ffXXXXX` in that build, written as the last five hex digits. Function names were
  chosen by us; the binary has names only for 12 data objects.
- Not everything is confirmed on hardware. Each file marks what was checked against a trace.
- "Trace" with a line number means a line of a file in `traces/`. Unless a note says otherwise it is a line of
  `traces/blob-v1.15-writes-to-mrr53.txt`, the recording that existed when most of this was written. Lines of the
  full trace `traces/blob-v1.15-writes-full.txt` are marked as such; `2-ctl-phy-config.md` and
  `5-scan-handover-data.md` say at their top where they use it. `traces/README.md` explains why the two files
  number the same write differently.
- The "Open points" at the end of each file are as they stood on 2026-12-26. Where the full trace or the
  working trainer settled one later, the item says so; the others were not followed up. What the open trainer
  implements of all this, and what it leaves out, is in `docs/how-it-works.md` and `docs/status.md`.

## The whole run in order

1. Entry at `0x3ff81000` on the boot ROM's stack. SoC setup, timer, UART, chip check ("In").
2. Release DDR pad retention, set `pclk_ddr_root`.
3. Detect the memory type by trying init for type 8, 7, then 9 (order from the parameter block). A type is
   accepted when a read of MR12 on channel 0 returns the value the trainer wrote. For LPDDR5 each try is: reset
   and init at 24 MHz, mode registers, ZQ, switch to the 528 MHz PLL, DLL lock, read-delay sweep (`ttot`).
4. Read MR8 (density, byte mode) and compare MR5/MR12/MR14 between ranks to find the geometry.
5. Reset and init both channels again, now with timings for the final frequency (2736), and train there:
   read-delay sweep, RX vref scan, RX DQS vref scan, TX vref scan, duty-cycle scans ("DQ roc", "DQ rds",
   "DQS roc"), read and write training per rank, PRBS fine tuning. The UART result tables come from here.
6. 16-word walking-bit test on each channel.
7. Train the other set points by frequency change: F1 534, F2 1320, F3 1968, and back to F0 2736, which stays.
   Two PLLs per channel alternate, and so do the memory's two FSPs. Results of all four go to a table in DRAM.
8. Final address map: stride, `ddr_config` and bank hash to SYS_SGRF (`0x26004000`); OS_REG2 = `0x3bf63bf6`,
   OS_REG3 = `0x30001005` in PMU1_GRF; resume words in PMU0_GRF; ATAGS at `0x401fe000`; set point data at
   `0x40100000`; parameter block copy at `0x40104000`. Prints "out" and returns 0 to the boot ROM.

## Main findings

- "MHz" in the trainer is the WCK frequency: 2736 MHz is 5472 Mbit/s. CK is MHz/2 up to 1600 (CKR 2:1, PHY
  `CLKMODE_CON` = `0x1a`) and MHz/4 above (CKR 4:1, `0x0c`).
- Command bus training, gate training and write leveling exist in the code but are never called. The PHY's
  engines do read and write training on their own (`SCHD_TRAIN_CON0`); software starts them and reads the result.
- At or below 532 MHz the only training is the read-delay sweep and a write training in which software computes
  the delay from one edge the PHY finds. No read training and no vref scan. This is the cheapest working point.
- Controller timings are plain JEDEC formulas plus a few PHY terms; the model written from
  `2-ctl-phy-config.md` (now `tools/lp5model.py`) reproduced all 30 per-frequency values at both traced points.
- PLL output is `24 MHz * M / (P * 2^S)` with K = 0; the PLL runs at the WCK frequency.

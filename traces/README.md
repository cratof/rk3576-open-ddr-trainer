# Register write traces of Rockchip's trainer

Each file lists, in order, the register writes that Rockchip's DDR trainer `ddr-v1.15-b56024d209` made during
one cold start on a test board. The trainer itself and its disassembly are not in this repository; these files
hold only what it wrote where, and from which code address.

| File | Board and memory | Recorded | Covers | Writes |
|---|---|---|---|---|
| `blob-v1.15-writes-full.txt` | 8 GB board, SK hynix H9JCNNNFA5MLYR-N6E, 2 channels x 2 ranks, byte mode | 2026-12-26 | the whole run, from entry to the return to the boot ROM | 25602 |
| `blob-v1.15-writes-to-mrr53.txt` | the same board | 2026-12-26, an earlier run | from entry to the trainer's 53rd mode register read: the read of MR5 in the final pass at 2736 MHz, after the first read and write training of both channels | 3210 |
| `blob-v1.15-writes-rock4d.txt` | Radxa ROCK 4D, SK hynix H58G56BK7BX068, 2 channels x 1 rank, 16-bit dies | 2026-12-28 | the whole run | 21666 |
| `blob-v1.15-writes-sige5.txt` | ArmSoM Sige5, Rocfour MC4X2GM32CQ200A-42T (LPDDR4X, manufacturer ID 0x13 in MR5), 2 channels x 2 ranks, byte mode | 2026-12-30 | the whole run | 23330 |

One file is of another kind, a register dump and not a recording of writes:

| File | Board and memory | Recorded | Holds |
|---|---|---|---|
| `blob-v1.15-regs-unknown-board.txt` | the unknown board, LPDDR4X (memory part not known, manufacturer ID 0xff in MR5), 2 channels x 2 ranks, 16-bit dies | 2026-12-30 | the per-frequency registers of the four frequency sets of controller 0 and the PHY's scheduler timing, as the trainer left them |

This board has no debug probe on the bench. The trainer was loaded over USB with the register dump stage of
`tools/regdump472/` as second stage, which printed all DDR registers on the console after the trainer had
returned; the file holds the registers named above out of that dump, one `set register value` per line. Some
of these values are not what the trainer first computed: results of training and tuning and the refresh time
of the detected density have replaced them (`tools/lp4model.py`, `DUMP_MASK`, lists which).

## How they were recorded

With `tools/wtrace.py` on the bench described in `docs/bench.md`: the board is put into Maskrom mode, hardware
watchpoints are set on the register blocks, and a loader that contains the trainer is uploaded over USB. Core 0
stops at every store into a watched block; the tool notes the code address, the target address and the value,
performs the store itself over SWD and lets the core continue after the instruction. The watched ranges were

- `0x26000000` to `0x27ffffff`: the GRFs, CRUs, PMU, timer and firewall blocks,
- `0x28000000` to `0x29ffffff`: both controllers (DDRCTL0, DDRCTL1),
- `0x2a020000` to `0x2a03ffff`: both PHYs.

Reads are not recorded, and neither are writes outside these ranges (the UART, SRAM, DRAM). Every write costs
about 0.1 s, so a full run took 43 minutes on the 8 GB board and 36 minutes on the ROCK 4D. The trainer still
completed: both full traces end with its last console line (`out`) and the return to the boot ROM. The Sige5
was recorded through another debug adapter, at about 0.2 s per write: 79 minutes, and the trainer completed
there too.

The short trace was recorded with a mark on the trainer's mode register read function (`0x3ff83c40`) and a
stop at its 53rd call.

## Format

Text, one record per line:

| Line | Meaning |
|---|---|
| `3ff8a4a0 W32 27228a00 00160016` | a write: code address of the store instruction, width in bits, register address, value (all hexadecimal). The trainer is loaded at `0x3ff81000` |
| `# uart: ch0 ttot6` | a line the trainer printed on its console since the previous record |
| `# at 3ff83c40: x0=28000000 x1=1 x2=0 x3=5 x4=9` | arrival at a marked code address with registers x0 to x4. Only the short trace has such lines, for the mode register read function: x0 is the controller base, x1 the rank mask, x3 the mode register number, x4 the memory type the trainer is trying (9 = LPDDR5) |
| `# returned to the boot ROM` | the trainer returned |
| `# 25602 writes in 2574 s` | summary written by the tool |

`python3 tools/annot.py FILE [FIRST_LINE [LAST_LINE]]` prints a trace with line numbers and the TRM register
names (it needs the TRM text, see `research/SOURCES.md`). `tools/wtdiff.py` and `tools/wtaddr.py` compare two
traces.

## The two traces of the 8 GB board

The short trace is not a part of the full one: it is another run of the same start-up. Its 3210 writes have
the same code addresses and register addresses as the first 3210 writes of the full trace; 129 values differ,
all in the two PHYs (61 in DDRPHY0, 68 in DDRPHY1). They are results of the PHY's lock and training, which
vary from run to run.

It is kept because the notes in `research/` cite it by line number. Line numbers are those of the file,
comment lines included, so the two files number the same write differently: the 18 mark lines of the short
trace before the LPDDR5 detection pass put the start of that pass (channel 0) at line 1042 there and at line
1024 in the full trace. A note that gives a line number says which file it means; `research/blob/README.md`
has the rule.

## Where they are used

- `python3 tools/gen_point.py check`, run on every build, holds PHY, mode register and PLL values read off
  these traces (528 and 2736 MHz) and reads the two full traces of the 8 GB board themselves to compare the
  controller registers that `tools/lp5model.py` computes (528, 534, 1320, 1968 and 2736 MHz).
- `research/blob-sequence.md` and the notes in `research/blob/` describe the trainer with reference to the two
  traces of the 8 GB board.
- `docs/rock4d.md` describes what the ROCK 4D trace showed.
- `docs/lpddr4.md` describes what the Sige5 trace showed. In all traces the trainer first tries LPDDR4X; on
  the Sige5 that try succeeds, at line 525, and the final pass at 2112 MHz starts at line 1030.
- `python3 tools/lp4model.py check`, run on every build, reads the Sige5 trace and the dump of the unknown board to compare
  the registers the LPDDR4X model computes (528, 1068, 1560 and 2112 MHz, byte-mode and 16-bit dies); the PHY,
  mode register and PLL values in `tools/lp4model.py` (`PHY_POINT`) are read off the Sige5 trace.

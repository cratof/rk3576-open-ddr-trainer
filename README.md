# Open DDR trainer for the RK3576 (LPDDR5)

An open-source replacement for Rockchip's closed DDR init binary on the RK3576 (`rk3576_ddr_*.bin`, often
called "the blob"; the documents here call it the vendor trainer or Rockchip's trainer). It brings up and
trains LPDDR5 memory, tests it, and returns to the boot ROM with the address decoding and the memory
description (the OS registers) set as the vendor trainer sets them. The ATAGS list and the frequency-scaling
data that the vendor trainer also leaves are not written. It was developed and tested on the Radxa ROCK 4D
and on three units of an 8 GB board with three different memory ICs.

**Status: experimental.** With the current code 100 of 100 cold runs passed on each of the two boards it was
tested on, the ROCK 4D and the 8 GB board with the third memory IC, at room temperature. The other two boards
passed their tests with earlier builds and have not been tested with it. Builds with the training code as it was
before 2026-12-29 (build ID `fc704a6`) failed 5 of 100 cold runs on those two boards (that payload itself 4 of
80), in the PRBS step of the training. The current code waits before it repeats a failed PRBS run and allows up
to 8 runs, where the earlier code made up to three runs at once; why such runs fail is not known. Read
[docs/status.md](docs/status.md) for this, for what is not done and for what is untested before you rely on the
trainer, and the [warnings](#warnings) before you run it on a board.

## Tested boards

LPDDR5 on two channels, all at 5472 Mbit/s (WCK 2736 MHz), at room temperature. The reference is Rockchip's
trainer `ddr-v1.15-b56024d209`.

| Board | Memory IC | Configuration | Windows, vendor trainer | Windows, open trainer | Passed with the open trainer |
|---|---|---|---|---|---|
| Radxa ROCK 4D | SK hynix H58G56BK7BX068 | 4 GB: 2 channels x 1 rank, 16-bit dies | read 150 / 136 ps, write 156 / 144 ps ([log](results/rock-4d/blob-v1.15.log)) | read 156 / 144 ps, write 156 / 144 ps ([log](results/rock-4d/open.log)) | full pattern test over 4 GB, 1 pass ([log](results/rock-4d/open-memtest.log)); 30 s retention check; Linux from RAM (3919 MB), `stress-ng` 2 min |
| 8 GB board | SK hynix H9JCNNNFA5MLYR-N6E | 8 GB: 2 channels x 2 ranks, 8-bit dies (byte mode) | read 146 / 130 ps, write 148 / 127 ps ([log](results/8gb-board/blob-v1.15.log)) | read 151 / 140 ps, write 149 / 129 ps ([log](results/8gb-board/open.log)) | full pattern test over 8 GB, 2 passes ([log](results/8gb-board/open-memtest.log)); Linux (7937 MB) from RAM, and from the board's UFS with the trainer and U-Boot loaded over USB; `stress-ng` 30 min on the installed system |
| 8 GB board, second revision | RS2G32LO5D4FDB-31BT | 8 GB: 2 channels x 2 ranks, 16-bit dies | not measured | read 154 / 138 ps, write 152 / 140 ps ([log](results/8gb-board-rev2/open.log)) | full pattern test over 8 GB, 2 passes ([log](results/8gb-board-rev2/open-memtest.log)); Linux from RAM (7937 MB), `stress-ng` 30 min |
| 8 GB board, third memory IC | SCY SL5D64G32C4A | 8 GB: 2 channels x 2 ranks, 16-bit dies | not measured | read 151 / 140 ps, write 150 / 136 ps ([log](results/8gb-board-scy/open.log)) | full pattern test over 8 GB, 2 passes ([log](results/8gb-board-scy/open-memtest.log)); Linux from RAM (7937 MB), `stress-ng` 30 min |

- Windows are the read and write windows that the PHY found per data line: mean over all lines / narrowest
  line, averaged over several cold runs. On every board each of those runs also passes the trainer's own
  walking-bit and address tests with 0 wrong words (words that read back different from what was written).
  The memory size after "Linux" is what the kernel reports; `stress-ng` ran as
  `--vm 8 --vm-bytes 80% --verify`.
- 5472 Mbit/s is above the 4800 Mbit/s that the TRM states as the maximum for LPDDR5 (Part 2, 7.1 and
  7.3.2). It is the top set point of the vendor trainer itself on these boards, and the open trainer follows
  it.
- The numbers in the table and the logs in `results/` are from builds before the last changes
  (2026-12-29: the repeats of failed PRBS runs and the fixes listed in [docs/status.md](docs/status.md)).
  The console lines of those logs differ from the current ones in the timer line, the ZQ lines and the end
  of the prbs lines.
- With the current code both trainers went through the same tests on the ROCK 4D and on the 8 GB board with
  the third memory IC: 100 cold starts, tinymembench and STREAM in Linux, one hour of stressapptest and one
  of memtester. Neither failed; the numbers are in [results/comparison/README.md](results/comparison/README.md).
- Tested with the current code: the ROCK 4D (100 cold runs, the full pattern test, the retention check,
  Linux from RAM with `stress-ng` 2 min) and the 8 GB board with the third memory IC (100 cold runs, the
  full pattern test with 2 passes, Linux from RAM with `stress-ng` 30 min). Not tested with it: the first
  8 GB board and its second revision.
- The first 8 GB board's windows, pattern test and 30 min stress are older still: they were measured before
  the changes made for the ROCK 4D. On 2026-12-28 it was re-tested in short form with the payload of
  that day: it trains, the address test finds 0 wrong words, Linux boots from RAM and from UFS, `stress-ng`
  2 min passes, windows read 152 / 140 ps and write 149 / 133 ps.
- All four boards ran on the drive strength, termination and reference voltage settings of the first 8 GB
  board.

How the numbers were taken, the comparisons line by line, and what each test does:
[results/README.md](results/README.md).

## What it does

The payload is about 31 KB of C and a little assembly, with no dependencies. The boot ROM loads it into SRAM
as the first loader stage ("0x471"), calls it at EL3, and after its return loads the next stage into DRAM. In
between it:

1. starts a console and a timer and prints the state it found,
2. prepares the SoC blocks around the memory controllers,
3. initialises both channels at 528 MHz and detects the memory: channels, ranks, die width, density,
4. initialises again at 2736 MHz with timings for what it found,
5. trains: read-delay sweep, read and write training per rank, PRBS fine tuning (a failed PRBS run is
   repeated), reference voltage scans of receivers and memory, receiver offset and duty searches,
6. sets the refresh timing for the memory size and starts the PHY's periodic write training,
7. writes the address decoding of the two channels and the memory description for the next stages,
8. tests the memory: walking bits after training, an address-in-address test over everything at the end.

A run takes about 0.75 s on the 8 GB board, measured by `tools/run.py` from the start of the USB upload to the
return to the boot ROM. [docs/how-it-works.md](docs/how-it-works.md) follows the code through every step,
with the TRM section each step implements and what is taken from the vendor trainer's behaviour instead.

## Warnings

- The trainer writes drive strength, termination and reference voltage settings. The values in this repository
  are the ones the vendor trainer uses on the first 8 GB test board. Do not change them, and do not run this
  on another board design, without knowing what that board needs: wrong values can damage hardware.
- LPDDR4 and LPDDR4X are not supported. The trainer stops with a message if channel 0 does not answer as
  LPDDR5.
- Nothing here writes to storage. Keep it that way while testing: load over USB into RAM.

## Quick start

You need an RK3576 board with LPDDR5 in Maskrom mode on USB, `rkdeveloptool`, Python 3 and LLVM: `clang`,
`ld.lld` and `llvm-objcopy` on `PATH` (the project uses LLVM 22). If they are somewhere else, a file
`local.mk` names the place: see the top of the `Makefile`.

```bash
make
```

builds `build/open-ddr.bin`, the raw payload, and `build/open-ddr-loader.bin`, the loader file for

```bash
rkdeveloptool db build/open-ddr-loader.bin
```

This runs the trainer and returns to the boot ROM with the memory up; the log is on UART0 at 1500000 baud.
Only RAM is used. To boot something on top of it, pack the trainer with a second stage, for example the USB
second stage of a U-Boot build for the board:

```bash
python3 tools/mkldr.py out.bin build/open-ddr.bin u-boot-rockchip-usb472.bin
```

The automated tests additionally need host-controlled board power and an SWD adapter:
[docs/bench.md](docs/bench.md). With that set up, one command rebuilds, runs the trainer on the board and
prints PASS or FAIL:

```bash
make test
```

and this one boots a RAM-only Linux on top of the trainer and runs `stress-ng`:

```bash
make linux-memtest MINUTES=30
```

All targets and build options: [docs/testing.md](docs/testing.md).

## Layout

| Path | Contents |
|---|---|
| `src/` | the trainer. Start with the header of `src/main.c`, which lists the steps of a run and the file of each; `lp5init.c` is the initialisation, `train.c` detection, training, tests and hand-over |
| `tools/` | the generator of the register values (`gen_point.py`, `lp5model.py`), the loader packer (`mkldr.py`) and the bench automation; one line per script in [tools/README.md](tools/README.md) |
| `docs/` | [how it works](docs/how-it-works.md), [status](docs/status.md), [building and testing](docs/testing.md), [bench setup](docs/bench.md), [what the ROCK 4D needed](docs/rock4d.md) |
| `research/` | the notes the code is based on: TRM register and timing notes, and the analysis of the vendor trainer; index in [research/README.md](research/README.md) |
| `traces/` | register writes of the vendor trainer recorded on the test boards; described in [traces/README.md](traces/README.md) |
| `results/` | console logs and training result captures of both trainers on the boards, and their comparison; the logs are from builds before the last changes. `results/comparison/`: both trainers under the same speed and stress tests, with the current code |

## Where the knowledge comes from

Until 2026-12-26 the work used documents and open-source code only: the public RK3576 TRM, LPDDR5
datasheets, and open code such as U-Boot, Linux and TF-A. In that time Rockchip's trainer was only run,
unchanged, and its console output read. From 2026-12-26 on Rockchip's `ddr-v1.15` trainer was studied as
well: its disassembly, and the register writes it makes on hardware. The notes from that study are in
`research/blob/` and the recorded writes in `traces/`. Rockchip's binary, its disassembly, the TRM and the
datasheets are not part of this repository. The sources are listed in
[research/SOURCES.md](research/SOURCES.md).

## License

GPL-2.0-or-later, see [LICENSE](LICENSE). Copyright (C) 2026 Minnie Mann.

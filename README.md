# Open DDR trainer for the RK3576

An open-source replacement for Rockchip's closed DDR init binary on the RK3576 (`rk3576_ddr_*.bin`, often
called "the blob"; the documents here call it the vendor trainer or Rockchip's trainer). It brings up and
trains LPDDR5 or LPDDR4X memory, tests it, and returns to the boot ROM with the address decoding and the
memory description (the OS registers) set as the vendor trainer sets them.

## Status

**Experimental.** In the last long test, 100 of 100 cold starts passed on every board that was connected,
with LPDDR5 and with LPDDR4X, at room temperature; the column "Last tested" under
[Tested boards](#tested-boards) says which boards those are. LPDDR4X support is newer than LPDDR5 support and
covers less: [docs/lpddr4.md](docs/lpddr4.md).

The table is the short form of [docs/status.md](docs/status.md). Read that document for the evidence, for
what is untested and for the open points before you rely on the trainer, and the [warnings](#warnings) before
you run it on a board. The vendor trainer is Rockchip's `ddr-v1.15`.

| | Open trainer | Vendor trainer |
|---|---|---|
| LPDDR5: init, detection of the memory, training, tuning | yes | yes |
| LPDDR5X | not tested: no board with it | not tested here |
| LPDDR4X: init, detection of the memory, training, tuning | yes, for two ranks per channel, 16-bit and byte-mode dies; one rank per channel is derived and tested only on the first rank of two-rank boards ([docs/lpddr4.md](docs/lpddr4.md)) | yes |
| LPDDR4 (1.1 V signalling) | no | yes; not studied here |
| Operating points, LPDDR5 | one, 2736 MHz; 528 MHz as a build option (note 1) | four: 534, 1320, 1968 and 2736 MHz |
| Operating points, LPDDR4X | one, 2112 MHz; 528 MHz as a build option (note 1) | four: 528, 1068, 1560 and 2112 MHz |
| Data for frequency scaling at run time | not written (note 1) | written |
| Address map and memory description (OS registers) for the next stage | written, same values as the vendor trainer | written |
| ATAGS list for the next stage | not written; U-Boot SPL and Linux boot without it | written |
| Command bus training, gate training, write levelling | not run | not run by this version |
| Failed PRBS runs | repeated after a pause, up to 8 runs; a step that still fails ends the run with an error (note 2) | repeated at once, up to 3 runs; never an error |
| Read and write windows, LPDDR5 | read about 2.5 steps (5 ps) wider, write the same (note 3) | the reference |
| Read and write windows, LPDDR4X | not compared; the tuned reference voltages are close to the vendor trainer's | |
| Low-power end state: automatic power-down, clock gating | not set; a random read in Linux is about 6 ns faster for it | set |
| Resume from suspend | not implemented | has a path for it; not tested here |
| Writes whose function is not known | made as the vendor trainer makes them (note 4) | |
| Drive strength, termination, reference voltages | one fixed set per memory type, from the tested boards ([warnings](#warnings)) | its own tables |
| Started by the boot ROM from storage | not tested: loaded over USB only | yes |
| Temperature and voltage corners, runs of days | not tested | not tested here |
| 100 cold starts with a memory check | all pass | all pass |
| One hour of stressapptest, one hour of memtester | no error | no error |
| Copy and fill speed in Linux | the same within 0.5 % | the same within 0.5 % |
| Time of a run | 0.62 to 0.75 s | 0.92 to 1.06 s |

The last four rows are from [results/comparison/README.md](results/comparison/README.md): both trainers on
two LPDDR5 boards. The open trainer alone was later run through the cold starts and stress tests on LPDDR5
and LPDDR4X boards: [results/README.md](results/README.md), "Runs of 2026-12-31 on five boards".

1. **One operating point.** The vendor trainer trains four frequencies and leaves the results in DRAM for a
   kernel that changes the memory frequency at run time. Mainline Linux does not change it on the RK3576, so
   behind either trainer the memory runs at the top frequency all the time (2736 MHz for LPDDR5, 2112 MHz
   for LPDDR4X), and the open trainer trains only that point. Scaling in the open trainer makes sense once a
   kernel can use it.
2. **Failed PRBS runs.** PRBS fine tuning is a training step in which the PHY measures the eye with a
   pseudo-random pattern. With LPDDR5 about 3 % of these runs fail although the eye is open, on two boards
   with different memory, and the vendor trainer's register writes show the same repeats. (With LPDDR4X none
   of 4800 such steps needed a repeat.) With repeats made at once and at
   most three runs, as the vendor trainer makes them, 5 of 100 cold runs of the open trainer ended with an
   error. The code now waits before a repeat (1 ms, then twice as long each time) and allows up to 8 runs:
   100 of 100 cold runs passed and no step needed more than three runs. Why such a run fails is not known.
   The vendor trainer goes on after a third failed run without an error; what it leaves in the PHY then was
   not examined, and no memory error was seen behind it in the tests here.
   [More](docs/status.md#failed-prbs-runs).
3. **Wider read windows.** The read windows of the open trainer come out about 2.5 steps of 1.95 ps wider
   than the vendor trainer's, with the window centres about 2 steps later; the write windows are the same
   within half a step. The reason is not known. Wider is not proof of better training: the two trainers may
   leave the PHY in states that measure differently.
4. **Writes that are not understood.** Reproduced from the vendor trainer without knowing what they do: six
   writes to five registers of the security and firewall blocks FW_SYSSGRF, PMU0_SGRF and SYS_SGRF in the SoC
   preparation, one bit in the CCI block after each change of the address map, the controller register
   `SCHED5`, which the TRM does not list, and a pulse of two PHY mode bits after each PRBS run. None was left
   out to see what happens. [List](docs/status.md#not-understood).

## Tested boards

All at room temperature, loaded over USB. The reference is Rockchip's trainer `ddr-v1.15-b56024d209`.

### LPDDR5

Two channels, at 5472 Mbit/s (WCK 2736 MHz).

| Board | Memory IC | Configuration | Windows, vendor trainer | Windows, open trainer | Passed with the open trainer | Last tested |
|---|---|---|---|---|---|---|
| Radxa ROCK 4D | SK hynix H58G56BK7BX068 | 4 GB: 2 channels x 1 rank, 16-bit dies | read 150 / 136 ps, write 156 / 144 ps ([log](results/rock-4d/blob-v1.15.log)) | read 156 / 144 ps, write 156 / 144 ps ([log](results/rock-4d/open.log)) | full pattern test over 4 GB ([log](results/rock-4d/open-memtest.log)); 30 s retention check; Linux from RAM (3919 MB): `stress-ng` 2 min, `stressapptest` 1 h, `memtester` 1 h | 2026-12-31: 100 cold starts, pattern test, stress |
| 8 GB board | SK hynix H9JCNNNFA5MLYR-N6E | 8 GB: 2 channels x 2 ranks, 8-bit dies (byte mode) | read 146 / 130 ps, write 148 / 127 ps ([log](results/8gb-board/blob-v1.15.log)) | read 151 / 140 ps, write 149 / 129 ps ([log](results/8gb-board/open.log)) | full pattern test over 8 GB, 2 passes ([log](results/8gb-board/open-memtest.log)); Linux (7937 MB) from RAM, and from the board's UFS with the trainer and U-Boot loaded over USB; `stress-ng` 30 min on the installed system | 2026-12-28, an earlier build |
| 8 GB board, second revision | Rayson RS2G32LO5D4FDB-31BT | 8 GB: 2 channels x 2 ranks, 16-bit dies | not measured | read 154 / 138 ps, write 152 / 140 ps ([log](results/8gb-board-rev2/open.log)) | full pattern test over 8 GB, 2 passes ([log](results/8gb-board-rev2/open-memtest.log)); Linux from RAM (7937 MB), `stress-ng` 30 min | 2026-12-28, an earlier build |
| 8 GB board, third memory IC | SCY SL5D64G32C4A | 8 GB: 2 channels x 2 ranks, 16-bit dies | not measured | read 151 / 140 ps, write 150 / 136 ps ([log](results/8gb-board-scy/open.log)) | full pattern test over 8 GB, 2 passes ([log](results/8gb-board-scy/open-memtest.log)); Linux from RAM (7937 MB): `stress-ng` 30 min, `stressapptest` 1 h, `memtester` 1 h | 2026-12-31: 100 cold starts, pattern test, stress |

- Windows are the read and write windows that the PHY found per data line: mean over all lines / narrowest
  line, averaged over several cold runs. On every board each of those runs also passes the trainer's own
  walking-bit and address tests with 0 wrong words (words that read back different from what was written).
  The memory size after "Linux" is what the kernel reports; `stress-ng` ran as
  `--vm 8 --vm-bytes 80% --verify`.
- "Last tested" is the last time the board ran the tests of its row. The code has changed since 2026-12-28:
  the two boards last tested then have not run the fixes made after that day or the code that also serves
  LPDDR4X. The window numbers and the logs in `results/` are from builds of 2026-12-28 or before on every
  board; [docs/status.md](docs/status.md#which-code-was-tested-on-which-board) lists what changed and which
  test ran with which code.
- 5472 Mbit/s is above the 4800 Mbit/s that the TRM states as the maximum for LPDDR5 (Part 2, 7.1 and
  7.3.2). It is the top set point of the vendor trainer itself on these boards, and the open trainer follows
  it.
- All four boards ran on the drive strength, termination and reference voltage settings of the first 8 GB
  board.

### LPDDR4X

Two channels, at 4224 Mbit/s (CK 2112 MHz), the frequency the vendor trainer uses on these boards. One board
is not named: it is "the unknown board".

| Board | Memory IC | Configuration | Passed with the open trainer | Last tested |
|---|---|---|---|---|
| ArmSoM Sige5 | Rocfour MC4X2GM32CQ200A-42T | 8 GB: 2 channels x 2 ranks, 8-bit dies (byte mode) | 100 cold starts with a memory check; full pattern test over 8 GB, 2 passes; Linux from RAM (7937 MB), `stress-ng` 60 min | 2026-12-31 |
| Luckfox Omni3576 | not known yet | 8 GB: 2 channels x 2 ranks, 8-bit dies (byte mode) | the same | 2026-12-31 |
| "unknown board" | not known yet | 8 GB: 2 channels x 2 ranks, 16-bit dies | the same | 2026-12-31 |

- The windows were not compared with the vendor trainer's on these boards. The reference voltages that the
  tuning chooses were: they are within a few codes of the vendor trainer's on each board
  ([docs/lpddr4.md](docs/lpddr4.md)).
- All three boards ran on one set of drive strength, termination and reference voltage settings: the vendor
  trainer uses the same values on all three.
- One rank per channel was tried on each board by letting the trainer use only the first rank: 4 GB, the
  pattern test and Linux pass. No board with one rank was tested.

How the numbers were taken, the comparisons line by line, and what each test does:
[results/README.md](results/README.md).

## How it works

The payload is about 39 KB of C and a little assembly, with no dependencies. The boot ROM loads it into SRAM
as the first loader stage ("0x471"), calls it at EL3, and after its return loads the next stage into DRAM.
The blocks are the steps of one run, in order, with the source file of each:

```mermaid
flowchart TB
    start === a1 ~~~ init === a2 ~~~ train === a3 ~~~ finish
    a1["▼"]:::arrow
    a2["▼"]:::arrow
    a3["▼"]:::arrow
    classDef arrow fill:none,stroke:none,font-size:56px,line-height:46px

    subgraph start ["<b>Start</b>"]
        direction LR
        rom(["<b>Boot ROM</b><br/>loads the payload<br/>(0x471) into SRAM<br/>and calls it at EL3"])
        entry["<b>Entry</b><br/>own stack,<br/>exception vectors<br/><code>start.S</code>, <code>exc.c</code>,<br/><code>link.ld</code>"]
        cons["<b>Console and timer</b><br/>UART0, 24 MHz counter,<br/>instruction cache<br/><code>uart.c</code>, <code>timer.c</code>,<br/><code>main.c</code>"]
        survey["<b>Survey</b><br/>read-only dump<br/>of the DDR blocks<br/><code>survey.c</code>"]
        rom --> entry --> cons --> survey
    end

    subgraph init ["<b>Initialisation and detection</b>"]
        direction LR
        soc["<b>SoC preparation</b><br/>firewall and GRF<br/>writes, plain address<br/>map, DDR pads out<br/>of retention<br/><code>soc_prepare()</code><br/>in <code>lp5init.c</code>"]
        init0["<b>Initialisation,<br/>detection pass</b><br/>both channels<br/>at 528 MHz, for an<br/>assumed memory<br/><code>lp5_init(0)</code><br/>in <code>lp5init.c</code>"]
        det["<b>Detection</b><br/>channels, ranks,<br/>die width and density,<br/>read from the<br/>mode registers<br/><code>lp5_detect()</code><br/>in <code>train.c</code>"]
        init1["<b>Initialisation,<br/>final pass</b><br/>again from the reset,<br/>at 2736 MHz, for the<br/>detected memory<br/><code>lp5_init(1)</code><br/>in <code>lp5init.c</code>, values:<br/><code>tools/gen_point.py</code>"]
        soc --> init0 --> det --> init1
    end

    subgraph train ["<b>Training and tuning</b>"]
        direction LR
        t1["<b>Training</b><br/>per channel:<br/>read-delay sweep,<br/>read training,<br/>write training"]
        t2["<b>PRBS fine tuning</b><br/>delays moved to the<br/>centre of the eye;<br/>a failed run<br/>is repeated"]
        t3["<b>Walking-bit test</b><br/>at the start<br/>of each channel"]
        t4["<b>Tuning</b><br/>reference voltages<br/>of receivers and<br/>memory, receiver<br/>offset and duty"]
        t5["<b>Run-time settings</b><br/>refresh timing for<br/>the memory size,<br/>periodic write<br/>training on"]
        t1 --> t2 --> t3 --> t4 --> t5
    end

    subgraph finish ["<b>Hand-over, test and return</b>"]
        direction LR
        t6["<b>Hand-over</b><br/>address map of the<br/>two channels, memory<br/>description in the<br/>OS registers<br/><code>handover()</code><br/>in <code>train.c</code>"]
        t7["<b>Address test</b><br/>over all of<br/>the memory<br/><code>addr_test()</code><br/>in <code>train.c</code>"]
        ret["<b>Return<br/>to the boot ROM</b><br/>0: the memory works<br/>1, 6, 7 or 0xe0+n:<br/>a step failed, FAIL<br/>line on the console<br/><code>main.c</code>,<br/><code>bail()</code> in <code>start.S</code>"]
        next(["<b>Boot ROM</b><br/>after a 0: loads the<br/>next stage (0x472)<br/>into DRAM<br/>and starts it"])
        t6 --> t7 --> ret --> next
    end

    linkStyle 0,2,4 stroke-width:8px
```

Everything from "Training" to "Address test" is `train_and_test()` in `src/train.c`.

The diagram shows the path for LPDDR5. If no LPDDR5 memory answers in the detection, the two initialisation
passes and the detection run again for LPDDR4X (`lp4_init()` in `lp4init.c`, at 528 and then 2112 MHz, values
from `tools/lp4model.py`); training, tuning, hand-over and tests are the same code for both memory types.

A run takes 0.6 to 0.9 s, measured by `tools/run.py` from the start of the USB upload to the return to the
boot ROM. [docs/how-it-works.md](docs/how-it-works.md) follows the code through every step, with the TRM
section each step implements and what is taken from the vendor trainer's behaviour instead.

## Warnings

- The trainer writes drive strength, termination and reference voltage settings. The values in this repository
  are the ones the vendor trainer uses on the test boards: for LPDDR5 those of the first 8 GB board, for
  LPDDR4X those of the three LPDDR4X boards. Do not change them, and do not run this on another board design,
  without knowing what that board needs: wrong values can damage hardware.
- LPDDR4X runs at one frequency and was tested on boards with two ranks per channel only. LPDDR4 with 1.1 V
  signalling is not supported. The trainer stops with a message if channel 0 answers neither as LPDDR5 nor
  as LPDDR4X.
- Nothing here writes to storage. Keep it that way while testing: load over USB into RAM.

## Quick start

You need an RK3576 board with LPDDR5 or LPDDR4X in Maskrom mode on USB, `rkdeveloptool`, Python 3 and LLVM: `clang`,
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
| `src/` | the trainer. Start with the header of `src/main.c`, which lists the steps of a run and the file of each; `lp5init.c` is the initialisation for LPDDR5 and `lp4init.c` for LPDDR4X, `train.c` detection, training, tests and hand-over for both |
| `tools/` | the generators of the register values (`gen_point.py` and `lp5model.py` for LPDDR5, `lp4model.py` for LPDDR4X), the loader packer (`mkldr.py`) and the bench automation; one line per script in [tools/README.md](tools/README.md) |
| `docs/` | [how it works](docs/how-it-works.md), [status](docs/status.md), [building and testing](docs/testing.md), [bench setup](docs/bench.md), [what the ROCK 4D needed](docs/rock4d.md), [LPDDR4X](docs/lpddr4.md) |
| `research/` | the notes the code is based on: TRM register and timing notes, and the analysis of the vendor trainer; index in [research/README.md](research/README.md) |
| `traces/` | register writes of the vendor trainer recorded on the test boards; described in [traces/README.md](traces/README.md) |
| `results/` | console logs and training result captures of both trainers on the boards, and their comparison; the logs are from builds of 2026-12-28 or before; later runs are listed as counts. `results/comparison/`: both trainers under the same speed and stress tests |

## Where the knowledge comes from

At first the work used documents and open-source code only: the public RK3576 TRM, LPDDR5 datasheets, and
open code such as U-Boot, Linux and TF-A. In that phase Rockchip's trainer was only run, unchanged, and its
console output read. In the second phase Rockchip's `ddr-v1.15` trainer was studied as well: its
disassembly, and the register writes it makes on hardware. The notes from that study are in
`research/blob/` and the recorded writes in `traces/`. LPDDR4X support was added after that, from the
register writes and register values of Rockchip's trainer recorded on LPDDR4X boards; no LPDDR4X document
was read for it. Rockchip's binary, its disassembly, the TRM and the datasheets are not part of this
repository. The sources are listed in
[research/SOURCES.md](research/SOURCES.md).

## License

GPL-2.0-or-later, see [LICENSE](LICENSE). Copyright (C) 2026 Minnie Mann.

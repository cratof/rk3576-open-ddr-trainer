# LPDDR4X

LPDDR4X support is newer and less complete than LPDDR5 support: one frequency, and tested on boards with two
ranks per channel only ("What is missing" below). LPDDR5 is not affected by it: the LPDDR5 path runs first
and unchanged, and LPDDR4X is tried only when no LPDDR5 memory answers.

## What works

Tested on three boards, loaded over USB in Maskrom mode. One of them is not named here: it is "the unknown
board".

| Board | Memory | Tested |
|---|---|---|
| ArmSoM Sige5 | Rocfour MC4X2GM32CQ200A-42T: 8 GB LPDDR4X, 2 channels x 2 ranks, byte-mode dies | with a debug probe: register dumps, 100 cold starts, the pattern test, Linux from RAM |
| Luckfox Omni3576 | part not known yet: 8 GB LPDDR4X, 2 channels x 2 ranks, byte-mode dies | without a probe: console and the register dump stage, 100 cold starts, the pattern test, Linux from RAM |
| "unknown board" | part not known yet: 8 GB LPDDR4X, 2 channels x 2 ranks, 16-bit dies | without a probe: console and the register dump stage, 100 cold starts, the pattern test, Linux from RAM |

- detection at CK 528 MHz without termination: ranks, density and die width from MR8, into the same `geom[]`
  as for LPDDR5;
- init of both channels at CK 2112 MHz (4224 Mbit/s), the frequency the vendor trainer uses on these boards,
  with termination in the memory and in the PHY, for byte-mode and for 16-bit dies;
- read training, write training and the PRBS fine tuning of both ranks; the read delay found is the vendor
  trainer's (`ttot 16` on the Sige5 and the Omni3576, 16 or 18 on the unknown board);
- the tuning of the reference voltages and of the receivers (`tune_channel()`), with results next to the
  vendor trainer's on the same board. Sige5: receiver reference 24.1 to 25.8 % (vendor 24.9 and 25.8 %), strobe
  receiver reference 28.2 to 30.7 % (27.8 and 29.6 %), the memory's reference 24.8 or 25.8 % (25.8 %). Unknown board:
  26.6 and 27.4 % (26.6 %), 29.9 to 33.2 % (30.0 and 32.1 %), 21.8 and 22.8 % (22.8 %). Omni3576: 25.8 and
  26.6 % (25.8 %), 29.1 and 32.4 % (27.8 and 32.1 %), 22.8 to 24.8 % (22.8 to 24.8 %);
- cold starts in a row, each with a check stage behind the trainer that writes 256 MB and verifies it twice:
  100 of 100 pass on each of the three boards, and no PRBS run had to be repeated
  ([../results/README.md](../results/README.md), "Runs of 2026-12-31 on five boards");
- the walking-bit test, the hand-over (address map and OS registers, same values as the vendor trainer leaves
  on each board) and the address test over all 8192 MB;
- the full pattern test: 8192 MB, 0 wrong words on all three boards at 2112 MHz, with one pass
  (`MEMTEST_FULL=1`) and with two; on the Sige5 also without the tuning and at 528 MHz;
- Linux on all three boards, started from RAM on top of this trainer (U-Boot and TF-A built for the board as
  second stage, the test kernel and initrd of `make linux-memtest`; mainline U-Boot, and for the unknown
  board a fork of it that has a configuration for that board): 7937 MB, `stress-ng` with verification
  passes, for 60 minutes on each of the three boards;
- one rank per channel, on these two-rank boards: a build with `EXTRA=-DFORCE_RANKS=1` uses rank 0 alone.
  On all three it trains at 2112 MHz, hands over 4096 MB, passes the address test and the full pattern test
  over 4096 MB, and Linux boots with 3919 MB and passes `stress-ng` for 2 minutes. What is assumed for one
  rank is under "What is missing";
- `EXTRA=-DLP4_FULL_SPEED=0` builds a trainer that stays at 528 MHz, with the low-frequency write training.

The register values of the points are computed by `tools/lp4model.py`, the LPDDR4X counterpart of
`tools/lp5model.py`, and `python3 tools/lp4model.py check` (run by every build) compares it with what the
vendor trainer wrote on both boards: four frequencies, both die widths. Its header says what it is fitted to
and where it ends.

After a run the controller's registers equal the set the vendor trainer leaves for the same frequency on the
same board, except for:

- what this trainer does not set up for LPDDR5 either ([status.md](status.md)): the low-power end state
  (`PWRCTL` and the low-power controls in DDR_GRF), and the second PLL and the three other frequency sets,
  which the vendor trainer prepares for frequency scaling;
- results of training and tuning: MR14 in `INITMR3`, the read delay in `DFITMG0`;
- `DRAMSET1TMG14.t_xsr` at 2112 MHz on the Sige5: 0x260 here, which is the refresh time of the density plus
  7.5 ns; the vendor trainer leaves 0x360, the low 8 bits of that value under the upper bits of its start
  value;
- `ZQCTL0.zq_resistor_shared` on the unknown board: the vendor trainer leaves it set on the two boards with byte-mode
  dies and clear on the unknown board, and what it decides that by is not known. This trainer sets it everywhere: the
  ranks are then calibrated one after the other, which is right with and without a shared resistor.

## What is missing

- **Other frequencies.** The vendor trainer also prepares 528, 1068 and 1560 MHz for frequency scaling. The
  model computes the controller's timing for them; the PHY and mode register settings of 1068 and 1560 MHz
  are not known, and the trainer fills no second frequency set.
- **A board with one rank.** One rank per channel is implemented but was never compared with the vendor
  trainer, because all three boards have two. Three things are assumed (`lp4_ctl_addrmap()`, `handover()`):
  the controller's address map, which is the two-rank map changed the way the LPDDR5 maps for one and two
  ranks differ; the address decoding words of the hand-over, by the same rule; and the mode register values
  of rank 0, which are those of rank 0 on a two-rank board. The vendor trainer may choose another
  termination for a single rank, as it does for LPDDR5. The test on rank 0 of a two-rank board shows that
  the map and the decoding are right; it does not show the signals of a board without a second rank.
- **Other geometries.** Two ranks with different row bits, ranks of different die width and channels of
  different die width are refused with a FAIL line.
- **Other boards.** Drive strength, termination and reference voltages are the values the vendor trainer
  ddr-v1.15 uses on the three boards above (the same on all three; read from its registers on each).
- **LPDDR4 with 1.1 V signalling** (not LPDDR4X): no board, nothing done.

## How it is built in

`trainer_main()` (`src/main.c`):

    lp5_init(0), lp5_detect()            LPDDR5 answers: lp5_init(1), as before
                                         no answer on channel 0:
    lp4_init(0), lp5_detect()            LPDDR4X answers: lp4_init(1)
    train_and_test()

- `src/lp4init.c` is the LPDDR4X init. It has the frame of `lp5_init()` and calls the steps that are the same
  for both types in `src/lp5init.c` (`src/init.h` lists them). The file's header lists what differs.
- `tools/lp4model.py` writes the four points of `src/lp4init.c` to `build/lp4_point.h`: CK 528 and 2112 MHz,
  each for 16-bit and for byte-mode dies.
- `lp5_detect()` and `train_and_test()` in `src/train.c` serve both types. `mem_lp4` selects the few places that
  differ: the controller's read-enable time that goes with a value of the read-delay sweep
  (`DFI_RDDATA_EN()`), the density table of MR8, the refresh times, and the memory type, bank field and address
  masks of the hand-over.

## How the LPDDR4X init differs from the LPDDR5 init

All from the vendor trainer's sequence on the Sige5, `traces/blob-v1.15-writes-sige5.txt`, compared line by
line with its LPDDR5 traces: the code addresses are the same, so every difference is a value or a branch.
(Its LPDDR4X attempt is also at the start of every LPDDR5 trace, because it tries LPDDR4X first.) Everything
else in init, training and tuning is the same for both memory types:

| Step | LPDDR5 | LPDDR4X |
|---|---|---|
| PHY clock mode (`CLKMODE_CON`) | 2 or 4 (clk_dfi : CK : WCK) | 1 (clk_dfi : CK : DQS = 1:2:2) |
| Controller | `MSTR0.lpddr5`, `MSTR4.wck_on`, `TMGCFG` | `MSTR0.lpddr4`, `ZQCTL0.zq_resistor_shared` |
| Memory init | by software: `MRCTRL0.sw_init_int`, chip select pulse from the GRF, all mode registers | by the controller, with MR1, MR2, MR3 and MR13 from `INITMR0`/`1`; software waits for normal operating mode |
| Mode registers written by software | MR1 to MR41 | MR13 (set point 1), MR11, MR12, MR22; after the switch to the PLL MR13 (set point 0) and MR14 |
| ZQ calibration | memory, then PHY, then the switch to the PLL | PHY, the switch to the PLL, then memory |
| Switch to the PLL | with a reset of the PHY's clock divider | without |
| PHY registers | WCK settings, `LP5_MR_OP0..2` | `LP4_MR_OP0`/`1`, `CAL_CON4` |
| Read-delay sweep | `dfi_t_rddata_en` = (read latency + value) x CK ratio | read latency - 3 + value |
| Termination of the clock and command lines | MR11 and MR17, per rank | MR11 for both ranks and MR22 per rank: rank 1 does not terminate the clock and the command lines, which the ranks share. These are the values the vendor trainer leaves at the end; in its init pass rank 1 gets MR11 without the command line field and the MR22 of rank 0 |
| Write training above 532 MHz | `CAL_CON5.wrtrn_cyc_th` from the DLL's lock value | stays at 31 |
| PRBS fine tuning | through the memory's FIFO with `PRBS_MPC_MODE_APB` and `phy_train_en` | without both; `SCHD_CMD_GATING0`, `PRBS_CON8` and the write latency in `PRBS_CON1` are set first |
| The memory's reference for its data receivers | MR14 and MR15, 0.5 % of VDDQ per code | MR14 alone, 0.6 % per code from 15 %; the result also goes to `INITMR3`. (The vendor trainer writes the code to MR15 too, which is another register in LPDDR4; this trainer does not.) |

## Tests

With a debug probe:

    BENCH_LOCAL=<settings of the LPDDR4X bench> python3 tools/run.py build/open-ddr-loader.bin --label L --expect 'stage6 done' --dump

Without one, the register dump stage (`make regdump472`, [testing.md](testing.md)) prints the registers on
the console after the trainer; `tools/regdump472/parse.py` makes the same `regs.json` of the log. This is how
the registers of the unknown board and the Omni3576 were read, after the vendor trainer and after this one.

The LPDDR5 boards were run again after every change of shared code: the trainer passes on the 8 GB board and
on the ROCK 4D, and the register dumps equal those of `main` except for training results and status
read-backs. The long tests were then repeated on both with the code that has LPDDR4X support: 100 of 100
cold starts, the full pattern test with two passes, one hour of stressapptest and one hour of memtester, all
without an error ([../results/README.md](../results/README.md), "Runs of 2026-12-31 on five boards").

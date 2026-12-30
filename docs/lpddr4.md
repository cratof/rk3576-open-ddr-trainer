# LPDDR4X: work in progress

State of the branch `lpddr4`. LPDDR5 is not affected by it: the LPDDR5 path runs first and unchanged, and
LPDDR4X is tried only when no LPDDR5 memory answers.

## What works

On an ArmSoM Sige5 (8 GB LPDDR4X, 2 channels x 2 ranks, byte-mode dies), loaded over USB in Maskrom mode:

- detection at CK 528 MHz without termination: ranks, density and die width from MR8, into the same `geom[]`
  as for LPDDR5;
- init of both channels at CK 2112 MHz (4224 Mbit/s), the frequency the vendor trainer uses on this board, with
  termination in the memory and in the PHY;
- read training, write training and the PRBS fine tuning of both ranks; the read delay found is the vendor
  trainer's (`ttot 16`);
- the tuning of the reference voltages and of the receivers (`tune_channel()`), with results next to the
  vendor trainer's on the same board: receiver reference 24.1 to 25.8 % (vendor 24.9 and 25.8 %), strobe
  receiver reference 28.2 to 30.7 % (27.8 and 29.6 %), the memory's reference 24.8 or 25.8 % (25.8 %);
- ten cold starts in a row pass;
- the walking-bit test, the hand-over (address map and OS registers, same values as the vendor trainer leaves)
  and the address test over all 8192 MB;
- the full pattern test (`MEMTEST_FULL=1`): 8192 MB, 0 wrong words, at 2112 MHz with and without the tuning
  and at 528 MHz;
- `EXTRA=-DLP4_FULL_SPEED=0` builds a trainer that stays at 528 MHz, with the low-frequency write training.

After a run the controller's registers equal the set the vendor trainer leaves for the same frequency, except
for:

- the low-power settings this trainer does not make for LPDDR5 either (`PWRCTL`, and `PWRTMG` at 528 MHz);
- MR14 in `INITMR3`, a result of the tuning;
- `DRAMSET1TMG14.t_xsr` at 2112 MHz: 0x260 here, which is the refresh time of the density plus 7.5 ns; the
  vendor trainer leaves 0x360, the low 8 bits of that value under the upper bits of its start value.

## What is missing

- **A timing model.** The register values of the points are copied from the vendor trainer's writes
  (`lp4_points[]` in `src/lp4init.c`). An LPDDR4 counterpart of `tools/lp5model.py` is to compute them.
- **16-bit dies above 528 MHz.** The vendor trainer's values for 2112 MHz were recorded on byte-mode dies, which
  have other latencies. A board with 16-bit dies is brought up at 528 MHz.
- **Other frequencies.** The vendor trainer also prepares 1068 and 1560 MHz for frequency scaling.
- **Other geometries.** Only two ranks with equal row bits: the address map for one rank is not known
  (`lp4_ctl_addrmap()`).
- **Other boards.** Drive strength, termination and reference voltages are the vendor trainer's values for
  this one board.
- **LPDDR4 with 1.1 V signalling** (not LPDDR4X): no board, nothing done.
- **A boot of the next stage.** U-Boot and Linux were not started on the Sige5 after this trainer.

## How it is built in

`trainer_main()` (`src/main.c`):

    lp5_init(0), lp5_detect()            LPDDR5 answers: lp5_init(1), as before
                                         no answer on channel 0:
    lp4_init(0), lp5_detect()            LPDDR4X answers: lp4_init(1)
    train_and_test()

- `src/lp4init.c` is the LPDDR4X init. It has the frame of `lp5_init()` and calls the steps that are the same
  for both types in `src/lp5init.c` (`src/init.h` lists them). The file's header lists what differs.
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
| Mode register 11 | one value | rank 1 gets the data line field only: the command lines are terminated in rank 0 |
| Write training above 532 MHz | `CAL_CON5.wrtrn_cyc_th` from the DLL's lock value | stays at 31 |
| PRBS fine tuning | through the memory's FIFO with `PRBS_MPC_MODE_APB` and `phy_train_en` | without both; `SCHD_CMD_GATING0`, `PRBS_CON8` and the write latency in `PRBS_CON1` are set first |
| The memory's reference for its data receivers | MR14 and MR15, 0.5 % of VDDQ per code | MR14 alone, 0.6 % per code from 15 %; the result also goes to `INITMR3`. (The vendor trainer writes the code to MR15 too, which is another register in LPDDR4; this trainer does not.) |

## Tests

    BENCH_LOCAL=<settings of the LPDDR4X bench> python3 tools/run.py build/open-ddr-loader.bin --label L --expect 'stage6 done' --dump

The LPDDR5 boards were run again after every change of shared code: the trainer passes on the 8 GB board and
on the ROCK 4D, and the register dumps equal those of `main` except for training results and status
read-backs. Cold-start loops and the long pattern tests were not repeated on them.

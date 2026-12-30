# LPDDR4X: work in progress

State of the branch `lpddr4`. LPDDR5 is not affected by it: the LPDDR5 path runs first and unchanged, and
LPDDR4X is tried only when no LPDDR5 memory answers.

## What works

On an ArmSoM Sige5 (8 GB LPDDR4X, 2 channels x 2 ranks, byte-mode dies), loaded over USB in Maskrom mode:

- init of both channels at CK 528 MHz, without termination;
- detection: ranks, density and die width from MR8, into the same `geom[]` as for LPDDR5;
- the low-frequency write training (`wr_train_low()`), the walking-bit test, the hand-over (address map and
  OS registers, same values as the vendor trainer leaves) and the address test over all 8192 MB;
- the full pattern test (`MEMTEST_FULL=1`): 8192 MB, 0 wrong words.

After such a run the controller's registers equal the 528 MHz set the vendor trainer leaves on the same board,
except for the low-power settings this trainer does not make for LPDDR5 either (`PWRCTL`, `PWRTMG`).

## What is missing

- **Any frequency above 528 MHz.** The vendor trainer runs this board at CK 2112 MHz. That needs termination,
  the training steps of that speed, and the move of the memory to the new frequency through its frequency set
  points. Not studied yet.
- **A timing model.** The register values of the one point are copied from the vendor trainer's writes
  (`lp4_points[]` in `src/lp4init.c`). An LPDDR4 counterpart of `tools/lp5model.py` is to compute them.
- **Other geometries.** Only two ranks with equal row bits: the address map for one rank is not known
  (`lp4_ctl_addrmap()`). 16-bit dies were not on the bench; the detection pass runs with their values.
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

All from the vendor trainer's sequence (`research/lpddr4/first-look.md`; its LPDDR4X attempt is also at the
start of every trace in `traces/`, because it tries LPDDR4X before LPDDR5):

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

## Tests

    BENCH_LOCAL=<settings of the LPDDR4X bench> python3 tools/run.py build/open-ddr-loader.bin --label L --expect 'stage6 done' --dump

The LPDDR5 boards were run again after every change of shared code: the trainer passes on the 8 GB board and
on the ROCK 4D, and the register dumps equal those of `main` except for training results and status
read-backs. Cold-start loops and the long pattern tests were not repeated on them.

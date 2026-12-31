# Radxa ROCK 4D: what a one-rank board needed

The ROCK 4D has 4 GB of LPDDR5 (SK hynix H58G56BK7BX068): two channels with one rank each, 16-bit dies. The
trainer was written on the 8 GB board, which has two ranks per channel and byte-mode dies, so the ROCK 4D was
the first board with one rank. This note records what it needed and what was measured on it.

## Summary

- **Since the fixes of 2026-12-29 the board passed every test made on it.** On 2026-12-29: 100 of 100 cold
  runs pass, the retention check finds 0 wrong words in 4 of 4 runs, a full pattern test over 4 GB passes,
  and Linux started from RAM passes 2 min of `stress-ng`, and one hour each of stressapptest and
  memtester ([../results/comparison/README.md](../results/comparison/README.md)). On 2026-12-31, with the
  code that also serves LPDDR4X, the 100 cold starts, the pattern test (two passes) and the two one-hour
  stress tests passed again.
- **Seven changes came out of the work on this board** (table below). They were found by comparing the
  register writes of both trainers on this board and by reading the TRM's training sequence again.
- **The data loss that was seen without periodic write training is not explained, and it is not tied to that
  step alone.** With the code as it was before 2026-12-29 (build ID `fc704a6`) the memory lost data within 30 s
  whenever periodic write training was left out. With the code of 2026-12-29 the 30 s retention check found no loss
  without it either (5 of 5 runs). Periodic write training stays on: the TRM lists it and the vendor trainer
  enables it.

The board runs on the drive strength, termination and reference voltage tables of the 8 GB board
(`BOARD_NO_ODT` and `BOARD_ODT` in `tools/gen_point.py`), apart from the WCK termination below.

## What was changed

| What | Where | Reason |
|---|---|---|
| `CAL_CON0.wr_per_rank_en` cleared on a channel with one rank | `phy_config()`, `src/lp5init.c` | the vendor trainer's value on this board. The bit selects write delays per rank, which needs write training of two ranks |
| MR18 OP[2:0], the WCK termination in the memory: code 6 (40 ohm) for one rank, where the table has code 3 (80 ohm) for each of two | `mr18()`, `src/lp5init.c` | the vendor trainer's value on this board |
| `DERATECTL0.derate_enable` set at the end of the final init pass | `lp5_init()`, `src/lp5init.c` | the timings of the operating point are computed for temperature derating, and the vendor trainer ends with the bit set |
| `CAL_CON0.cal_vtc_en` set again after PRBS fine tuning | `prbs_run()`, `src/train.c` | PRBS fine tuning must not leave the PHY's delay tracking off |
| `RFSHCTL0.refresh_update_level` toggled once after every change of refresh settings: when automatic refresh is switched off and on around a training, and after the refresh timings of the fitted memory are written | `train_entry()`, `train_exit()`, `prbs_run()`, `set_refresh()`, `src/train.c` | the controller takes changed refresh registers over when the bit changes (TRM `DDRCTL_RFSHCTL0`). `set_refresh()` makes the last change of a run, so no later toggle would apply its values |
| Periodic write training in the PHY at the end of training, above 1065 MHz: `periodic_wrtrn_en` for each fitted rank, an interval of 24000000 periods of the 24 MHz oscillator (1 s) in `SCHD_TRAIN_CON1`, then `periodic_en` | the end of `train_and_test()`, `src/train.c` | TRM 7.6.5 and 7.6.5.5; the vendor trainer makes the same three writes |
| After that, above 1065 MHz: `SCHD_TRAIN_CON0.dvfs_wrtrn_en` for each fitted rank, then `CAL_CON0.dvfs_wr_train_en` | the end of `train_and_test()`, `src/train.c` | TRM 7.6.5 ("Setting after training") and 7.6.5.6; the vendor trainer's last write to each PHY. `CAL_CON0` then reads 0x5cd606e8 on this board, the value the vendor trainer writes |

Which of these the board needs was not tested one by one, beyond the measurements below.

## The data loss: measurements of 2026-12-29

**Result: with the code of 2026-12-29 the retention check found 0 wrong words with periodic write training (4 of 4
runs) and without it (5 of 5 runs). Why older code loses data without it is not known.**

The test is the retention check: write a pattern to 256 MB, verify, leave the memory alone for 30 s, verify
again (`make EXTRA='-DMEMTEST_FULL=1 -DRETENTION=30'`, see [testing.md](testing.md)). "Left out" means a
build without the three writes of periodic write training. A run counts as bad if the second verify finds
wrong words.

| Code | Periodic write training | Runs | Bad runs |
|---|---|---|---|
| code of 2026-12-29 | on | 4 | 0 |
| code of 2026-12-29 | left out | 5 | 0 |
| code of 2026-12-29, but without the toggle in `set_refresh()` and with a fixed pause of 1 ms before every PRBS repeat | left out | 2 | 0 |
| code of 2026-12-29, but with failed PRBS runs repeated as in `fc704a6`: at once, up to three runs | left out | 3 | 2 |
| `fc704a6` with one group of the later changes: only entry, fault handling and timer, only init, or only training | left out | 1 each | all 3 |
| `fc704a6` | left out | 6: 2 as it is, 2 with `dvfs_wrtrn_en` kept, 2 with `dvfs_wr_train_en` added as well | 6, with 847 to 1743 wrong words |

The later changes are those between `fc704a6` and the code of 2026-12-29. The training group holds, among others,
the toggle in `set_refresh()`, `dvfs_wr_train_en` and the handling of timeouts. The change of the PRBS repeats
(a pause before a repeat and up to 8 runs, [testing.md](testing.md)) came last and is in none of the
three groups.

What follows:

- The toggle of `refresh_update_level` in `set_refresh()` does not explain the loss: the training group with
  it still lost data, and the code of 2026-12-29 without it does not.
- The loss is not strictly tied to periodic write training: the same three writes are left out in every row
  but the first.
- It reacts to changes that have no obvious relation to refresh or to write training, and no single group
  of changes removes it.

What does not follow:

- That periodic write training can be left out. The rows have 1 to 6 runs of 30 s each on one board, and the
  mechanism is not understood.
- That the cause is fixed. Nothing here identifies it.

Earlier observations, made in December 2026 with builds that had no periodic write training, and not
repeated since (the code of these experiments is not in `src/train.c` any more):

- The count of wrong words was the same with the controller's automatic refresh switched off on purpose.
- The vendor trainer holds the data on this board, with per-bank refresh as well (`RFSHMOD0` = 0x136 in
  both): the same check as a second loader stage behind it (`make ret472`) finds 0 wrong words.
- The open trainer held the data with the controller switched to all-bank refresh. That build cleared
  `RFSHMOD0.per_bank_refresh` in a programming window although the TRM marks the field Static, so what it
  changed in the controller is not certain.
- Writing the vendor trainer's end-state PHY values into the open trainer's end state over SWD
  (`tools/rock4d/xplant.py`) made the memory hold its data. Narrowing the set left `SCHD_TRAIN_CON0` and
  `SCHD_TRAIN_CON1`, which is how the missing periodic write training was found.

## What still differs from the vendor trainer at the end of training

Line numbers are those of `traces/blob-v1.15-writes-rock4d.txt`.

- `DVFS0_SCHD_TIME_CON3` and `DVFS1_SCHD_TIME_CON3`: the vendor trainer writes 0x02024401 to both (lines 21749
  and 21750 for channel 0). The open trainer leaves them: the TRM asks for these enables only when the PHY's
  frequency sets DVFS0 and DVFS1 are used (7.6.5.6), and this trainer runs on the base set alone.
- `RFSHCTL0` ends as 0x10 here and as 0x00 after the vendor trainer (its last writes to channel 0 are lines
  21641 and 21642). The toggle in `set_refresh()` is one that the vendor trainer does not have. The TRM gives
  a meaning to a change of `refresh_update_level`, in either direction, and none to its level.
- `set_refresh()` writes `DRAMSET1TMG14.t_xsr` as a whole: 0x0c5 for this memory. The vendor trainer's
  register ends as 0x1c5, because it replaces only the low eight bits of the table value 0x10a
  (`research/blob/2-ctl-phy-config.md`).

## Two things in the console log of this board

Both are explained in [testing.md](testing.md), and neither is special to this board.

- A ZQ line of the init (`init ch1: PHY ZQ codes:` and so on) often ends with `zq_mon 1` here, in runs
  that then pass every test. The flag is printed and not judged.
- With the payload of build `fc704a6`, 1 of 40 cold runs ended with return code 7 after three failed PRBS
  runs in a row, and 1 of 20 with a build that had the same training code. The current code pauses before a
  repeat and allows more runs: in the 100 cold runs above, 28 of the 800 applied PRBS steps needed a second
  run and one of them a third.

## Linux on the ROCK 4D

Linux was started from RAM only: the SWD adapter of the bench sits in the microSD slot. The image was made
as [testing.md](testing.md) describes for `make linux-memtest`, from the second stage of a falcon-mode
installer loader built for the ROCK 4D (U-Boot SPL, TF-A, kernel and the ROCK 4D device tree in one FIT) with
its initrd replaced by the memory-test system (`tools/fit.py replace`). It boots with 3919 MB and passes
2 min of `stress-ng`. Longer runs were made with the Linux image of the comparison
([../results/comparison/README.md](../results/comparison/README.md)): one hour of stressapptest and one
hour of memtester, on 2026-12-29 and again on 2026-12-31, without an error.

A U-Boot second stage (SPL and U-Boot proper, as `make ufs-boot` uses on the 8 GB board) was tried once, with
the trainer as it was before the changes of the table: the trainer returned, and U-Boot SPL printed nothing.
This has not been repeated or investigated.

The logs and the window comparison with the vendor trainer are in
[../results/README.md](../results/README.md).

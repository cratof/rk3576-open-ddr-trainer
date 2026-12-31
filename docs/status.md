# Status

What works, what is not done and what is untested, as of the tests of 2026-12-31. The boards, their memory
and the measured numbers are in the [tables of the README](../README.md#tested-boards); how the numbers were
taken is in [results/README.md](../results/README.md). "The vendor trainer" is Rockchip's
`ddr-v1.15-b56024d209`.

All tests ran at room temperature. LPDDR5 ran at 5472 Mbit/s (WCK 2736 MHz) unless a line says otherwise,
LPDDR4X at 4224 Mbit/s (CK 2112 MHz). Most of this document is about LPDDR5, which was done first; what
LPDDR4X adds and lacks is in [lpddr4.md](lpddr4.md), and the sections below say where it differs.

## Which code was tested on which board

The code changed three times after the logs in `results/` and the window numbers in the README table were
taken (2026-12-28 and before):

1. **2026-12-29, fixes** (listed below).
2. **2026-12-30 and 31, LPDDR4X support** ([lpddr4.md](lpddr4.md)). For LPDDR5 it changes no register value:
   register dumps after a run on both LPDDR5 boards equal those from before, except for training results.
3. **2026-12-31, checks from two code reviews** (commit `bd10b39`): the range of `dfi_t_rddata_en`, the
   opening of every programming window, a timeout on rank 0 while the ranks are compared, channels that
   differ in die width or size, gaps in the search of the memory's reference voltage, failed trainings in the
   receiver searches. A failed init restores the APB clock divider, and a failed read-delay sweep ends with
   `train_exit()`. On a working board they change one console line: at 2736 MHz the read-delay sweep now
   ends at 15 (`pass 5..15`), because the value 17 would not fit the controller's field.

Which board ran which state:

| Board | Earlier builds | Fixes of 2026-12-29 | With LPDDR4X support (`0d22e94`) | With the review checks (`bd10b39`) |
|---|---|---|---|---|
| Radxa ROCK 4D | yes | yes | long tests | regression |
| 8 GB board, third memory IC | yes | yes | long tests | regression |
| First 8 GB board | yes | not connected | not connected | not connected |
| 8 GB board, second revision | yes | not connected | not connected | not connected |
| ArmSoM Sige5 (LPDDR4X) | | | long tests | regression |
| Luckfox Omni3576 (LPDDR4X) | | | long tests | not run |
| "unknown board" (LPDDR4X) | | | long tests | not run |

- **Long tests** (2026-12-31): 100 cold starts with a 256 MB check, the full pattern test with two passes,
  and stress in Linux: one hour each of `stressapptest` and `memtester` on the LPDDR5 boards, one hour of
  `stress-ng` on the LPDDR4X boards. All without an error. The counts are in
  [../results/README.md](../results/README.md), "Runs of 2026-12-31 on five boards".
- **Regression** (2026-12-31): one run with a register dump, which differs from the dump before the checks
  only in training results and status values, and 20 of 20 cold starts with the 256 MB check. On the 8 GB
  board also a build for 528 MHz, and two builds with an injected failure (below, "Written but untested").

The fixes of 2026-12-29:

- A failed PRBS run is repeated after a pause, with up to 8 runs, where it was repeated at once with up to
  three ([Failed PRBS runs](#failed-prbs-runs)).
- Entry and exit: the entry frame keeps x19 to x28, so the boot ROM gets them back after an exception too;
  the instruction cache is invalidated at the entry; the timer check is a loop that always ends; every
  failed run ends with a FAIL line that names the step and the return code.
- Init: the result of the PHY's ZQ calibration is read and printed; `RFSHMOD0`, `SCHED0` and `SCHED1` are
  written once; every failure prints one line with the channel and the step.
- Training: `CAL_CON0.dvfs_wr_train_en` is set at the end; `set_refresh()` toggles
  `RFSHCTL0.refresh_update_level`; a training or PRBS run that does not finish is a failure, and so are a
  read of MR8 or MR0 that times out and an MR8 with a reserved density code; the tenth "left" word of
  rank 1 goes to PHY offset `0x90c` and no longer to `DVFS0_CON5`.

| Board | With the code of 2026-12-29 | From earlier builds |
|---|---|---|
| Radxa ROCK 4D | `make test` passes, 4096 MB. 100 cold runs: 100 pass. Retention check (256 MB, verified again after 30 s): 0 wrong words in 4 of 4 runs. Full pattern test over 4 GB, 1 pass: 0 wrong words. Linux from RAM: 3919 MB, `stress-ng` 2 min passes | the windows and their comparison with the vendor trainer; the logs in `results/rock-4d/` |
| 8 GB board, third memory IC | `make test` passes, 8192 MB. 100 cold runs: 100 pass. A register dump after the run, compared with one from before the changes, differs only where it should: `DVFS0_CON5` keeps its reset value `0x40`, `CAL_CON0` has `dvfs_wr_train_en` set (`0x7cd606e8`), `RFSHCTL0` ends as `0x10`. Three more cold runs with a capture of the windows pass. Full pattern test over 8 GB, 2 passes: 0 wrong words. Linux from RAM: 7937 MB, `stress-ng` 30 min passes | the window numbers in the README; the logs in `results/8gb-board-scy/` |
| First 8 GB board | not tested: it was not connected | everything |
| 8 GB board, second revision | not tested: it was not connected | everything |

A build for `POINT=528` of the code with the review checks was run once on the 8 GB board with the third
memory IC: it passes, with 0 wrong words in the address test over 8192 MB.

The logs in `results/` show console lines of the earlier builds. They differ from the current ones in the
`timer:` line, in the `init chN: PHY ZQ codes` lines, which did not exist, in the end of the `prbs` lines,
and in the range of the `read chN:` line at 2736 MHz.

## Works

| Item | Evidence |
|---|---|
| Init, detection and training at 2736 MHz (LPDDR5) | Code of 2026-12-29, and again with LPDDR4X support: 100 of 100 cold runs on the ROCK 4D and 100 of 100 on the 8 GB board with the third memory IC. Earlier builds: `make test` on all four boards, with a failed run now and then ([Failed PRBS runs](#failed-prbs-runs)) |
| Memory detection: channels, ranks, die width, density | ROCK 4D: 2 channels x 1 rank, 16-bit dies, 4096 MB. First 8 GB board: 2 x 2 ranks, byte mode, 8192 MB. Its second revision and the unit with the third memory IC: 2 x 2 ranks, 16-bit dies, 8192 MB |
| Hand-over values | ROCK 4D and first 8 GB board: the address map words and `OS_REG2` / `OS_REG3` that the trainer prints are the ones the vendor trainer writes on the same board (`traces/`) |
| Tuning of reference voltages and receivers | The chosen reference voltages are close to what the vendor trainer prints on the same board: data receivers within one code, strobe receivers within two, memory within 1 % of VDDQ (published logs of both boards) |
| Windows against the vendor trainer | Earlier builds. ROCK 4D: read +2.6 steps, write -0.2 steps on average, worst single line -1.6 steps. First 8 GB board: read +2.4, write +0.4, worst single line -1.0. One step is about 1.95 ps |
| Full pattern test inside the payload | 0 wrong words. Code of 2026-12-29, and earlier builds: 1 pass over 4 GB on the ROCK 4D, 2 passes over 8 GB on the 8 GB board with the third memory IC. With LPDDR4X support: 2 passes on both. Earlier builds only: 2 passes over 8 GB on the other two 8 GB boards |
| Data retention, ROCK 4D | 256 MB written and verified again after 30 s: 0 wrong words in 4 of 4 runs with the code of 2026-12-29 |
| Linux from RAM | ROCK 4D: boots with 3919 MB, `stress-ng` 2 min passes (code of 2026-12-29, and earlier builds). The image was repacked from a falcon-mode installer loader built for the ROCK 4D (its SPL, kernel and device tree), see [rock4d.md](rock4d.md). 8 GB boards: boot with 7937 MB, as with the vendor trainer on the first one (the unit with the third memory IC with the code of 2026-12-29 and with earlier builds, the other two with earlier builds only) |
| Linux from the board's UFS, first 8 GB board | earlier build: boots with the trainer and U-Boot loaded over USB (`make ufs-boot`) |
| Stress under Linux, 8 GB boards | `stress-ng --vm 8 --vm-bytes 80% --verify` for 30 min passes. Code of 2026-12-29: the unit with the third memory IC, on the RAM test image. Earlier builds: the same unit and the second revision on the RAM test image, the first board on its installed system |
| Return to the boot ROM after an exception | on an 8 GB board, with a test build that overwrites x21 to x28 in `trainer_main()` and then executes an undefined instruction: the return code is 228 and x21 to x28 hold the boot ROM's values |
| One rank per channel on a two-rank board | earlier build: first 8 GB board built with `-DFORCE_RANKS=1`: trains, Linux boots with 3919 MB, `stress-ng` 2 min passes |
| Operating point 528 MHz | earlier build: `make POINT=528 test` passed on the first 8 GB board. Code with the review checks: one run passes on the unit with the third memory IC |
| Long stress under Linux, LPDDR5 | with LPDDR4X support, ROCK 4D and the 8 GB board with the third memory IC: `stressapptest` 1 h and four `memtester` processes 1 h, each over 80 % of the memory, no error |
| LPDDR4X at CK 2112 MHz | three boards with two ranks per channel, byte-mode dies on two and 16-bit dies on one: 100 of 100 cold starts on each, the full pattern test over 8192 MB with two passes, Linux from RAM with 7937 MB and `stress-ng` for 60 min. The hand-over values and the registers after a run equal the vendor trainer's on each board, with the exceptions listed in [lpddr4.md](lpddr4.md) |
| LPDDR4X with one rank per channel, on two-rank boards | built with `-DFORCE_RANKS=1` on the three boards: 4096 MB, the pattern test passes, Linux boots with 3919 MB and passes `stress-ng` 2 min. No board with one rank was tested |
| The same tests behind both trainers | Code of 2026-12-29, ROCK 4D and the 8 GB board with the third memory IC ([../results/comparison/README.md](../results/comparison/README.md)). With either trainer: 100 of 100 cold starts with a 256 MB check pass; `stressapptest` for 1 h and four `memtester` processes for 1 h, each over 80 % of the memory, find no error. tinymembench and STREAM in Linux: copy and fill the same within 0.5 %; one copy variant 1.2 % and 1.6 % faster behind the open trainer. The open trainer returns after 0.62 s and 0.75 s, the vendor trainer after 0.92 s and 1.06 s |

The earlier builds are of two ages. The windows against the vendor trainer, the pattern test and the 30 min
stress of the first 8 GB board, the `FORCE_RANKS` run and the 528 MHz run were made before the changes for the
ROCK 4D (one-rank settings, delay tracking after PRBS, derating, periodic write training). The tests of the
other three boards are from 2026-12-28, with the payload of that day (build IDs `2684e5b`, `914c8aa` and
`7810b2e`, one payload source). With that payload the first 8 GB board was tested in short form only:
`make test`, Linux from RAM with `stress-ng` 2 min, Linux from UFS, and four window captures (read
152 / 140 ps, write 149 / 133 ps). The 528 MHz run
and the `FORCE_RANKS` run have not been repeated, and the low-frequency write training, which only a build for
528 MHz runs, has changed since (the tenth word of rank 1).

## Failed PRBS runs

PRBS fine tuning is the step in which the PHY measures the eye of each rank with a pseudo-random pattern
and the trainer shifts the trained delays to the centre of that eye
([how-it-works.md](how-it-works.md), section 6, step 7). One cold run makes 16 PRBS runs whose result is
applied on a board with two ranks per channel, 8 on the ROCK 4D, and many more that only measure, in the
tuning. The 8 GB board in this section is the unit with the third memory IC.

**What failed.** With the training code as it was before these changes (build ID `fc704a6`, the same
payload source as `7810b2e`) a cold run failed now and then. That payload itself failed 1 of 40 runs
on the ROCK 4D and 3 of 40 on the 8 GB board. A build with that training code and the entry and init changes
of 2026-12-29 failed 1 of 20 on the ROCK 4D, and one single run outside the series. The picture was the same
every time. One PRBS run
reported margins of `0x3ff`, the largest value the field can hold, and a write run also its fail bits. The
code repeated such a run at once, up to three runs; all three failed, the payload returned 7 and no memory
was set up. The logs in `results/` do not show this: a run that passed printed nothing about repeats.

**How often.** Builds that printed every failed PRBS run showed that about 3 % of the runs fail although the
eye is open: 15 failed runs in 30 cold runs on the 8 GB board (16 applied PRBS runs each), 8 in 30 cold runs
on the ROCK 4D (8 each). A repeat that is started at once often fails as well. That is how three failures in
a row came about, in 5 of 100 cold runs. With a pause before the repeat a second failure was rare, but
failures can still come in a row: one diagnostic build, which paused about a millisecond between runs, needed
five runs for one step on the 8 GB board.

**What it is not.** The failures went on with the controller's MR4 reads paused during the runs
(`DERATECTL0.derate_mr4_pause_fc`) and with a pause of 500 us before every run. The controller's periodic
update requests are off in every build (`DFIUPD0.dis_auto_ctrlupd`, set in `ctl_config()`), so they are not
involved.

**What the vendor trainer does.** Its recorded register writes show the same repeats. Counted as starts of
the PRBS engine per call of its PRBS function, `traces/blob-v1.15-writes-rock4d.txt` has 149 runs, of which
16 are repeats, and `traces/blob-v1.15-writes-full.txt` has 282 runs, of which 31 are repeats (21 steps
with more than one run). Some of the 31 are at the ends of its reference voltage scan, where the eye really
is closed. It makes up to three runs of a step and returns no error whatever the last one says
(`research/blob/3-training.md`, section 6).

**What the code does now.** A failed run is repeated after a pause (1 ms before the first repeat, then twice as
long each time, up to 16 ms): up to 8 runs where the result is applied, up to 3 where the tuning only measures.
A run that does not finish at all is not repeated. Other than in the vendor trainer, a step whose last run fails
ends the training with a FAIL line. The console line of an applied step ends with the number of runs it took.
With this code 100 of 100 cold runs passed on the ROCK 4D and 100 of 100 on the 8 GB board (2026-12-29, default
build). In those runs, 55 of the 1600 applied PRBS steps on the 8 GB board needed a second run and two of them a
third; on the ROCK 4D 28 of 800 needed a second run and one of them a third. No step needed a fourth. In the
100 cold starts of 2026-12-31 it was 41 of 1600 (one a third run) and 20 of 800. On the three LPDDR4X boards
none of 4800 applied steps needed a second run.

**What is not known.** Why a PRBS run fails with an open eye. The repeats get around the failed runs and do
not explain them. A hundred cold runs per board also cannot show a failure that is rarer than that. On the
first 8 GB board and on its second revision none of this was measured.

## Limits stated by the TRM

- **Data rate.** The TRM gives 4800 Mbit/s as the maximum for LPDDR5 (Part 2, 7.1 and 7.3.2). The
  default point of this trainer is 5472 Mbit/s, above that figure. It is the top set point of the vendor
  trainer itself on these boards. No point between 528 MHz and that one has run on hardware.
- **Size.** The TRM gives 16 GB in total and two ranks per channel. Detection takes the density from MR8
  without checking the total against that limit.

## Not done

- **Other frequency set points.** The vendor trainer also trains 534, 1320 and 1968 MHz and leaves the results
  for run-time frequency scaling in DRAM at `0x40100000`. This trainer trains one point and writes no such
  data: a kernel that wants to change the DDR frequency will not find it.
- **ATAGS.** The vendor trainer leaves a tag list at `0x401fe000` (memory banks, serial settings, boot
  parameters). It is not written. The U-Boot SPL and the kernels used in the tests boot without it.
- **U-Boot proper on the ROCK 4D after this trainer.** With a U-Boot second stage (SPL and U-Boot proper, as
  `make ufs-boot` uses on the 8 GB board) the SPL did not start in one early attempt. Rockchip's vendor U-Boot
  has not been tried on any board. That was not repeated with later code, and the reason is not known.
- **Low-power end state.** The vendor trainer ends by switching on automatic power-down and the stop of the
  memory clock (`PWRCTL` = `0x210`) and low-power controls in DDR_GRF. This trainer leaves `PWRCTL` at 0, so
  the controller never puts an idle memory into power-down. The other side of it was measured
  ([../results/comparison/README.md](../results/comparison/README.md)): a single random read in Linux is 5.5 to
  6.5 ns faster behind this trainer. On the ROCK 4D the vendor trainer's automatic power-down costs about 21 ns
  on a read after an idle time and its automatic gating of the controller's AXI clocks (`DDR_GRF_CHx_CON0`
  bits 12:8) costs 8 to 9 ns on every read; with both switched off, reads behind the two trainers take the
  same time. The power an idle board draws was not measured.
- **Resume from suspend.** The vendor trainer has a path that skips training when the memory kept its
  contents. The two registers it leaves for that path are written (`PMU0_GRF_OS_REG18`, `OS_REG19`); the
  path is not implemented.
- **LPDDR4X beyond what was tested.** LPDDR4X runs at CK 2112 MHz on three boards with two ranks per channel
  ([Works](#works)). Not done: its other frequencies, a comparison of the windows with the vendor trainer's,
  and a test on a board that has one rank per channel. See [lpddr4.md](lpddr4.md).
- **LPDDR4 with 1.1 V signalling.** Nothing: no board with it.
- **LPDDR5X.** Not tested: none of the boards has it.
- **Command bus training, gate training, write levelling.** Not run. The build of the vendor trainer that was
  studied does not run them either, so boards that need them are not covered.
- **Boot from storage.** The trainer was only loaded over USB in Maskrom mode. It has not been written into an
  `idbloader` and started by the boot ROM from storage.
- **Corners and soak.** Seven boards, one unit of each: with LPDDR5 a ROCK 4D and three units of the 8 GB
  board with different memory, with LPDDR4X three boards. Room temperature. The longest stress under Linux
  was two hours on two of the LPDDR5 boards and one hour on the LPDDR4X boards; 30 minutes on the other two.
  No temperature or voltage corners, no runs of days.

## Written but untested

The code has these paths, and none of them has run on a board:

- Densities other than the two tested, and 3/4-size densities. A channel with one rank of a 3/4-size density
  and one of a full size is refused with a FAIL line.
- One channel only. Ranks of different size, or channels that differ in layout or size: the channels are
  then not interleaved, and the code prints a warning. Channels that differ in die width are refused with a
  FAIL line, because one operating point serves both.
- A 16-bit rank beside a byte-mode rank. The refresh timing is then that of the rank with the larger dies.
- Any operating point other than 528 and 2736 MHz. From 533 to 1599 MHz the build asks for
  `POINT_UNTESTED=1`; from 533 to 1065 MHz the write training is not the one TRM 7.6.5.4 describes for that
  range, but the one for 1066 MHz and above.
- The 528 MHz point beyond single passing runs: no pattern test and no Linux at that point (see the end of
  [Works](#works)).
- Most failure paths of the current code. In the runs listed above the boards did not fail in the init, the
  detection or the training, so the FAIL lines of those steps and the handling of timeouts were tried only
  on a PC, with stand-ins for the hardware. Three paths were provoked on a board, with test builds: the
  exception path, a failed init (the APB clock divider is back at its value when the trainer returns code
  6) and a failed read-delay sweep (refresh and automatic ZQ calibration are on again when it returns
  code 7). The checks of 2026-12-31 that no board can trigger were not provoked: a programming window that
  does not open, a timeout on rank 0, channels that differ, a read training that fails inside the receiver
  searches.
- A second payload loaded in the same boot ROM session, which is the case the invalidation of the
  instruction cache at the entry is for.

## Tied to the board

Detection does not cover these. Another board design needs its own values:

- Drive strength, termination and reference voltages: the tables `BOARD_NO_ODT` and `BOARD_ODT` in
  `tools/gen_point.py` and `BOARD` in `tools/lp5model.py`. They are the vendor trainer's values on the first
  8 GB board; the other three LPDDR5 boards ran on them unchanged. For LPDDR4X they are the `ZQ_CON` values
  in the points of `src/lp4init.c` (the PHY's drive and termination) and `PHY_POINT`, `MR3` and `MR22` in
  `tools/lp4model.py` (the memory's termination and the reference voltages): the values the vendor trainer
  uses on the three LPDDR4X boards, the same on all three.
- The Linux memory-test image carries the SPL, the kernel and the device trees of the loader it is repacked
  from ([testing.md](testing.md)).

The QoS and urgency list of `bus_settings()` and the port settings of `ctl_config()` (`src/lp5init.c`) are the
vendor trainer's values from the 8 GB board. Whether they depend on the board, and whether memory access needs
them, is not established.

## Not understood

Reproduced from the vendor trainer without knowing what they do:

- the FW_SYSSGRF writes, one bit in PMU0_SGRF and `SYS_SGRF_0300` in `soc_prepare()`, and bit 29 of the first
  CCI register after each change of the address map (`sgrf_set_map()`);
- the write to `SCHED5` in `ctl_config()`, a controller register that the TRM does not list;
- the pulse of `wrlvl_mode` and `ca_cal_mode` after a PRBS run (`prbs_run()`).

Measured and not explained:

- **Failed PRBS runs:** the section above.
- **Read windows.** They come out about 2.5 steps wider than the vendor trainer's, and the window centres
  about 2 steps later.
- **The fail flag (`zq_mon`) of the PHY's ZQ calibration.** `zq_calibrate()` prints the result register of the
  PHY's own ZQ calibration, `ZQ_CON1`: the pull-up and pull-down codes it found and `zq_mon`, which the TRM
  describes as the indication of a failed calibration. In 100 cold runs of each board on 2026-12-29 the line was
  printed twice per channel, 200 lines per channel. On the 8 GB board with the third memory IC channel 0 always
  had the codes 1 and 6 and the flag 0; channel 1 had the codes 2 and 6 and the flag 1 in 3 of the 200 lines. On
  the ROCK 4D channel 0 had the codes 0 and 7 and the flag 1 in 59 of the 200 lines; channel 1 had the codes 4
  and 3, 3 and 4, 2 and 4 or 3 and 3 and the flag 1 in 101 of them. All 200 runs passed every memory test. A
  register dump taken after the vendor trainer on the first 8 GB board (2026-12-26) has the flag set on channel
  0 too (`ZQ_CON1` = `0x0014016d`). So the flag does not mark a board that fails, and the trainer prints it and
  goes on. Why the PHY sets it is not known.
- **Data loss on the ROCK 4D, and periodic write training.** Without periodic write training (TRM 7.6.5.5)
  the ROCK 4D lost data within 30 s although the controller sent per-bank refresh; that is how the step came
  into the trainer ([rock4d.md](rock4d.md)). On 2026-12-29 the retention check (256 MB written, verified,
  verified again after 30 s) was repeated on that board with builds that leave out the three writes which
  start periodic write training:

  | Code, with periodic write training left out | Second verify |
  |---|---|
  | as before the changes of 2026-12-29 | wrong words in 6 of 6 runs, 847 to 1743 words: 2 runs of that build, 2 with `dvfs_wrtrn_en` kept, 2 with `CAL_CON0.dvfs_wr_train_en` added as well |
  | that code with one group of the changes: entry and exit only, init only, or training only (the group with the refresh toggle) | wrong words, 1 run each |
  | all three groups, with failed PRBS runs still repeated as before: at once, up to three runs | wrong words in 2 of 3 runs |
  | the code of 2026-12-29 | 0 wrong words in 5 of 5 runs |
  | a build of 2026-12-29 with all changes but the toggle of `refresh_update_level`, and a fixed pause of 1 ms before every PRBS repeat | 0 wrong words in 2 of 2 runs |

  With periodic write training on, as in the default build, the code of 2026-12-29 had 0 wrong words in 4 of 4
  runs. So the toggle that `set_refresh()` lacked does not explain the data loss, the loss is not strictly
  tied to periodic write training, and it reacts to changes that have no obvious relation to refresh. It is
  not understood. Periodic write training stays on: the TRM lists it (7.6.5, 7.6.5.5) and the vendor
  trainer enables it.

## Open points in the code

Timeouts and results that are not looked at:

- `lp5_detect()`: in the reads of MR12, MR5 and MR14 that compare the two ranks, a timeout on rank 1 counts
  as "no second rank" (a timeout on rank 0 ends the run). After a FAIL line of the detection `PWRCTL` stays
  cleared.
- The reads behind the line `read chN rankR:` are printed as they come, also after a timeout.
- A read training that fails or does not finish inside the read-delay sweep or the tuning has no console
  line. In the three receiver searches of the tuning its setting is left out; if every setting fails, the
  search keeps the setting 0 and the trainings after the tuning decide.
- The search of the data receivers' reference voltage takes the middle between the lowest and the highest
  passing code and tolerates up to two failing codes in a row between them, as the vendor trainer does, so
  the code it takes can be one that failed. PRBS runs fail now and then with an open eye
  ([Failed PRBS runs](#failed-prbs-runs)), which is why a gap does not end the search.
- If the PRBS engine stopped finishing during the tuning, the first search would still go through all 64
  codes with a timeout of 0.5 s per rank, about a minute for a channel with two ranks, before it fails.

Exceptions and the time base:

- A bus fault can reach `probe_rd32()` as a pending SError. It is reported and never cleared, so every later
  probe reports a fault as well, and it is still pending when the payload returns. The payload relies on
  SError being masked at the entry and does not set the mask itself. It does not look at SCR_EL3, and the
  value of that register on these boards is not known.
- The timer check in `trainer_main()` sees whether the counter counts. It cannot see a counter that runs at
  the wrong rate: the rate is taken as 24 MHz from the reset values in the TRM.

Differences from the vendor trainer or the TRM that are left as they are:

- The vendor trainer ends with `dvfs_wrtrn_en` also set in `DVFS0_SCHD_TIME_CON3` and
  `DVFS1_SCHD_TIME_CON3`, the settings for the PHY's other frequency sets (TRM 7.6.5.5, 7.6.5.6; the last
  PHY writes in `traces/blob-v1.15-writes-rock4d.txt`). This trainer does not use those sets and leaves the
  two registers at their reset values.
- `set_refresh()` toggles `refresh_update_level` once, so `RFSHCTL0` ends as `0x10`; the vendor trainer
  leaves 0. Nothing can be read back that shows which refresh timing the controller uses, so the effect of
  the toggle is not confirmed by a measurement.
- PHY offset `0x90c`, where the tenth "left" word of rank 1 goes, is not in the register list of the TRM.
  That it is this word rests on the vendor trainer's writes alone. In `wr_train_low()` the vendor trainer
  itself writes `0x934` (`DVFS0_CON5`) instead; the open trainer differs from it there.
- On a channel with one rank `ADDRMAP1` is written as `0x3f3f3f3f`, where the vendor trainer ends with
  `0x0000003f`. The difference is in bits that the TRM lists as reserved.

## Earlier code

`research/trm-only-bringup/` is the first bring-up, written from the TRM alone. It reaches normal operating
mode at 24 MHz, but the memory does not answer. It is kept as a reference and is not built.

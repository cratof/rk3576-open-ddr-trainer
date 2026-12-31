# Results

Console logs and window captures of the four LPDDR5 boards, and the comparisons made from them. Files named
`blob-*` are from the vendor trainer, Rockchip's `ddr-v1.15-b56024d209`; files named `open-*` are from this
trainer. Everything was measured at 2736 MHz (5472 Mbit/s) at room temperature. The LPDDR4X boards have no
files here; their runs are in "Runs of 2026-12-31 on five boards", as counts.

**The files in this folder are from builds before the fixes of 2026-12-29.** The current code prints some
lines differently and repeats failed PRBS runs in another way: see "What the logs do not show" under the list
of logs. What was run after those fixes is in "Runs of 2026-12-29", as counts without files. The runs after
LPDDR4X support was added are in "Runs of 2026-12-31 on five boards", and those after the checks from two
code reviews in "Runs of 2026-12-31 with the review checks", also as counts.

| Folder | Board | Holds |
|---|---|---|
| `rock-4d/` | Radxa ROCK 4D, 4 GB, SK hynix H58G56BK7BX068 | three logs; `margins/`: five captures of each trainer |
| `8gb-board/` | 8 GB board, SK hynix H9JCNNNFA5MLYR-N6E | three logs; `margins-20261226/`: five captures of the vendor trainer and nine of ours; `margins-20261228/`: four of ours |
| `8gb-board-rev2/` | second revision of the 8 GB board, Rayson RS2G32LO5D4FDB-31BT | two logs; `margins/`: four captures of ours |
| `8gb-board-scy/` | 8 GB board with a third memory IC, SCY SL5D64G32C4A | two logs; `margins/`: four captures of ours |
| `comparison/` | ROCK 4D and the 8 GB board with the third memory IC | both trainers under the same tests, with the code of 2026-12-29: cold starts, speed in Linux, one-hour stress tests. Its own [README](comparison/README.md) |

## Console logs

Console output (UART0) of the trainer part only, from its first line to its return to the boot ROM. Carriage
returns and line noise are removed; nothing else is edited.

| Board | Vendor trainer | Open trainer | Open trainer with the full pattern test |
|---|---|---|---|
| Radxa ROCK 4D | [rock-4d/blob-v1.15.log](rock-4d/blob-v1.15.log) | [rock-4d/open.log](rock-4d/open.log) | [rock-4d/open-memtest.log](rock-4d/open-memtest.log) |
| 8 GB board | [8gb-board/blob-v1.15.log](8gb-board/blob-v1.15.log) | [8gb-board/open.log](8gb-board/open.log) | [8gb-board/open-memtest.log](8gb-board/open-memtest.log) |
| 8 GB board, second revision | not run | [8gb-board-rev2/open.log](8gb-board-rev2/open.log) | [8gb-board-rev2/open-memtest.log](8gb-board-rev2/open-memtest.log) |
| 8 GB board, third memory IC | not run | [8gb-board-scy/open.log](8gb-board-scy/open.log) | [8gb-board-scy/open-memtest.log](8gb-board-scy/open-memtest.log) |

Which build produced each log of the open trainer. Its first line carries a build ID. The IDs are from the
development history before publication and need not name a commit of this repository.

| Logs | Date | Build |
|---|---|---|
| `rock-4d/open.log`, `rock-4d/open-memtest.log` | 2026-12-28 | the working tree that became build `2684e5b`; the pattern test with `-DMEMTEST_FULL=1` |
| `8gb-board/open.log` | 2026-12-26 | an earlier state: with memory detection, without the changes made for the ROCK 4D ([../docs/rock4d.md](../docs/rock4d.md)) |
| `8gb-board/open-memtest.log` | 2026-12-26 | an earlier state still, before memory detection: it has no `detect` lines |
| `8gb-board-rev2/open.log`, `8gb-board-rev2/open-memtest.log` | 2026-12-28 | build `914c8aa` |
| `8gb-board-scy/open.log`, `8gb-board-scy/open-memtest.log` | 2026-12-28 | build `7810b2e` |

`src/` is the same in `2684e5b`, `914c8aa` and `7810b2e`, so the ROCK 4D, second-revision and third-IC logs
are from one payload source. The first 8 GB board's two logs have not been taken again with it.

The 8 GB board's vendor trainer log starts at `In`: the version line before it was lost in the capture. It is
the same build as on the ROCK 4D.

### What the logs do not show

Every log and every window capture of the open trainer listed above was made before the fixes of 2026-12-29.
The console of the current code differs from them in four kinds of lines:

| Line | In these logs | Current code |
|---|---|---|
| Timer check | `timer: ok, 1 ms = 24017 ticks` | `timer: ok, the counter counts (changed at read 3)` |
| ZQ calibration of the PHY | no line | `init ch0: PHY ZQ codes: pull-up 1, pull-down 6, zq_mon 0 (ZQ_CON1 00140071)`, one line per channel in each init pass |
| PRBS fine tuning | `prbs ch0 wr rank0: offset +0 +0, eye 36+37 36+36` | the same with the number of runs at the end: `prbs ch0 wr rank0: offset +0 +0, eye 33+33 33+33, 2 runs` |
| Read-delay sweep at 2736 MHz | `read ch0: rdlat 15, pass 5..17, ttot 7` | `read ch0: rdlat 15, pass 5..15, ttot 7`: the value 17 is no longer tried, because it does not fit the controller's field |

[../docs/testing.md](../docs/testing.md) explains the lines of the current code.

The repeat of failed PRBS runs is not visible in these logs. The PHY's PRBS engine now and then reports a
failure although the eye is open, and a failed run is repeated. The payload of build `7810b2e` made up to three
runs, one right after the other, and printed the result without the number of runs, so the log of a passing run
looks the same with and without repeats. When all three runs failed, it returned code 7 and set up no memory:
counted on 2026-12-29, that happened in 1 of 40 cold runs on the ROCK 4D and in 3 of 40 on the 8 GB board with
the third memory IC. Each log here is one run that passed. The current code waits before a repeat, 1 ms before
the first and twice as long before each further one, up to 16 ms, and makes up to 8 runs.

## Memory tests of the open trainer

Each prints a count of wrong words: words that read back different from what was written.

| Test | When | What it does |
|---|---|---|
| Walking bit | every run | 16 words with a walking 1, then with a walking 0, at the start of each channel, as the vendor trainer's own check: stuck or swapped data lines |
| Address | every run | a 64-bit word made from its own address in every 64 KiB of the detected memory, and every word of the first and the last megabyte: wrong decoding, wrong size, ranks or channels mapped onto each other |
| Full pattern | `make memtest PASSES=n` | every 64-bit word written with a value made from its address and verified, the inverse on odd passes; about 5 minutes per pass for 8 GB |
| Retention | `make EXTRA='-DMEMTEST_FULL=1 -DRETENTION=30'`, run by hand ([../docs/testing.md](../docs/testing.md)) | write 256 MB, verify, wait 30 s, verify again: data that fades while the memory is left alone |

The retention check on the ROCK 4D finds 0 wrong words in both verifies (4 of 4 runs on 2026-12-29); the
measurements with periodic write training left out are in [../docs/rock4d.md](../docs/rock4d.md). The vendor
trainer has no such check, so the same check was also run behind it as a second loader stage
(`tools/rock4d/ret472/`, built by `make ret472`): 0 wrong words.

## Runs of 2026-12-29

Counts only: no log or capture of these runs is in this folder. The code is the payload source with the
fixes of 2026-12-29, default build, 2736 MHz. Two boards were connected that day.

| | Radxa ROCK 4D | 8 GB board, third memory IC |
|---|---|---|
| Cold runs: init, detection, training, walking-bit and address tests | 100 of 100 pass, 4096 MB | 100 of 100 pass, 8192 MB |
| Applied PRBS steps in those runs that needed a second run | 28 of 800, one of them a third run | 55 of 1600, two of them a third run |

On the ROCK 4D also:

| Test | Result |
|---|---|
| Retention check, 30 s | 0 wrong words in 4 of 4 runs |
| Full pattern test, 1 pass over 4 GB | 0 wrong words |
| Linux from RAM, `stress-ng` for 2 min | passes; Linux sees 3919 MB |

On the 8 GB board with the third memory IC also:

| Test | Result |
|---|---|
| Three more cold runs with a capture of the windows | pass; mean windows read 151 ps and write 150 ps, narrowest line 141 and 137 ps (captures of 2026-12-28: 151 and 150 ps, 140 and 136 ps) |
| Full pattern test, 2 passes over 8 GB | 0 wrong words |
| Linux from RAM, `stress-ng` for 30 min | passes; Linux sees 7937 MB |

On that board the registers after a run were also compared with those of a run before the fixes: they differ
only where a fix changes a register.

Not tested with this code: the first 8 GB board and its second revision, which were not connected. Builds
for 528 MHz were compiled and not run.

Both trainers were also run through the same tests on these two boards, with logs:
[comparison/README.md](comparison/README.md). In short: 100 of 100 cold starts pass with either trainer, one
hour of stressapptest and one hour of memtester find no error with either, copy and fill speeds in Linux are
the same within 0.5 %, and a single random read is about 6 ns faster behind the open trainer because it leaves
the vendor trainer's power-saving functions off.

## Runs of 2026-12-31 on five boards

Counts only: no log of these runs is in this folder. The code is commit `0d22e94`, which serves LPDDR5 and
LPDDR4X ([../docs/lpddr4.md](../docs/lpddr4.md)), default build. The two LPDDR5 boards ran at 2736 MHz, the
three LPDDR4X boards at CK 2112 MHz (4224 Mbit/s). All five ran the same night at the same time, at room
temperature, loaded over USB into RAM. One LPDDR4X board is not named: it is "the unknown board".

| | Radxa ROCK 4D | 8 GB board, third memory IC | ArmSoM Sige5 | Luckfox Omni3576 | unknown board |
|---|---|---|---|---|---|
| Memory | LPDDR5, 4 GB, 1 rank per channel | LPDDR5, 8 GB, 2 ranks | LPDDR4X, 8 GB, 2 ranks, byte-mode dies | LPDDR4X, 8 GB, 2 ranks, byte-mode dies | LPDDR4X, 8 GB, 2 ranks, 16-bit dies |
| Cold starts with a memory check | 100 of 100 pass | 100 of 100 pass | 100 of 100 pass | 100 of 100 pass | 100 of 100 pass |
| Applied PRBS steps in those starts that needed a second run | 20 of 800, none a third | 41 of 1600, one of them a third run | 0 of 1600 | 0 of 1600 | 0 of 1600 |
| Full pattern test, 2 passes | 4096 MB, 0 wrong words | 8192 MB, 0 wrong words | 8192 MB, 0 wrong words | 8192 MB, 0 wrong words | 8192 MB, 0 wrong words |
| Stress in Linux from RAM | stressapptest 1 h: 0 errors; memtester 1 h: 0 failures | stressapptest 1 h: 0 errors; memtester 1 h: 0 failures | `stress-ng` 60 min passes, 7937 MB | `stress-ng` 60 min passes, 7937 MB | `stress-ng` 60 min passes, 7937 MB |

- A cold start is what [comparison/README.md](comparison/README.md) describes: Maskrom, the loader over USB,
  the trainer, and behind it the check stage `tools/rock4d/ret472` built with `EXTRA=-DRET472_WAIT_S=0`,
  which writes a pattern to 256 MB and verifies it twice. A start passes when the trainer returns 0 and both
  verifies find 0 wrong words. No start had to be repeated because the bench failed.
- The full pattern test is the payload built with `-DMEMTEST_FULL=2`.
- stressapptest and memtester ran as in the comparison: over 80 % of the memory, memtester as four
  processes. The kernel log had no error line after either. They need a login over the network, which the
  test images of the LPDDR4X boards do not have; there `stress-ng` with verification on 80 % of the memory ran
  from the console image of `make linux-memtest`.
- The vendor trainer was not run that night. Windows were not captured.

Not covered: other temperatures, more than one unit of a board, runs of days, other frequencies, and an
LPDDR4X board that really has one rank per channel.

## Runs of 2026-12-31 with the review checks

Counts only. The code is the source of commit `bd10b39`, built before it was committed: the checks that two
code reviews asked for
([../docs/status.md](../docs/status.md#which-code-was-tested-on-which-board)). Three boards were run: the
Radxa ROCK 4D, the 8 GB board with the third memory IC and the ArmSoM Sige5.

| | Radxa ROCK 4D | 8 GB board, third memory IC | ArmSoM Sige5 |
|---|---|---|---|
| One run with a register dump, against the dump before the checks | passes; differs only in training results and status values | the same | the same |
| Cold starts with a memory check | 20 of 20 pass | 20 of 20 pass | 20 of 20 pass |

On the 8 GB board also, each one run:

| Test | Result |
|---|---|
| Build for 528 MHz | passes; address test over 8192 MB, 0 wrong words |
| Test build with a failure injected into the init | returns code 6; the APB clock divider is back at its value |
| Test build with a failure injected into the read-delay sweep | returns code 7; refresh and automatic ZQ calibration are on again |

With the checks of the first review alone, before those of the second were added: the retention check with
a wait of 5 s on the ROCK 4D, 0 wrong words in both verifies; `make memtest PASSES=1 EXTRA=-DFORCE_RANKS=1`
on the Sige5, one rank per channel, 4096 MB, 0 wrong words.

## Margins

Both trainers print the windows that the PHY found for every data line. A capture is that table of one cold
run: `open-*.txt` cut from the open trainer's console with `tools/margins.py extract`, `blob-*.txt` read from
the vendor trainer over SWD with `tools/blob-capture.py`. The tables below are the output of

```bash
python3 tools/margins.py compare '<captures of A>' '<captures of B>'
```

run in the top folder of the repository with the patterns given at each table. Each group is averaged per
line first; values are delay steps unless marked ps. One step is about 1.95 ps (the `fs per step` in the
first line of a table, measured by the PHY's DLL in each run).

To measure on a bench of your own: `make margins N=5 BLOB=<loader with the vendor trainer>` takes five cold
runs of each trainer, alternately, and prints the same comparison. Its captures go to a new folder under
`runs/`, not into this folder ([../docs/testing.md](../docs/testing.md), "Margins").

### Open trainer against the vendor trainer, 8 GB board

2026-12-26, lab power supply. A is the vendor trainer (five cold runs), B the open trainer (six cold runs,
taken alternately with A, with a build from before memory detection was added).
Patterns: `'results/8gb-board/margins-20261226/blob-*.txt'` and
`'results/8gb-board/margins-20261226/open-20261226-19*.txt'`.

```
A: 5 captures, 1953 fs per step     B: 6 captures, 1956 fs per step
run-to-run spread of a window inside a group (steps): A mean 2.7 max 8, B mean 3.1 max 8

windows (steps)          A mean   B mean    B - A   A narrow   B narrow    worst B - A
ch0 RD rank0               76.8     79.6     +2.8       73.6       77.7           -0.7
ch0 RD rank1               73.8     76.3     +2.5       69.2       71.3           -0.7
ch0 WR rank0               74.4     74.7     +0.3       66.4       67.0           -1.0
ch0 WR rank1               75.7     76.6     +0.9       65.2       66.0           -0.6
ch1 RD rank0               73.8     76.1     +2.3       66.8       71.3           -0.9
ch1 RD rank1               74.6     76.7     +2.2       69.2       74.0           -0.3
ch1 WR rank0               76.7     76.8     +0.1       69.2       69.7           -0.7
ch1 WR rank1               77.1     77.4     +0.3       70.0       70.3           -0.3
all RD                     74.7     77.2     +2.4       66.8       71.3           -0.9
                            146      151       +5        130        140   (ps)
all WR                     76.0     76.4     +0.4       65.2       66.0           -1.0
                            148      149       +1        127        129   (ps)

narrowest line  A: ch0 WR rank1 byte1 DQ7, 65.2 steps     B: ch0 WR rank1 byte1 DQ7, 66.0 steps
lines where B is narrowest against A:
  ch0 WR rank0 byte0 DQ3       A 76.0  B 75.0  (-1.0)
  ch0 WR rank0 byte0 DQ1       A 75.2  B 74.3  (-0.9)
  ch1 RD rank0 byte0 DQ1       A 81.2  B 80.3  (-0.9)
  ch0 RD rank0 byte1 DQ6       A 80.4  B 79.7  (-0.7)
  ch0 RD rank1 byte1 DQ1       A 76.4  B 75.7  (-0.7)
window centres, B - A: mean +2.0, largest +5.9 steps
```

- Write windows are the same within noise (mean +0.4 steps; a single line moves up to 8 steps from run to
  run).
- Read windows are 2.4 steps (about 5 ps, 3 %) wider with the open trainer, in all four channel and rank
  groups. The cause is not identified.
- No line is more than 1.0 step narrower than with the vendor trainer. The narrowest line is the same one in
  both (channel 0, write, rank 1, byte 1, DQ7): 65.2 steps against 66.0.
- Window centres sit 2.0 steps later on average with the open trainer (largest 5.9). Not investigated.

Later captures of the open trainer on this board, against the same five vendor trainer captures (B minus A
in steps):

| Captures of B | Build | Read, mean | Write, mean | Worst line |
|---|---|---|---|---|
| `results/8gb-board/margins-20261226/open-20261226-2208*.txt`, three runs | 2026-12-26, after memory detection was added | +1.8 | +0.2 | -2.0 |
| `results/8gb-board/margins-20261228/open-*.txt`, four runs | 2026-12-28, the payload source of build `2684e5b` | +2.7 | +0.2 | -2.1 |

### Open trainer against the vendor trainer, Radxa ROCK 4D

2026-12-28, five cold runs of each trainer, taken alternately, with the payload source of build
`2684e5b`. This board has one rank per channel. Patterns: `'results/rock-4d/margins/blob-*.txt'` and
`'results/rock-4d/margins/open-*.txt'`.

```
A: 5 captures, 1943 fs per step     B: 5 captures, 1952 fs per step
run-to-run spread of a window inside a group (steps): A mean 1.7 max 4, B mean 2.2 max 6

windows (steps)          A mean   B mean    B - A   A narrow   B narrow    worst B - A
ch0 RD rank0               75.1     78.3     +3.2       70.0       74.0           +1.2
ch0 WR rank0               80.2     80.3     +0.1       76.4       76.8           -0.4
ch1 RD rank0               79.1     81.1     +2.0       75.6       78.8           -0.4
ch1 WR rank0               80.1     79.5     -0.6       74.0       74.0           -1.6
all RD                     77.1     79.7     +2.6       70.0       74.0           -0.4
                            150      156       +6        136        144   (ps)
all WR                     80.1     79.9     -0.2       74.0       74.0           -1.6
                            156      156       +0        144        144   (ps)

narrowest line  A: ch0 RD rank0 byte1 DQ0, 70.0 steps     B: ch0 RD rank0 byte1 DQ0, 74.0 steps
lines where B is narrowest against A:
  ch1 WR rank0 byte1 DQ5       A 77.6  B 76.0  (-1.6)
  ch1 WR rank0 byte0 DQ5       A 78.4  B 77.2  (-1.2)
  ch1 WR rank0 byte1 DQ0       A 82.4  B 81.2  (-1.2)
  ch1 WR rank0 byte1 DQ1       A 80.4  B 79.6  (-0.8)
  ch1 WR rank0 byte1 DQ6       A 78.4  B 77.6  (-0.8)
window centres, B - A: mean +1.8, largest +4.8 steps
```

The picture is the same as on the 8 GB board: read windows 2.6 steps wider with the open trainer (156 against
150 ps on average), write windows equal within noise, no line more than 1.6 steps narrower, centres 1.8 steps
later.

Not covered by either comparison: other temperatures and frequencies. The vendor trainer's 2D eye scan is
not reproduced.

## Second revision of the 8 GB board

A later revision of the 8 GB board with another memory IC (Rayson RS2G32LO5D4FDB-31BT: two ranks per channel, 16-bit
dies, where the first revision's SK hynix part has byte-mode dies). Tested on 2026-12-28 with `914c8aa`,
unchanged: the trainer detects the configuration itself and uses the first revision's drive and termination
settings. The vendor trainer was not run on this board.

| Test | Result |
|---|---|
| `make test`, 4 cold runs | all pass: 2 channels x 2 ranks, 16-bit dies, 8192 MB, address test 0 wrong words ([log](8gb-board-rev2/open.log)) |
| `make memtest PASSES=2` | 0 wrong words, 553 s ([log](8gb-board-rev2/open-memtest.log)) |
| `make linux-memtest MINUTES=30`: Linux from RAM, `stress-ng` with verification on 80 % of the memory | passes; Linux sees 7937 MB |

Windows of the second revision (B, four cold runs) against the first revision (A, four cold runs the same
day), both with the open trainer and the same payload source. Patterns:
`'results/8gb-board/margins-20261228/open-*.txt'` and `'results/8gb-board-rev2/margins/open-*.txt'`.

```
A: 4 captures, 1960 fs per step     B: 4 captures, 1972 fs per step
run-to-run spread of a window inside a group (steps): A mean 2.4 max 10, B mean 2.3 max 6

windows (steps)          A mean   B mean    B - A   A narrow   B narrow    worst B - A
ch0 RD rank0               80.1     79.8     -0.3       77.5       77.5           -3.0
ch0 RD rank1               76.8     80.0     +3.2       72.5       76.0           -3.0
ch0 WR rank0               74.5     77.2     +2.8       68.5       72.5           -1.5
ch0 WR rank1               76.7     75.2     -1.5       68.0       71.0           -8.0
ch1 RD rank0               76.1     76.5     +0.4       71.5       73.5           -3.0
ch1 RD rank1               76.7     75.4     -1.3       73.0       70.0           -7.0
ch1 WR rank0               76.9     78.1     +1.2       70.0       72.0           -3.0
ch1 WR rank1               76.6     78.6     +2.1       68.5       73.5           -4.5
all RD                     77.4     77.9     +0.5       71.5       70.0           -7.0
                            152      154       +2        140        138   (ps)
all WR                     76.1     77.3     +1.1       68.0       71.0           -8.0
                            149      152       +3        133        140   (ps)

narrowest line  A: ch0 WR rank1 byte1 DQ7, 68.0 steps     B: ch1 RD rank1 byte0 DQ0, 70.0 steps
```

The command prints more below this line (the lines where B is narrowest, and the centres); that part is left
out here and in the next table. The windows are the same size on both revisions (read +0.5, write +1.1 steps
on average, inside the run-to-run spread). Single lines differ by up to 8 steps, as expected between two
boards and two memory ICs.

## 8 GB board with a third memory IC

Another unit of the 8 GB board, fitted with SCY SL5D64G32C4A (two ranks per channel, 16-bit dies). Tested on
2026-12-28 with `7810b2e`, unchanged, on the first revision's drive and termination settings. The vendor
trainer was not run on this board.

| Test | Result |
|---|---|
| `make test`, 4 cold runs | all pass: 2 channels x 2 ranks, 16-bit dies, 8192 MB, address test 0 wrong words ([log](8gb-board-scy/open.log)) |
| `make memtest PASSES=2` | 0 wrong words, 553 s ([log](8gb-board-scy/open-memtest.log)) |
| `make linux-memtest MINUTES=30`: Linux from RAM, `stress-ng` with verification on 80 % of the memory | passes; Linux sees 7937 MB |

Windows of this unit (B, four cold runs) against the first revision (A), both with the open trainer and the
same payload source. Patterns: `'results/8gb-board/margins-20261228/open-*.txt'` and
`'results/8gb-board-scy/margins/open-*.txt'`.

```
A: 4 captures, 1960 fs per step     B: 4 captures, 2030 fs per step
run-to-run spread of a window inside a group (steps): A mean 2.4 max 10, B mean 1.8 max 6

windows (steps)          A mean   B mean    B - A   A narrow   B narrow    worst B - A
ch0 RD rank0               80.1     72.1     -8.1       77.5       69.0          -11.5
ch0 RD rank1               76.8     73.7     -3.1       72.5       70.5           -8.0
ch0 WR rank0               74.5     72.8     -1.7       68.5       69.0           -8.0
ch0 WR rank1               76.7     72.5     -4.2       68.0       67.0          -10.5
ch1 RD rank0               76.1     76.4     +0.3       71.5       73.5           -4.0
ch1 RD rank1               76.7     75.1     -1.6       73.0       69.5           -6.5
ch1 WR rank0               76.9     74.9     -1.9       70.0       71.5           -7.0
ch1 WR rank1               76.6     76.2     -0.3       68.5       72.5           -5.0
all RD                     77.4     74.3     -3.1       71.5       69.0          -11.5
                            152      151       -1        140        140   (ps)
all WR                     76.1     74.1     -2.0       68.0       67.0          -10.5
                            149      150       +1        133        136   (ps)

narrowest line  A: ch0 WR rank1 byte1 DQ7, 68.0 steps     B: ch0 WR rank1 byte0 DQ7, 67.0 steps
```

In delay steps the windows are 2 to 3 steps smaller than on the first revision, but a step is longer on this
unit (2030 fs against 1960 fs; the PHY's DLL locks at another code). In time they are equal: read 151 ps on
average and 140 ps on the narrowest line, write 150 and 136 ps. Channel 0 read, rank 0, is the group that
differs most (-8.1 steps).

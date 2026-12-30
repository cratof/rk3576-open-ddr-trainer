# The vendor trainer and the open trainer compared

Both trainers were run on the same two boards on 2026-12-29, one after the other, and the same things were
measured behind each: how long the trainer takes, whether 100 cold starts in a row work, how fast Linux copies
and fills memory, and whether two memory stress programs find errors in one hour each.

| | |
|---|---|
| Vendor trainer | Rockchip's `ddr-v1.15-b56024d209`; files named `blob-*` |
| Open trainer | commit `7fecf6b` of this repository; files named `open-*` |
| Boards | Radxa ROCK 4D (4 GB, SK hynix H58G56BK7BX068), folder `rock-4d/`; 8 GB board with the third memory IC (SCY SL5D64G32C4A), folder `8gb-board-scy/` |
| Operating point | 2736 MHz (5472 Mbit/s), both trainers |
| Conditions | room temperature, one unit of each board, everything loaded over USB into RAM |

## Summary

| Test | ROCK 4D, vendor | ROCK 4D, open | 8 GB board, vendor | 8 GB board, open |
|---|---|---|---|---|
| Cold starts with a memory check | 100 of 100 pass | 100 of 100 pass | 100 of 100 pass | 100 of 100 pass |
| Time of the trainer, median | 0.92 s | 0.62 s | 1.06 s | 0.75 s |
| `memcpy`, one A72 core | 5025 MB/s | 5040 MB/s | 5473 MB/s | 5497 MB/s |
| `memset`, one A72 core | 15888 MB/s | 15892 MB/s | 15763 MB/s | 15757 MB/s |
| STREAM Triad, 8 threads | 11419 MB/s | 11432 MB/s | 12285 MB/s | 12276 MB/s |
| Random read in a 64 MB block | 162.7 ns | 156.2 ns | 162.0 ns | 156.4 ns |
| stressapptest, 1 h, 80 % of the memory | 0 errors | 0 errors | 0 errors | 0 errors |
| memtester, 1 h, 4 processes, 80 % of the memory | 0 failures | 0 failures | 0 failures | 0 failures |

- **Stability.** Neither trainer failed a run or produced a memory error in any test.
- **Throughput.** Copy, fill and STREAM are the same within 0.5 %, except one copy variant of tinymembench that
  is 1.2 % and 1.6 % faster behind the open trainer.
- **Read latency.** A single random read is 5.5 to 6.5 ns (3.5 % to 4 %) faster behind the open trainer. This
  is not a better training result. The vendor trainer switches on two power-saving functions that the open
  trainer leaves off, and each costs time on a read: see "Where the read latency comes from".
- **Trainer time.** The open trainer returns 0.3 s earlier. It trains one operating point; the vendor trainer
  trains four.

## What the comparison does not cover

- One unit of each board, at room temperature, for hours and not days.
- Only the 2736 MHz point. The open trainer has no other.
- Power. The vendor trainer ends with automatic power-down and clock gating on
  ([../../docs/status.md](../../docs/status.md), "Low-power end state"); the open trainer does not. The current
  drawn by an idle board was not measured.
- Suspend and resume, and changes of the memory frequency at run time. The Linux used here does neither.
- The two boards with other memory ICs ([../README.md](../README.md)).

## Cold starts and trainer time

A cold start is: the board is brought into Maskrom, the loader is sent over USB, the boot ROM runs the trainer
and gets control back. Here the loader had a second stage, so each start also checked the memory: the
retention check `tools/rock4d/ret472`, built with `EXTRA=-DRET472_WAIT_S=0`, writes a pattern to 256 MB and
verifies it twice. A start passes when the trainer returns 0 and both verifies find 0 wrong words.

100 pairs of starts were made per board: vendor trainer, then open trainer, then the next pair. Each line of
`cold-starts.tsv` is one start.

| Board | Trainer | Passed | Median | Mean | Shortest | Longest |
|---|---|---|---|---|---|---|
| ROCK 4D | vendor | 100 of 100 | 0.92 s | 0.93 s | 0.91 s | 1.42 s |
| ROCK 4D | open | 100 of 100 | 0.62 s | 0.63 s | 0.61 s | 1.02 s |
| 8 GB board | vendor | 100 of 100 | 1.06 s | 1.06 s | 1.04 s | 1.35 s |
| 8 GB board | open | 100 of 100 | 0.75 s | 0.76 s | 0.74 s | 0.86 s |

The time is the `seconds` of `tools/run.py`: from the start of the USB upload to the stop at the trainer's
return to the boot ROM. It includes the upload of the payload, which is 49 KiB larger for the vendor trainer,
and the console output at 1,500,000 baud. A few starts of either trainer took up to 0.5 s longer than the
rest; why was not looked into.

The second stage itself takes about 37 s after the vendor trainer and 16 s after the open one. The open
trainer returns with the instruction cache on (`src/start.S`, `SCTLR_EL3` = `0xc51838`) and the vendor
trainer with it off (`0xc50838`). This is not a property of the memory and is not counted as a result.

## Speed in Linux

Each board booted the same Linux image from RAM behind either trainer: kernel 7.4.0 and a BusyBox initrd with
the test programs. Per board, five boots with the vendor trainer and five with the open one, alternating. In
each boot:

1. The `performance` governor is set on all eight cores (A53 at 2016 MHz, A72 at 2208 MHz), then 20 s of rest.
2. `tinymembench` on one A72 core (cpu7).
3. STREAM three times with 8 threads, three times with 4 threads on the A72 cores, three times with one thread
   on cpu7.

So tinymembench has 5 values per trainer and STREAM has 15. The logs are `blob-speed-N.log` and
`open-speed-N.log`; lines that start with `== ` are from the test script and carry the temperatures
(millidegrees) and the two cluster frequencies. `speed-summary.txt` in each folder is the full table, made by
`python3 summary.py FOLDER`. The kernel log had no error in any of the 20 boots.

Medians, and the range of all values in brackets. "Difference" is the open trainer against the vendor trainer.

ROCK 4D:

| Measurement | Vendor trainer | Open trainer | Difference |
|---|---|---|---|
| `memcpy` (MB/s) | 5025 (5022–5039) | 5040 (5039–5048) | +0.3 % |
| `memset` (MB/s) | 15888 (15876–15895) | 15892 (15872–15897) | 0.0 % |
| C copy (MB/s) | 5006 (5004–5007) | 5021 (5020–5029) | +0.3 % |
| C 2-pass copy (MB/s) | 4774 (4763–4780) | 4829 (4821–4850) | +1.2 % |
| C fill (MB/s) | 15884 (15869–15900) | 15894 (15836–15902) | +0.1 % |
| Random read, 64 MB block, 4K pages (ns) | 162.7 (161.8–162.9) | 156.2 (155.7–157.1) | −4.0 % |
| Random read, 64 MB block, huge pages (ns) | 144.3 (144.1–144.5) | 138.5 (138.3–138.6) | −4.0 % |
| STREAM Copy, 8 threads (MB/s) | 12527 (12425–12700) | 12507 (12411–12595) | −0.2 % |
| STREAM Scale, 8 threads (MB/s) | 13505 (13465–13608) | 13491 (13430–13569) | −0.1 % |
| STREAM Add, 8 threads (MB/s) | 11358 (11273–11433) | 11351 (11270–11399) | −0.1 % |
| STREAM Triad, 8 threads (MB/s) | 11419 (11362–11527) | 11432 (11341–11495) | +0.1 % |
| STREAM Triad, 4 threads on A72 (MB/s) | 7766 (7746–7778) | 7751 (7744–7769) | −0.2 % |
| STREAM Triad, 1 thread on A72 (MB/s) | 9140 (9131–9167) | 9142 (9116–9157) | 0.0 % |

8 GB board:

| Measurement | Vendor trainer | Open trainer | Difference |
|---|---|---|---|
| `memcpy` (MB/s) | 5473 (5468–5475) | 5497 (5495–5498) | +0.4 % |
| `memset` (MB/s) | 15763 (15715–15805) | 15757 (15747–15776) | 0.0 % |
| C copy (MB/s) | 5436 (5434–5440) | 5460 (5459–5462) | +0.4 % |
| C 2-pass copy (MB/s) | 5065 (5059–5072) | 5145 (5144–5146) | +1.6 % |
| C fill (MB/s) | 15768 (15766–15813) | 15776 (15772–15783) | +0.1 % |
| Random read, 64 MB block, 4K pages (ns) | 162.0 (161.9–162.2) | 156.4 (155.4–157.0) | −3.5 % |
| Random read, 64 MB block, huge pages (ns) | 143.9 (143.7–143.9) | 138.3 (138.2–138.3) | −3.9 % |
| STREAM Copy, 8 threads (MB/s) | 13478 (13384–13548) | 13527 (13414–13556) | +0.4 % |
| STREAM Scale, 8 threads (MB/s) | 14484 (14359–14731) | 14520 (14346–14790) | +0.3 % |
| STREAM Add, 8 threads (MB/s) | 12323 (12290–12372) | 12318 (12287–12354) | 0.0 % |
| STREAM Triad, 8 threads (MB/s) | 12285 (12234–12320) | 12276 (12251–12330) | −0.1 % |
| STREAM Triad, 4 threads on A72 (MB/s) | 8270 (8255–8286) | 8276 (8259–8295) | +0.1 % |
| STREAM Triad, 1 thread on A72 (MB/s) | 9336 (9316–9348) | 9332 (9320–9347) | 0.0 % |

How to read it:

- STREAM and the fills show no difference: the ranges of the two trainers overlap.
- The copies of tinymembench are 0.3 % to 0.4 % faster behind the open trainer, and the ranges do not overlap.
  The effect is real and small.
- The random read is the only clear difference: 5.5 to 6.5 ns on both boards, in every boot and for every
  block size from 16 MB up.

tinymembench's random read is the time of one read at a random address in a block much larger than the
caches, so almost every read goes to the memory. STREAM with 4 threads is slower than with 1 thread and with
8: that is the same behind both trainers and was not looked into.

## Where the read latency comes from

The vendor trainer ends by switching on power-saving functions that the open trainer leaves off. Two of them
cost time on a read. This was measured on the ROCK 4D with `readtime.c`, a second loader stage that runs
without an operating system. It times single reads at random addresses in 256 MB, after a pause of three
different lengths, and repeats that after switching the functions off one at a time. The data cache is off, so
every read goes to the memory. The logs are `rock-4d/blob-readtime.log` and `rock-4d/open-readtime.log`.

Time of one read (ns), median of 3 series of 20000 reads:

| Trainer | Setting | Pause 83 ns | Pause 1.6 µs | Pause 25 µs |
|---|---|---|---|---|
| vendor | as the trainer left it | 213.4 | 229.0 | 229.3 |
| vendor | automatic power-down off | 210.8 | 208.4 | 207.8 |
| vendor | and the AXI clock gating of the controller off | 202.4 | 199.1 | 198.4 |
| vendor | and the other clock gates of `DDR_GRF_CHx_CON1` off | 202.4 | 199.2 | 198.4 |
| vendor | power-down on again, all gates off | 204.0 | 221.2 | 221.1 |
| open | as the trainer left it | 200.1 | 199.8 | 198.4 |
| open | the same again | 202.7 | 199.3 | 198.4 |

The numbers come from a bare-metal loop with the data cache off and are not comparable with those in Linux.
The differences are what counts:

- **Automatic power-down** (`PWRCTL` = `0x210`: `powerdown_en` and `en_dfi_dram_clk_disable`). A read that
  comes after the memory was idle for 1.6 µs or more takes about 21 ns longer, the time to leave power-down.
  Reads that follow each other closely lose 2 to 3 ns.
- **Automatic gating of the controller's AXI clocks** (`DDR_GRF_CHA_CON0` and `DDR_GRF_CHB_CON0` bits 12:8,
  `ddrctl_axi_cg_en`). Every read takes 8 to 9 ns longer.
- The other clock gates that the vendor trainer enables in `DDR_GRF_CHx_CON1` (bits 6, 5, 2 and 1: memory,
  BSM, core and APB clocks of the controller) make no difference here.
- With power-down and the AXI gating off, a read behind the vendor trainer takes the same time as behind the
  open trainer: 198.4 ns in both after a long pause.

So the latency that the open trainer wins is the price of power saving it does not have. A system that uses
the open trainer as it is draws more power when the memory is idle; how much was not measured.

## Stability

Per trainer and board, two fresh boots of the same Linux image, `performance` governor on all cores:

1. `stressapptest -s 3600 -M N -m 8 -W`, with N = 80 % of the memory Linux reports (3135 MB on the ROCK 4D,
   6349 MB on the 8 GB board).
2. Four `memtester` processes, one pinned to each A72 core, each over 20 % of the memory (783 MB and 1587 MB),
   stopped after one hour.

| Board | Trainer | stressapptest, 1 h | memtester, 1 h, per process | Hottest sensor |
|---|---|---|---|---|
| ROCK 4D | vendor | PASS, 0 errors, 35.0 TB copied | 3 loops and 13 tests of the fourth, 0 failures | 86 °C |
| ROCK 4D | open | PASS, 0 errors, 34.9 TB copied | 3 loops and 13 tests of the fourth, 0 failures | 87 °C |
| 8 GB board | vendor | PASS, 0 errors, 38.6 TB copied | 1 loop and 15 tests of the second, 0 failures | 81 °C |
| 8 GB board | open | PASS, 0 errors, 38.5 TB copied | 1 loop and 15 tests of the second, 0 failures | 81 °C |

A loop of memtester is 18 tests. The kernel log had no error in any of the 8 boots. The temperature in the
stressapptest logs swings by 10 to 15 °C from one sample to the next, the same behind both trainers.

The logs are `blob-stressapptest.log`, `open-stressapptest.log`, `blob-memtester.log` and
`open-memtester.log`. In the memtester logs the test script printed, per process, the last 25 result lines of
memtester and a summary line. The "tests ok" number of that line is too low: it counts only the seven tests
that print no progress. "FAILURE lines 0" is right.

## Programs

All built on the PC with `aarch64-linux-gnu-gcc` 13.3.0 and linked statically.

| Program | Version | Build |
|---|---|---|
| tinymembench | 0.4.9, commit `a2cf6d7` of github.com/ssvb/tinymembench | `make CC=aarch64-linux-gnu-gcc CFLAGS=-static` |
| STREAM | 5.10, `stream.c` of www.cs.virginia.edu/stream | `-O3 -static -fopenmp -DSTREAM_ARRAY_SIZE=40000000 -DNTIMES=20`: three arrays of 305 MiB |
| stressapptest | 1.0.11 | `./configure --host=aarch64-linux-gnu LDFLAGS=-static` |
| memtester | 4.6.0 | its makefile, with the cross compiler and `-static` |

A process is pinned to cores with a small helper around `sched_setaffinity()`, because the BusyBox of the
image has no `taskset`.

## Files

| File | What |
|---|---|
| `BOARD/cold-starts.tsv` | one line per cold start: pair, trainer, result, seconds, time of day (UTC) |
| `BOARD/blob-speed-N.log`, `open-speed-N.log` | output of tinymembench and STREAM in boot N |
| `BOARD/speed-summary.txt` | the table made from them by `summary.py` |
| `BOARD/blob-stressapptest.log`, `open-stressapptest.log` | output of stressapptest, with a temperature line every 5 minutes |
| `BOARD/blob-memtester.log`, `open-memtester.log` | temperature lines and the end of memtester's output per process |
| `rock-4d/blob-readtime.log`, `open-readtime.log` | console lines of `readtime.c` |
| `readtime.c` | the read-time test |
| `summary.py` | makes `speed-summary.txt` |

The logs are as the programs printed them, with three changes: the path of the bench's run folder is removed
from the `== boot` lines, the name of the build PC in stressapptest's banner is replaced by `build-host`, and
carriage returns and backspaces are removed.

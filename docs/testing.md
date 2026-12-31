# Building and testing

`make` builds the payload on any host with LLVM and Python 3. The test targets also run it on a board: they
need the bench of [bench.md](bench.md), drive the board that the bench settings describe, and end with a
`PASS` or `FAIL` line that names the folder with the record of the run. Only RAM is written on the board.

## Build

| Command | Result |
|---|---|
| `make` | `build/open-ddr.bin`, the payload, and `build/open-ddr-loader.bin`, the same as a loader file for `rkdeveloptool db` |
| `make ret472` | `build/ret472.bin`, the retention check as a second loader stage (`tools/rock4d/ret472/`), and `build/open-ddr-ret472.bin`, a loader with our trainer in front of it. Nothing is run |
| `make clean` | removes what is built from the sources alone: objects, the generated headers, the payload, its loader file and the `ret472` and `regdump472` files. Second stages, test images and `memtest-progs.tar` in `build/` stay: they come from inputs outside the repository |
| `make clean-ret472` | removes only the `ret472` files |
| `make regdump472` | `build/regdump472.bin`, the register dump as a second loader stage (`tools/regdump472/`), and `build/open-ddr-regdump472.bin`, a loader with our trainer in front of it. Nothing is run. Needs the TRM text in `ref/` | - |
| `make clean-regdump472` | removes only the `regdump472` files |

The compiler, linker and `llvm-objcopy` are taken from `PATH` (the project uses LLVM 22). If they are
somewhere else, set `LLVM` and `LLD` in `local.mk`: see [bench.md](bench.md).

Variables on the `make` command line:

| Variable | Meaning |
|---|---|
| `POINT=<MHz>` | the operating point: the WCK frequency, half the data rate. Default 2736 |
| `POINT_UNTESTED=1` | accept a `POINT` from 533 to 1599 MHz (see below) |
| `EXTRA='<flags>'` | more compiler flags: the `-D` options below |
| `BUILD_ID=<text>` | the ID in the first console line and in the labels of test runs. Default: the git commit, with `+` if the tree has changes |

Objects are rebuilt when `EXTRA`, `BUILD_ID`, `POINT` or the toolchain change (`build/.flags` records them),
so no `make clean` is needed between builds with different options. The images made from `NIGHTLY` and
`UBOOT472` (below) are rebuilt when another file is named. Each such change costs a second: the Makefile
waits before it records the new setting, so that the rebuild also happens where file times are whole seconds.

Every build first runs `python3 tools/gen_point.py check`. It compares the register values that
`tools/lp5model.py` and `tools/gen_point.py` compute with the writes of the vendor trainer (Rockchip's DDR
binary) recorded in `traces/`: PHY, mode register and PLL values at 528 and 2736 MHz, and the per-frequency
controller registers of both full traces at every frequency that trainer programs (528, 534, 1320, 1968 and
2736 MHz). A mismatch stops the build.

### Operating points

Only 528 and 2736 MHz have run on hardware. `tools/gen_point.py` accepts a `POINT` under these rules:

- It must be a frequency the DDR PLL makes exactly (24 MHz x M / 2^S) and not above 3200 MHz. Otherwise the
  build stops and names the nearest exact frequencies: `make POINT=2750` answers 2736 and 2760.
- From 533 to 1599 MHz the build stops unless `POINT_UNTESTED=1` is given. For 533 to 1065 MHz the TRM
  describes a write training of its own (7.6.5.4) that `src/train.c` does not implement, and the steps the
  code takes from 1066 to 1599 MHz have never run.
- Any other value than 528 and 2736 builds with a note that it has not been run on hardware.

### Build options

Given through `EXTRA`, for example `make EXTRA=-DNO_TUNE` or `make EXTRA='-DMEMTEST_FULL=1 -DRETENTION=30'`.
The header of `src/main.c` has the same list.

| Option | Read in | Effect |
|---|---|---|
| `-DNO_TUNE` | `src/train.c` | skip the tuning of reference voltages and receivers (`tune_channel()`) |
| `-DFORCE_RANKS=1` | `src/train.c` | use only rank 0 of two fitted ranks: exercises the one-rank path on a two-rank board |
| `-DMEMTEST_FULL=<n>` | `src/train.c` | after the other tests, n passes of a pattern test over every word of the detected memory, a gigabyte at a time, with the megabytes tested in its last line. n must be at least 1: the build stops otherwise. `make memtest PASSES=n` builds and runs it |
| `-DRETENTION=<seconds>` | `src/train.c` | only with `MEMTEST_FULL`, and in place of its passes: write 256 MB, verify, wait, verify again. Prints `retention: verify 0: <count> wrong words` for the first verify, the same with `verify 1` for the second, and `bad <address>` for some of the wrong words. It uses the second 256 MB of the memory and ends with `FAIL retention:` if there is less |
| `-DSTOP_AFTER_INIT` | `src/main.c` | return 0 after the final init pass, without training and tests. The last line is then `stage0 done, stopping after init` |
| `-DSELFTEST=<address>` | `src/main.c` | after the tests, read this address through `probe_rd32()` and then directly, to try the fault handling: an address that does not answer ends the run with return code `0xe0 + n` |

`make test` waits 10 s for the lines `stage0 done` and `stage6 done`, so it fits `NO_TUNE`, `FORCE_RANKS` and
`SELFTEST` (`make test EXTRA=-DNO_TUNE`). No target runs the other two; start them with `tools/run.py`:

```bash
make EXTRA=-DSTOP_AFTER_INIT
python3 tools/run.py build/open-ddr-loader.bin --expect 'stage0 done'
make EXTRA='-DMEMTEST_FULL=1 -DRETENTION=30'
python3 tools/run.py build/open-ddr-loader.bin --expect 'stage6 done' --timeout 120
```

### Return codes

What the payload returns to the boot ROM (`enum` in `src/io.h`). `tools/run.py` reports a value other than 0
as `return code <n>`, in decimal.

| Code | Name | Meaning | Last console line |
|---|---|---|---|
| 0 | `RET_OK` | the memory is trained, tested and handed over | `stage0 done, returning 0` |
| 1 | `RET_TIMER` | the counter behind every delay and timeout did not count after `timer_init()` | `FAIL: timer check (the counter does not count), returning 1` |
| 6 | `RET_INIT` | `lp5_init()` or `lp5_detect()` failed | `FAIL: <step>, returning 6` |
| 7 | `RET_TRAIN` | `train_and_test()` failed: training, tuning, hand-over or a memory test | `FAIL: training, tuning, hand-over or memory tests (train_and_test()), returning 7` |
| `0xe0 + n` (224 to 239) | `RET_EXCEPTION` + n | an exception through vector n. A fault of the payload's own code is vector 4: `0xe4`, shown as 228 | `FAIL exception: vector <n>, esr <syndrome> (class <class>), elr <address>, far <address>` |

Codes 2 to 5 are not used. Every run that fails ends with one of these `FAIL` lines; after 6 and 7 the lines
before it say where in the step: see "How to read a failure". After an exception the boot ROM still gets its
callee-saved registers back (`bail()` in `src/start.S`). That was checked on an 8 GB board with a test build
that overwrites x21 to x28 and then executes an undefined instruction: return code 228.

## Tests

| Command | What it does | Time |
|---|---|---|
| `make test` | init, detection, training, walking-bit and address tests. Saves a register dump (`regs.json`) if a text copy of the TRM is in `ref/` | 20 s |
| `make memtest PASSES=2` | builds with `-DMEMTEST_FULL=<PASSES>` and runs it: a pattern over every word of the detected memory, inside the payload. The payload in `build/` is the test build afterwards; the next `make` rebuilds it. Options given in `EXTRA` are kept (`make memtest EXTRA=-DFORCE_RANKS=1`) | 5 min per pass for 8 GB |
| `make boot-test` | boots a Linux installer image from RAM on top of the trainer, up to its start screen | 1 min |
| `make linux-memtest MINUTES=10` | boots a RAM-only Linux that runs `stress-ng` with verification. Ends when `MEMTEST PASS` or `MEMTEST FAIL` is on the console | MINUTES + 2 min |
| `make ufs-boot` | starts the Linux installed on the board's UFS storage on top of the trainer, with U-Boot loaded over USB, and checks it over SSH | 2 min |
| `make margins N=3 BLOB=loader.bin` | N cold runs of this trainer and of the vendor trainer, taken alternately, and the comparison of their per-line windows: see "Margins" | 1 min per pair |

The numbers after `PASSES`, `MINUTES` and `N` are the defaults. `POINT` and `EXTRA` combine with `test`
(`make POINT=528 test`).

The targets drive whichever board the bench settings name; nothing in them is tied to one board, but the
files they load are (next section). `ufs-boot` needs a Linux installed on the board that answers on the SSH
host of the settings. `boot-test` waits for the lines `U-Boot SPL`, `BL31` and `Selections`; the last is from
the start screen of the installer image used here.

## The console of a run

The payload prints on UART0 at 1500000 baud. `tools/run.py` saves all of it as `uart.log` in the folder of the
run and shows the end of it. A good `make test` on the 8 GB board with the third memory IC (two channels, two
ranks each), shortened where a line has only `...`:

```console
open-ddr rk3576 stage0 <build ID>
cpu: midr 410fd034 part d03, EL3, sctlr_el3 00c50838 (mmu 0, dcache 0, icache 0)
bootrom: strap adc 2, boot source 81
timer: ok, the counter counts (changed at read 3)
speed: 1165 loops/ms without I-cache, 2619 with
survey: first 8 words of each block, read-only
...
init ch0: PHY ZQ codes: pull-up 1, pull-down 6, zq_mon 0 (ZQ_CON1 00140071)
init ch1: PHY ZQ codes: pull-up 2, pull-down 6, zq_mon 0 (ZQ_CON1 001400b1)
init: detection pass at WCK 528 MHz, 16-bit latencies, DLL lock 1d3 1d5
read ch0: rdlat 8, pass 4..18, ttot 6
detect ch0: 2 ranks, MR8 19 19, rows 16 16, 16-bit dies, 4096 MB
read ch1: rdlat 8, pass 4..18, ttot 6
detect ch1: 2 ranks, MR8 19 19, rows 16 16, 16-bit dies, 4096 MB
init ch0: PHY ZQ codes: pull-up 1, pull-down 6, zq_mon 0 (ZQ_CON1 00140071)
init ch1: PHY ZQ codes: pull-up 2, pull-down 6, zq_mon 0 (ZQ_CON1 001400b1)
init: final pass at WCK 2736 MHz, 16-bit latencies, DLL lock b2 b2
read ch0: rdlat 15, pass 5..15, ttot 7
wr ch0: rank0 centre 006e006e 00730067 cycles 1249249 1249249, rank1 centre 006d006d 00730065 cycles 1249249 1249249
read ch0 rank0: MR5 ff, MR8 19, MR4 c3
read ch0 rank1: MR5 ff, MR8 19, MR4 83
prbs ch0 rd rank0: offset -3 -4, eye 32+26 37+28, 1 run
prbs ch0 rd rank1: offset -3 -4, eye 33+26 36+28, 2 runs
prbs ch0 wr rank0: offset +0 +0, eye 33+33 33+33, 1 run
prbs ch0 wr rank1: offset +1 +0, eye 32+34 32+32, 1 run
train ch0: DLL lock b3
...
mem ch0: walking-bit test at 40000000, 0 wrong words
mem ch1: walking-bit test at 440000000, 0 wrong words
CH0 RX Vref:25.8%, RX DQS Vref:32.4%, TX Vref:21.0%,21.0%
...
results begin
...
results end
handover: stride 3, ddr_config 6, masks 0 2100 44200 88400 800
handover: OS_REG2 3bf53bf5, OS_REG3 30001005, 8192 MB
mem: address test over 8192 MB, 0 wrong words
stage6 done: training and memory tests pass on both channels
stage0 done, returning 0
--------------
PASS stage6-<build ID> (x0=0, 0.8 s)  runs/<date>-<time>-stage6-<build ID>
```

The last two lines are from `tools/run.py`; the time is from the start of the upload to the return to the
boot ROM. `stage0` and `stage6` are fixed words that the tools match; they do not number steps.

| Line | What it says |
|---|---|
| `timer: ok, the counter counts (changed at read 3)` | The counter behind every delay and timeout was seen to count: its value had changed at the third read after the first one (3 on the ROCK 4D and on the 8 GB board). Only that it counts is checked, not its rate. If it stands still the run ends with return code 1 |
| `init ch0: PHY ZQ codes: pull-up 1, pull-down 6, zq_mon 0 (ZQ_CON1 00140071)` | One line per channel in each of the two init passes: the pull-up and pull-down codes that the calibration of the PHY's own drivers found, the PHY's fail flag (`zq_mon`) and the whole status register. The flag is printed and not judged: see below |
| `init: detection pass at WCK 528 MHz, 16-bit latencies, DLL lock 1d3 1d5` | The end of an init pass, with the lock value of each channel's DLL. The detection pass runs at 528 MHz for an assumed memory, the final pass at the operating point for the memory found |
| `detect ch0: 2 ranks, MR8 19 19, rows 16 16, 16-bit dies, 4096 MB` | What `lp5_detect()` read from the memory of a channel. A channel 1 without memory gives `detect ch1: no answer, channel not used` |
| `prbs ch0 rd rank1: offset -3 -4, eye 33+26 36+28, 2 runs` | The result of PRBS fine tuning for a rank, read (`rd`) or write (`wr`): for byte 0 and byte 1 the correction of the centre and the margins to the left and right of it, all in delay steps, then the number of runs it took. More than one run is normal: see below |
| `mem ch0: walking-bit test at 40000000, 0 wrong words` | One line for every channel that has memory |
| `results begin` to `results end` | The windows of all data lines: "Margins" below |
| `mem: address test over 8192 MB, 0 wrong words` | The address test over the memory as the next stage sees it. When the channels are not interleaved there is one line per channel, starting `mem ch0:` |
| `stage6 done: training and memory tests pass on both channels` | Everything passed. On a board with one channel the line is `stage6 done: training and memory tests pass on channel 0 (channel 1 is not used)`; none of the boards tested is one |
| `stage0 done, returning 0` | The payload returns to the boot ROM with code 0 |

The section on reading the console log in [how-it-works.md](how-it-works.md) names the function behind every
line.

**The ZQ fail flag.** `zq_mon 1` does not mean that the board fails. It has been read as 1 in runs that then
passed every memory test: in 86 of 100 cold runs on the ROCK 4D and in 3 of 100 on the 8 GB board with the third
memory IC (at least one of the four lines of a run). A register dump taken after the vendor trainer on the first
8 GB board has the flag set as well (`ZQ_CON1` = 0x0014016d on channel 0). The TRM describes the bit as the fail
indication of the calibration; what sets it on boards that work is not known.

**The number of PRBS runs.** The PHY's PRBS engine now and then reports a failure although the eye is open:
about 3 % of the runs in the builds that printed every try. `prbs_run()` therefore repeats a failed run after a
pause (1 ms, then twice as long each time, up to 16 ms), up to 8 runs for a result that is applied. In 100 cold
runs on each board, 55 of the 1600 applied PRBS steps on the 8 GB board with the third memory IC needed a second
run and two of them a third; on the ROCK 4D 28 of 800 needed a second run and one of them a third. The vendor
trainer repeats such runs too: its write traces in [../traces/](../traces/README.md) show the repeats. The cause
of the failed runs is not known. A run that does not finish within 500 ms is not repeated.

## How to read a failure

1. **The last line of the test target** gives the reasons in brackets, for example

   ```console
   FAIL stage6-<build ID> (return code 7; UART output lacks /stage0 done/; UART output lacks /stage6 done/)  runs/<date>-<time>-stage6-<build ID>
   ```

   `return code <n>` is the payload's answer: the table under "Return codes". `no return to the boot ROM in
   10 s` means the payload did not come back: the last line in `uart.log` shows how far it got (`survey()`
   prints the name of a block before it reads it, so a read that hangs the bus is visible). Other reasons,
   such as `could not halt core 0`, come from the bench: [bench.md](bench.md).

2. **The last line of the console** names the step and repeats the code:

   | Last line | Failed step |
   |---|---|
   | `FAIL: timer check (the counter does not count), returning 1` | the time base |
   | `FAIL: init for the detection (lp5_init(0)), returning 6` | the init pass at 528 MHz |
   | `FAIL: detection of the memory (lp5_detect()), returning 6` | reading which memory is fitted |
   | `FAIL: init at the operating point (lp5_init(1)), returning 6` | the final init pass |
   | `FAIL: training, tuning, hand-over or memory tests (train_and_test()), returning 7` | everything after the init |
   | `FAIL exception: vector <n>, esr <syndrome> (class <class>), elr <address>, far <address>` | an exception anywhere; the code is `0xe0 + n`. `elr` is the address of the instruction, to look up in `build/open-ddr.elf`; `far` the address it accessed |

3. **The lines before it** carry the detail. A step prints one of these when it gives up:

   | Line | Meaning |
   |---|---|
   | `FAIL init ch<n>: <step>: <address> is <value>, want <value> in <mask>` | init: a wait ran out after 200 ms. The line has the register, what it holds and which bits were waited for. `<step>` names the wait, for example `PLL lock`, `DLL lock`, `normal operating mode` or `PHY ZQ calibration`. Two waits belong to no channel and start `FAIL init:` (`firewall request`, `address map update`) |
   | `FAIL init ch<n>: <step>: the controller does not acknowledge sw_done` | init: the controller did not close a programming window |
   | `FAIL init ch<n>: <step>: the controller does not acknowledge sw_done = 0` | init: the controller did not open a programming window |
   | `FAIL init ch<n>: MR<number> write` | init: a mode register write did not finish within 10 ms |
   | `FAIL detect: no LPDDR5 and no LPDDR4X memory answers on channel 0` | no read delay gives the expected answer to a mode register read on channel 0, neither after the LPDDR5 init nor after the LPDDR4X init |
   | `FAIL detect ch<n>: the read of MR<number> of rank <r> timed out` | a mode register read did not finish within 50 ms |
   | `FAIL detect: the channels differ in die width, which is not supported` | the two channels have dies of different width; one set of latencies serves both |
   | `FAIL detect ch<n>: MR8 of rank <r> is <value>, a reserved density code` | the memory answers with a density code above that of 32 Gbit |
   | `FAIL detect ch<n>: rank <r> is 16-bit, rank <r> byte mode, and rank <r> cannot use byte-mode latencies` | the two ranks of a channel have dies of different width, and the 16-bit one cannot work with the latencies of the other |
   | `FAIL read ch<n>: no read delay works` | training: the read-delay sweep found no passing value |
   | `FAIL read ch<n>: read training, fail status <bits> <bits>` | read training did not finish or found no window on some line. The two values are the PHY's fail bits of the data lines and of the DM lines |
   | `FAIL wr ch<n>: the DLL lock value gives no unit for the write delays (MDLL_CON1 <value>)` | write training at a point up to 532 MHz: the PHY's DLL reports a lock value of 0 |
   | `FAIL wr ch<n>: training did not finish` | the write training engine did not finish within 500 ms |
   | `FAIL wr ch<n>: write training, fail status <bits> <bits>` | write training did not finish or found no window on some line |
   | a `prbs` line that ends in `8 runs FAIL`, for example `prbs ch0 wr rank0: offset +0 +0, eye 1023+1023 1023+1023, 8 runs FAIL` | all 8 PRBS runs of this result failed. Margins of 1023 (0x3ff) are what the engine reported in the failed runs that were looked at |
   | `FAIL prbs ch<n> wr rank<r>: run did not finish` | a PRBS run (here a write run) did not finish within 500 ms |
   | `FAIL tune ch<n>: no receiver vref gives an open read eye` | tuning: no reference voltage of the receivers gives a read eye of the required width |
   | `FAIL tune ch<n>: write eye too small, <count> tx vref values pass` | tuning: too few reference voltages of the memory give a write eye |
   | `FAIL tune ch<n>: write eye too small, of <count> passing tx vref values no 7 are in a row` | tuning: enough reference voltages give a write eye, but not seven next to each other |
   | `FAIL tune ch<n>: training of rank <r> after tuning` | read or write training failed with the tuned settings |

   A memory test has no `FAIL` line of its own: its count line shows a number of wrong words other than 0,
   and the first wrong words are printed before it (`mem ch<n>: word <i> wrote <value> read <value>` for the
   walking-bit test, `mem: at <address> wrote <value> read <value>` for the address test). A hand-over that
   fails prints the `FAIL init:` line of the wait `address map update`.

4. **Next steps.** `make test` saves the register dump (`regs.json`) after a failed run too, and
   `tools/trm.py diff` compares it with the dump of a good run. A failure that comes and goes between cold
   runs has to be counted: the same build many times, before and after a change. The PRBS failures were
   found that way: before the repeats had a pause and more tries, three failed runs in a row ended 5 of 100
   cold runs with return code 7. With the repeats as they are now, no step needed more than three runs in
   the 200 cold runs counted above.

## Files you have to supply

They are not in the repository. Put them in `vendor/` (ignored by git) or pass the path.

| File | Needed by | What it is |
|---|---|---|
| `vendor/installer-nightly.bin` (`NIGHTLY=`) | `boot-test`, `linux-memtest` | a loader for the board with a falcon-mode second stage (U-Boot SPL, TF-A, kernel, device tree and initrd in one FIT), here a Linux installer. Only its second stage is used, never its DDR trainer |
| `vendor/u-boot-rockchip-usb472.bin` (`UBOOT472=`) | `ufs-boot` | the USB second stage of a U-Boot build for the board: SPL and U-Boot proper |
| a loader with the vendor trainer (`BLOB=`) | `margins` | a stock loader for the board. `tools/blob-capture.py` accepts only `ddr-v1.15-b56024d209`, because it uses addresses inside that binary |

`linux-memtest` also needs, on the host, `zstd`, `tar`, `cpio`, `ssh` and a public key in `~/.ssh`
(`id_ed25519.pub` or `id_rsa.pub`). The first time it copies `stress-ng`, `sshd` and their libraries from a
Linux running on the board, over SSH to the host of the setting `SSH_HOST` (default `dut`), and keeps them in
`build/memtest-progs.tar`.

## The Linux memory-test image

`tools/fit.py` repacks the FIT inside the installer loader's second stage without a U-Boot build: it replaces
the initrd, recomputes the hashes, corrects the initrd end address in the device trees and the FIT size built
into the SPL, and ends the file with its CRC-16 so that the boot ROM skips its slow check. The image keeps the
SPL, the kernel and the device trees of the loader it is made from, so `NIGHTLY` has to be a loader for the
board under test.

`tools/mk-memtest-initrd.sh` builds the initrd: the installer's BusyBox system without the installer programs,
plus `stress-ng`, an SSH server (root, your public key only) and `/usr/bin/memtest [MINUTES]`. At boot it runs
the test for the built-in number of minutes and prints `MEMTEST PASS` or `MEMTEST FAIL` on the serial console.
Wired network interfaces use DHCP and their addresses are printed, so you can also log in and run `memtest` by
hand. A USB network gadget is set up as well; macOS does not attach to it.

## Margins

Both trainers can print the windows the PHY found for every data line, read and write, per rank: `min`, `mid`,
`max` and `range` in delay steps (about 1.95 ps at 2736 MHz). Ours prints them in every run, between the lines
`results begin` and `results end`; `tools/blob-capture.py` makes the vendor trainer print its table.

`make margins N=5 BLOB=loader.bin` takes N cold runs of each, alternately, and compares the two groups
(`tools/capture-margins.sh`). The captures go to a new folder `runs/margins-<date>-<time>/`, or to
`MARGINS_DIR=<folder>`, which must not hold captures yet. Only the captures of that call are compared, and
nothing is read from or written to `results/`. Without `BLOB`, only our trainer runs; `REF='<pattern>'` then
names earlier captures to compare with:

```bash
make margins N=4 REF='results/8gb-board/margins-20261228/open-*.txt'
```

The two steps by hand:

```bash
python3 tools/margins.py extract runs/<run>/uart.log open-1.txt
python3 tools/margins.py compare 'blob-*.txt' 'open-*.txt'
```

`extract` cuts our trainer's table out of a console log. `compare A B` takes for each group one capture,
several separated by commas, or a quoted pattern, of boards with one or two ranks per channel. It averages
each group per line and reports mean and narrowest windows, the largest loss on any line and how far the
centres moved (B minus A). One line can differ by up to 10 steps between runs of the same trainer on the
same board, so compare groups of several cold runs, taken alternately. The comparisons made so far are in
[../results/README.md](../results/README.md).

## Studying a difference from the vendor trainer

- `tools/run.py LOADER --dump` saves all DDR registers the TRM names (`regs.json`); `tools/trm.py diff`
  compares two such dumps. `--stop ADDR[:N]` stops inside a payload instead of at its return, for a dump of a
  state on the way. `--keep` leaves the core halted for `tools/lab.py`, which reads and writes registers by
  name.
- `tools/wtrace.py` records the register writes of any first stage, ours or the vendor's.
  [../traces/](../traces/README.md) holds three recordings of the vendor trainer; `tools/wtdiff.py` and
  `tools/wtaddr.py` compare two.
- `tools/rock4d/dumpall.py` dumps whole register blocks, documented or not. `tools/rock4d/xplant.py` writes
  register values between the two stages of a loader and then shows what the retention check of
  `make ret472` finds.
- Without a debug probe: `make regdump472` builds a second loader stage that prints the same registers on the
  console after the first stage has returned. Pack it behind either trainer with `tools/mkldr.py`, upload the
  loader, record the console (1500000 baud) and run `python3 tools/regdump472/parse.py CONSOLE.log regs.json`.
  The result has the layout of the `regs.json` of `--dump`.

[../tools/README.md](../tools/README.md) lists every tool.

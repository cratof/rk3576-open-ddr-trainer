# Tools

Every script explains its arguments at the top of the file. "Bench" in the last column means the script
drives the hardware of [docs/bench.md](../docs/bench.md): a board in Maskrom mode over USB, its console, and
for most of them OpenOCD on the SWD pins. The others only read and write files.

The bench scripts write only RAM on the board. (`ufs-boot.sh` starts the installed Linux, which uses its
storage as on any boot.) They find the bench (serial devices, programs, how power is switched) through
`bench.py`, whose settings are in `tools/bench_local.py`. That file is not in git: copy
`bench_local.example.py` and fill it in.

## Building

| File | What it does | Needs |
|---|---|---|
| `lp5model.py` | LPDDR5 timing model: controller and PHY scheduler register values for a frequency and die width | - |
| `gen_point.py` | Writes `build/lp5_point.h`, the register values of the operating points; `check` compares the model with recorded writes of Rockchip's trainer | - |
| `lp4model.py` | LPDDR4X timing model, for the four frequencies and two die widths that were recorded; writes `build/lp4_point.h`, the points of `src/lp4init.c`; `check` compares the model with the recorded values | - |
| `mkldr.py` | Packs payloads into a loader file for `rkdeveloptool db`; checks one or extracts its second stage | - |
| `fit.py` | Lists, extracts or replaces an image of the FIT inside a USB second stage | - |
| `mk-memtest-initrd.sh` | Builds the initrd of the Linux memory test image from an installer's initrd | ssh to a Linux on the board, once |

## Running on the board

| File | What it does | Needs |
|---|---|---|
| `bench.py` | Module of the other bench scripts: Maskrom entry, console capture, OpenOCD, upload. Run by itself it lists the settings | Bench, when used by a script |
| `bench_local.example.py` | Example of the settings file `bench_local.py` | - |
| `maskrom-core0.cfg` | OpenOCD configuration: FT2232H adapter, core 0 of the RK3576 over SWD | - |
| `run.py` | Runs a loader and reports PASS or FAIL; every `make` test target uses it | Bench |
| `lab.py` | Interactive register reads and writes on the core that `run.py --keep` left halted | Bench |
| `capture-margins.sh` | `make margins`: captures the per-line windows of N runs and compares them | Bench |
| `blob-capture.py` | Reads the per-line results of Rockchip's trainer from the board, for `margins.py` | Bench |
| `ufs-boot.sh` | `make ufs-boot`: starts the Linux installed on UFS on top of our trainer | Bench, ssh |
| `uboot-keys.py` | Stops U-Boot's autoboot on the console and types commands; used by `ufs-boot.sh` | Bench (console only) |
| `rock4d/xplant.py` | Writes register values between the two stages of a loader, then shows the result of the retention check | Bench |
| `rock4d/ret472/` | Source of that retention check, a second loader stage; `make ret472` builds it | - |
| `regdump472/` | Register dump without a debug probe: a second loader stage that prints every documented DDR register on the console (`make regdump472`), and `parse.py`, which makes the `regs.json` of `run.py --dump` of the console log | TRM text |

## Looking at results

| File | What it does | Needs |
|---|---|---|
| `margins.py` | Cuts the training result print out of a console log; compares the per-line windows of two groups of captures | - |
| `trm.py` | Looks up DDR registers in a local text copy of the TRM; compares register dumps | TRM text; `check` needs the bench |
| `annot.py` | Prints a register-write trace with register names | TRM text |

## Tracing Rockchip's trainer

These were used to find out what the trainer does (see [research/](../research/)). The traces they made
are in [traces/](../traces/).

| File | What it does | Needs |
|---|---|---|
| `wtrace.py` | Records every register write of a loader's first stage, with debug watchpoints | Bench |
| `wtaddr.py` | Compares two such traces address by address | - |
| `wtdiff.py` | Compares two traces of the same program by code address | - |
| `blobhits.py` | Logs every arrival of a run at one code address, with core and DDR registers | Bench |
| `blobmap.py` | Function map of a disassembled first stage: callers, callees, strings, traced writes per function | A disassembly you make yourself |
| `rock4d/dumpall.py` | Dumps whole DDR register blocks after a loader's first stage | Bench |

The folder `rock4d/` holds what was written for the investigation on the Radxa ROCK 4D. Its scripts work on
any bench that `bench.py` is set up for.

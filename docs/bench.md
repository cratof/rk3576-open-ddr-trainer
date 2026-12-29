# Bench setup

Running the trainer by hand needs only a board in Maskrom mode, a USB cable and `rkdeveloptool`. The automated
loop (`make test` and the other targets of [testing.md](testing.md)) drives a board without anyone touching
it. For that the host must be able to do three things:

1. cut the board's power and restore it with the Maskrom strap set,
2. read the CPU console (UART0, 1500000 baud),
3. halt core 0 over SWD.

`tools/bench.py` does the three for all bench tools, and `tools/run.py` is the one run everything else is
built from. Nothing about a particular bench is in the repository: device names, programs, commands and
addresses are settings in a file that git ignores.

## Host programs

| Program | Needed for | Notes |
|---|---|---|
| LLVM: `clang`, `ld.lld`, `llvm-objcopy` | every build | taken from `PATH`, or from `LLVM` and `LLD` in `local.mk`. The project uses LLVM 22 |
| `make`, `bash` | the build and the test targets | |
| Python 3 | the build (`tools/gen_point.py`, `tools/mkldr.py`) and every tool | standard library only |
| `rkdeveloptool` | every bench tool: finding the Maskrom device and the upload | with several boards in Maskrom mode on one host the stock tool refuses; then the setting `RKDEVELOPTOOL` has to name a wrapper that picks this board |
| OpenOCD | every bench tool except `tools/uboot-keys.py` | newer than release 0.12.0, see below |
| `ssh` | `make ufs-boot`, the first `make linux-memtest`, and the `'8gb'` power back end | must reach the Linux on the board without a password |
| `ping` | the `'rock4d'` power back end | |
| `zstd`, `tar`, `cpio` | `make linux-memtest` | GNU or BSD versions |
| `pdftotext` | once, to make the text copy of the TRM | only for register names: `tools/trm.py`, `tools/annot.py`, `tools/lab.py`, `tools/run.py --dump`. [../research/SOURCES.md](../research/SOURCES.md) says where the text is expected |
| `llvm-objdump` | the input of `tools/blobmap.py` | |

[../tools/README.md](../tools/README.md) lists every tool with one line each and says which ones need the
bench.

**OpenOCD.** Release 0.12.0 read registers of the RK3576 wrongly on this bench; a build of the current source
works. Configure it with the driver of your adapter (`--enable-ftdi` for the FT2232H used here). With
Homebrew: `brew install --HEAD open-ocd`.

**Linux and macOS.** The tools use POSIX serial ports and process groups and run on both; Windows is not
supported. Two things differ:

- On macOS the tools cannot set 1500000 baud (Python's `termios` has no constant for it there). A console that
  is a USB serial port of a debug probe works anyway, because such a port ignores the rate; a plain USB serial
  adapter needs a Linux host.
- The `'rock4d'` back end has only been used on Linux. Its check for a running Linux calls `ping -c1 -W1`,
  where Linux takes the `1` as seconds and macOS as milliseconds.

## Settings

| File | Read by | Holds |
|---|---|---|
| `local.mk` | the `Makefile` | `LLVM` (the directory of the three LLVM programs) and `LLD` (path of `ld.lld`, if it is not in that directory); any other make line, for example an `export PATH := ...` for the programs make starts. The head of the `Makefile` has an example |
| `tools/bench_local.py` | `tools/bench.py` | the settings of the bench, in Python. Copy `tools/bench_local.example.py`, which explains every setting, and put in your values |

Both are ignored by git. A second bench on the same host gets a settings file of its own anywhere, named by
the environment variable `BENCH_LOCAL`:

```bash
BENCH_LOCAL=~/bench-b.py make test
```

`python3 tools/bench.py` lists the settings in effect and touches no hardware; `python3 tools/bench.py setting
NAME` prints one. An upper-case name in the file that is not a setting stops every tool, so a mistyped name is
noticed.

| Setting | Meaning | Default |
|---|---|---|
| `BOARD` | the power back end: `'rock4d'` or `'8gb'`, see "Power" | none: must be set |
| `UART_DEV`, `UART_BAUD` | serial device of the CPU console (a pattern that matches exactly one device also works) and its rate | none; 1500000 |
| `RKDEVELOPTOOL`, `OPENOCD` | name or path of the two programs | `rkdeveloptool`, `openocd` |
| `OCD_CFG` | OpenOCD configuration, one file or a list | `tools/maskrom-core0.cfg` |
| `OCD_TCL_PORT` | Tcl port the tools give that OpenOCD (they start it with this port and with its telnet and gdb ports closed). Two benches with OpenOCD at the same time on one host need different values | 6666 |
| `SSH_HOST` | `ssh` destination of the Linux installed on the board | `dut` |
| `RUNS_DIR` | where the record of every run goes | `runs/` in the repository |
| `RELAY_MASKROM_CMD`, `RELAY_DIR`, `PING_HOST` | for `BOARD = 'rock4d'` | none |
| `CTRL_DEV`, `CTRL_STATUS_CMD`, `CTRL_STATUS_RE`, `CTRL_OFF_RE`, `CTRL_OFF_CMD`, `CTRL_MASKROM_CMD`, `CTRL_MASKROM_MODE`, `CTRL_BOOT_CMD`, `CTRL_BOOT_MODE` | for `BOARD = '8gb'` | none |

## Hardware

### SWD adapter

The debug port of the RK3576 is on the microSD pins: SWCLK on SDMMC0_D2 (GPIO2_A2), SWDIO on SDMMC0_D3
(GPIO2_A3). The TRM calls the signals JTAG_TCK_M0 and JTAG_TMS_M0 (part 1, Table 9-1), but the port is
two-wire SWD. By default the pads are connected to it, so in Maskrom mode it works without any register write;
U-Boot SPL and Linux close it.

An FT2232H board on channel B is used here, and `tools/maskrom-core0.cfg` is the OpenOCD configuration for it
(core 0 only). Another adapter needs a copy of that file with the adapter part replaced, named in `OCD_CFG`;
the target part must stay, because the tools use the targets `core0` and `rk.apb` by name. Check the I/O
voltage of the pins before connecting a 3.3 V adapter, and keep the card-detect switch open. While the adapter
is in the card slot the board cannot boot from a card.

### Power: two back ends

How power is switched depends on the board. The setting `BOARD` selects one of two ways; both end with a
fresh Maskrom session, which every run starts from.

**`BOARD = 'rock4d'`: relays.** For the Radxa ROCK 4D, or any board with relays on its power input and across
its Maskrom button. `RELAY_MASKROM_CMD` is one command of your own that cuts power, holds the button,
restores power and releases the button; `bench.py` runs it (in `RELAY_DIR`) and stops if it fails. The relays
cut power without asking, so unless the board is already in Maskrom mode `bench.py` first pings `PING_HOST`,
the address of the board's Linux, and refuses while it answers. The setting must be given; `PING_HOST = ''`
goes without that check.

The ROCK 4D bench:

1. USB from the board's USB 3.0 Type-A port to the host for the Maskrom upload, with an A-to-A cable whose
   5 V wire is cut.
2. Relays on the power input and across the Maskrom button.
3. A USB serial adapter on UART0 (40-pin header: pins 8 and 10, ground on 6). Read the adapter directly: a
   network serial server in between lost the first lines after power-on.
4. The SWD adapter in the microSD slot. Linux is therefore started from RAM.

**`BOARD = '8gb'`: a power controller with a command console.** For a board whose own power controller
switches the CPU's supply and drives the Maskrom strap, and takes commands on a serial console. The `CTRL_`
settings give that console's device, the commands for "CPU off", "CPU on with the Maskrom strap" and "normal
power-on", the command that asks for the state, and the patterns of its replies. `bench.py` asks for the state
before it cuts power, after it has, and after the Maskrom command, and stops when a reply fits no pattern:
"cannot tell" is never taken for "off". Before power is cut, a Linux that answers on `SSH_HOST` is shut down
with `sudo systemctl poweroff`. If the board was powered on normally and SSH does not answer, `bench.py`
refuses to cut power. Only this back end can power the board on normally again (`tools/run.py --boot`).

The 8 GB board's bench: USB to the host for the Maskrom upload, the serial ports of the board's debug probe
for the CPU console and the power controller's console, and the SWD adapter. A stable supply matters: a weak
one caused resets during training that looked like trainer faults.

## What a run does

`python3 tools/run.py LOADER` is what every test target calls:

1. Start recording the CPU console. Enter a fresh Maskrom session through the power back end and wait for the
   Maskrom USB device.
2. Start OpenOCD, halt core 0, check that it is in the boot ROM, set a breakpoint on the boot ROM address
   that the first stage of a loader returns to (`0x1dc8`), resume. If the Tcl port already answers, the run
   stops: it would be another run's OpenOCD or another board's.
3. Upload the loader with `rkdeveloptool db`. The boot ROM runs its first stage, the trainer.
4. When the breakpoint is hit, or after `--timeout` seconds: PASS needs the return, x0 = 0 and every
   `--expect` pattern in the console output. `--dump` saves all DDR registers the TRM names.
5. With `--go SECONDS`: let the boot ROM load and start the second stage, record the console for that long or
   until `--go-until` matches, and require every `--go-expect` pattern.
6. Write the record to a new folder `runs/<date>-<time>-<label>/`: `uart.log`, `openocd.log`, `result.json`
   (verdict, reasons, core registers at the stop), `regs.json` with `--dump`. Print `PASS` or `FAIL` with the
   folder; the exit status is 0 or 1.

`--keep` leaves OpenOCD running and the core halted after a pass, for `tools/lab.py` and
`tools/blob-capture.py`; `lab.stop()` ends that OpenOCD. The other bench tools (`tools/wtrace.py`,
`tools/blobhits.py`, `tools/rock4d/dumpall.py`, `tools/rock4d/xplant.py`) make the same Maskrom entry and
upload themselves and also leave their logs in a folder under `runs/`.

## Rules the tools keep, and you should too

- Only RAM is written. No tool writes storage, OTP or the flash of a power controller. `make ufs-boot` starts
  the installed Linux, which uses its storage as on any boot.
- Power is not cut under a running Linux: see the two back ends. Do not work around a refusal; shut Linux
  down.
- The power controller gets only the commands of the `CTRL_` settings.
- One reader per serial port. A run holds the console for its whole time: do not start a second bench tool or
  a terminal on that port meanwhile.
- A Linux installer image can erase storage from its user interface. `make boot-test` only watches it start
  and sends it no input. The image of `make linux-memtest` has the installer programs removed, and
  `tools/mk-memtest-initrd.sh` checks that; do not put a stock installer loader in its place for unattended
  runs.
- The U-Boot used for `make ufs-boot` enters its USB recovery mode when it was loaded over USB, unless
  autoboot is stopped, which `tools/ufs-boot.sh` does on the console. If that fails, the board appears as a
  USB download device again, now served by U-Boot: do not send it `rkdeveloptool` commands, they can write
  storage.

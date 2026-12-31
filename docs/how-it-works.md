# How the trainer works

This follows one run from the entry to the return to the boot ROM, in the order of the code. For every step it
names the function and its file in `src/`, the section of the TRM that the step follows, and what is taken
from the vendor trainer's behaviour where the TRM says nothing or the code does something else.

- **TRM** is the public RK3576 TRM V1.2. The DDR subsystem is chapter 7 of Part 2: "7.6.3 step N" is a step
  of its LPDDR5 initialisation list, and 7.6.5 is its LPDDR5 training procedure. Register and field names are
  the TRM's, as in `src/ddrctl.h`, `src/ddrphy.h` and `src/soc.h`.
- **The vendor trainer** is Rockchip's `ddr-v1.15-b56024d209` ("the blob" in file names and in the notes).
  What is known of it is in `research/blob/` and `traces/`. Where it is the only source of a step, the reason
  for the step is usually not known, and the text says so.
- **Frequencies** are WCK frequencies: "2736 MHz" is 5472 Mbit/s. The command clock CK is WCK/2 up to
  1600 MHz and WCK/4 above.
- **LPDDR4X.** This document follows the LPDDR5 path, which runs first. If no LPDDR5 memory answers, the
  init and the detection run again for LPDDR4X (`lp4_init()` in `src/lp4init.c`); training, tuning, hand-over
  and tests are the same functions for both memory types. [lpddr4.md](lpddr4.md) lists what differs.

What is not done and what is untested: [status.md](status.md).

## Overview

The steps of one run, in order, with the source file of each. "Start" is section 1 of this document,
"Initialisation and detection" sections 2 to 5, "Training and tuning" section 6, and "Hand-over, test and
return" sections 6 and 7. Everything from "Training" to "Address test" is `train_and_test()` in `train.c`.

```mermaid
flowchart TB
    start === a1 ~~~ init === a2 ~~~ train === a3 ~~~ finish
    a1["▼"]:::arrow
    a2["▼"]:::arrow
    a3["▼"]:::arrow
    classDef arrow fill:none,stroke:none,font-size:56px,line-height:46px

    subgraph start ["<b>Start</b>"]
        direction LR
        rom(["<b>Boot ROM</b><br/>loads the payload<br/>(0x471) into SRAM<br/>and calls it at EL3"])
        entry["<b>Entry</b><br/>own stack,<br/>exception vectors<br/><code>start.S</code>, <code>exc.c</code>,<br/><code>link.ld</code>"]
        cons["<b>Console and timer</b><br/>UART0, 24 MHz counter,<br/>instruction cache<br/><code>uart.c</code>, <code>timer.c</code>,<br/><code>main.c</code>"]
        survey["<b>Survey</b><br/>read-only dump<br/>of the DDR blocks<br/><code>survey.c</code>"]
        rom --> entry --> cons --> survey
    end

    subgraph init ["<b>Initialisation and detection</b>"]
        direction LR
        soc["<b>SoC preparation</b><br/>firewall and GRF<br/>writes, plain address<br/>map, DDR pads out<br/>of retention<br/><code>soc_prepare()</code><br/>in <code>lp5init.c</code>"]
        init0["<b>Initialisation,<br/>detection pass</b><br/>both channels<br/>at 528 MHz, for an<br/>assumed memory<br/><code>lp5_init(0)</code><br/>in <code>lp5init.c</code>"]
        det["<b>Detection</b><br/>channels, ranks,<br/>die width and density,<br/>read from the<br/>mode registers<br/><code>lp5_detect()</code><br/>in <code>train.c</code>"]
        init1["<b>Initialisation,<br/>final pass</b><br/>again from the reset,<br/>at 2736 MHz, for the<br/>detected memory<br/><code>lp5_init(1)</code><br/>in <code>lp5init.c</code>, values:<br/><code>tools/gen_point.py</code>"]
        soc --> init0 --> det --> init1
    end

    subgraph train ["<b>Training and tuning</b>"]
        direction LR
        t1["<b>Training</b><br/>per channel:<br/>read-delay sweep,<br/>read training,<br/>write training"]
        t2["<b>PRBS fine tuning</b><br/>delays moved to the<br/>centre of the eye;<br/>a failed run<br/>is repeated"]
        t3["<b>Walking-bit test</b><br/>at the start<br/>of each channel"]
        t4["<b>Tuning</b><br/>reference voltages<br/>of receivers and<br/>memory, receiver<br/>offset and duty"]
        t5["<b>Run-time settings</b><br/>refresh timing for<br/>the memory size,<br/>periodic write<br/>training on"]
        t1 --> t2 --> t3 --> t4 --> t5
    end

    subgraph finish ["<b>Hand-over, test and return</b>"]
        direction LR
        t6["<b>Hand-over</b><br/>address map of the<br/>two channels, memory<br/>description in the<br/>OS registers<br/><code>handover()</code><br/>in <code>train.c</code>"]
        t7["<b>Address test</b><br/>over all of<br/>the memory<br/><code>addr_test()</code><br/>in <code>train.c</code>"]
        ret["<b>Return<br/>to the boot ROM</b><br/>0: the memory works<br/>1, 6, 7 or 0xe0+n:<br/>a step failed, FAIL<br/>line on the console<br/><code>main.c</code>,<br/><code>bail()</code> in <code>start.S</code>"]
        next(["<b>Boot ROM</b><br/>after a 0: loads the<br/>next stage (0x472)<br/>into DRAM<br/>and starts it"])
        t6 --> t7 --> ret --> next
    end

    linkStyle 0,2,4 stroke-width:8px
```

## Source files

| File | What it holds |
|---|---|
| `start.S` | `_start`: instruction cache invalidated, own stack, the entry frame, `.bss`, own exception vectors; `bail()`, the way back to the boot ROM |
| `link.ld` | the layout in SRAM: load address `0x3ff81000`, `.bss`, 8 KB of stack |
| `main.c` | `trainer_main()`: the order of the steps; its header lists the return codes and the build options |
| `uart.c`, `timer.c` | console (`uart_init()`, `print()`) and time base (`timer_init()`, `timer_runs()`, `udelay()`) |
| `exc.c` | `exc_handler()` for faults, and `probe_rd32()`, a register read that survives a bus fault |
| `survey.c` | `survey()`: read-only dump of the DDR-related blocks as the boot ROM leaves them |
| `lp5init.c` | `lp5_init()`: reset and initialisation of both channels, sections 2 and 3 |
| `train.c` | `lp5_detect()` and `train_and_test()`: sections 4 to 7 |
| `ddrctl.c`, `meminit.c` | the two controller helpers that `lp5init.c` and `train.c` share: `ddrctl_sw_done()`, `ddrctl_mrw()` |
| `io.h` | register access, return codes, `struct lp5_geom`, the prototypes of the steps |
| `soc.h`, `ddrctl.h`, `ddrphy.h` | register names: SoC blocks, DDR controller, DDR PHY |
| `build/lp5_point.h` | generated by `tools/gen_point.py`: the register values of the operating points (section 8) |
| `build/lp4_point.h` | generated by `tools/lp4model.py`: the register values of the LPDDR4X points (`docs/lpddr4.md`) |

## Blocks involved

| Block | Address | Role here | In the TRM |
|---|---|---|---|
| DDRCTL0, DDRCTL1 | `0x28000000`, `0x29000000` | memory controller of each channel; four timing sets, of which set 0 is used | Part 2, 7.4.3 |
| DDRPHY0, DDRPHY1 | `0x2a020000`, `0x2a030000` | PHY of each channel, with its own training engines | Part 2, 7.4.6 |
| DDR0_CRU, DDR1_CRU | `0x27228000`, `0x27230000` | two PLLs, the clock mux and the resets of one PHY each | Part 1, 2.8 and 2.9 |
| CRU | `0x27200000` | resets of the controllers, the PHYs' APB clock, the UART clock | Part 1, chapter 2 |
| DDR_GRF | `0x26012000` | glue signals: PHY clock gate, `dfi_init_complete` override, chip selects, port QoS | Part 1, 5.9 |
| PMU0_GRF, PMU1_GRF | `0x26024000`, `0x26026000` | retention of the DDR pads; the OS registers for the next stages | Part 1, 5.3 and 5.4 |
| CCI_GRF, NPU_GRF | `0x26010000`, `0x26018000` | QoS and urgency settings | Part 1, 5.8 and 5.12 |
| SYS_SGRF | `0x26004000` | which system address reaches which channel | address map only |
| FW_SYSSGRF, PMU0_SGRF | `0x26005000`, `0x26000000` | written once in `soc_prepare()`; function not identified | address map only |
| CCI, INTERCONNECT | `0x27500000`, `0x27f00000` | one bit after a change of the address map; seven registers of the QoS list | address map only |
| HPTIMER, UART0 | `0x27400000`, `0x2ad40000` | time base and console | Part 1, chapters 16 and 33 |

For the blocks that the TRM lists in its address map without describing their registers, the names in `soc.h`
say what the code does with a register, or are its offset.

## 1. Entry, console, timer, survey

**Loading.** In Maskrom mode the boot ROM takes two payloads over USB. The first ("0x471") is copied to SRAM
at `0x3ff81000` and called; it must bring up DRAM and return 0. The second ("0x472") is then copied to DRAM at
`0x40000000` and started. `tools/mkldr.py` packs payloads into the loader file that `rkdeveloptool db`
uploads. The trainer is such a first payload.

**Entry and exit** (`start.S`, `link.ld`). The boot ROM calls `_start` like a C function. On the boards tested
the CPU is then at EL3 with interrupts masked and the MMU and both caches off. `_start` does this, in order:

- It invalidates the instruction cache (`ic iallu`, then `dsb` and `isb`). What the cache holds at the entry
  is not known, and the payload leaves the cache enabled when it returns, so code that the boot ROM loads
  to the same address later in the session can be entered with the cache on. The tests do not load a
  second payload to that address in one session: that case is untested.
- It switches to the payload's own stack and saves in an entry frame what the way back needs: the boot
  ROM's frame pointer, return address, stack pointer and exception vectors, and x19 to x28, the registers
  that a called function has to give back unchanged.
- It clears `.bss`, installs its own exception vectors and calls `trainer_main()`.

The value that `trainer_main()` returns goes back to the boot ROM in x0, through `bail()`, which restores
everything in the entry frame. An exception that nothing expects ends in `exc_handler()` (`exc.c`), which
prints a line that starts with `FAIL exception:` and leaves through `bail()` as well: the run ends with an
error code instead of a hang, and the boot ROM gets x19 to x28 back on that way too. That was checked on an
8 GB board with a test build that fills x21 to x28 with other values in `trainer_main()` and then executes
an undefined instruction: the return code was 228 (`0xe4`), and x21 to x28 held the boot ROM's values.

| Return code | Meaning |
|---|---|
| 0 | memory trained, tested and handed over |
| 1 | the counter of the time base did not count after `timer_init()` |
| 6 | `lp5_init()` or `lp5_detect()` failed |
| 7 | `train_and_test()` failed: training, tuning, hand-over or a memory test |
| `0xe0` + n | exception through vector n; a fault of the payload's own code is `0xe4` |

After the codes 1, 6 and 7 the last console line is `FAIL: <step>, returning <code>`. The steps behind 6 and
7 print lines of their own before it that say what went wrong (section 9).

**Before the DDR blocks are touched** (`trainer_main()` in `main.c`):

1. `uart_init()` (`uart.c`): UART0 clocked from the 24 MHz oscillator, its two pins switched to the UART,
   1500000 baud 8N1 (TRM Part 1, chapter 33). The first line printed is the banner with the build ID.
2. `report_cpu()` and `report_bootrom()` print the state the boot ROM calls the payload in.
3. `timer_init()` (`timer.c`): the ARM generic counter shows the count of the HPTIMER block (TRM Part 1,
   chapter 16), which has to be started. The steps are those of U-Boot's `rockchip_stimer_init()`. CNTFRQ_EL0
   is set to 24 MHz. Then `timer_runs()` checks that the counter counts: it reads the counter until the
   value changes, at most a million times. Everything later waits on this counter and would hang if it
   stood still, so the check is a loop that ends either way. The line
   `timer: ok, the counter counts (changed at read N)` tells at which read the value had changed: N was 3 on
   the two boards tested with this code. The rate of the counter is not measured. It is taken to be 24 MHz,
   which is what the reset values in the TRM give.
4. `speed_test()` without and with the instruction cache. `icache_enable()` switches the cache on in
   between (SCTLR_EL3.I), and it stays on. It holds nothing from before the payload, because `_start`
   invalidated it.
5. `survey()` (`survey.c`): the first 8 words of nine DDR-related blocks, read through `probe_rd32()`.
   Nothing is written.

The console texts contain the words "stage0" and "stage6": the banner, a line that starts with `stage6 done`
after training and tests, and `stage0 done, returning 0` as the last line. They are fixed words that the
Makefile's test targets and the tools wait for; they do not number the steps of this document.

## 2. SoC preparation: `soc_prepare()`

In `lp5init.c`, called by `lp5_init()` in the detection pass only. None of it is in TRM 7.6.3: the writes and
their order are the vendor trainer's (`research/blob/1-main-detect.md`, section 4).

- **FW_SYSSGRF:** four writes to three registers and a wait for an acknowledge in a fourth. What they do is
  not identified.
- **Registers the TRM names:** `CCI_GRF_CCI_CON3.awcache_buf_sel_m0..2` = 1 (the "bufferable" bit of the three
  CCI masters comes from the GRF), `PMU1_GRF_SOC_CON7.uart0rx_low_dly` = 24000000 and
  `PMU0_GRF_SOC_CON0.clk_deepslow_sel` = 0. Why the vendor trainer writes them here is not known.
- **One bit in PMU0_SGRF and four in SYS_SGRF** (`SYS_SGRF_0300`): not identified.
- **Address decoding,** `sgrf_set_map()` with a plain map: two channels, not interleaved, channel 0 from
  `0x40000000` and channel 1 from `0x4_4000_0000`. The walking-bit test of section 6 relies on it. The TRM
  does not describe these SYS_SGRF registers: their names in `soc.h` and the update sequence (request,
  acknowledge, one bit in the CCI block, commit) are read from the vendor trainer's writes.
- **Pad retention:** `PMU0_GRF_SOC_CON4` releases the DDR pads of both channels from retention, in two steps.

## 3. Initialisation: `lp5_init()`

`lp5_init(0)` is the detection pass: both channels at 528 MHz for an assumed geometry (two ranks of 17 row
bits, 16-bit dies), enough to read mode registers. `lp5_init(1)` is the final pass: every step again, from the
channel reset, at the operating point and for the geometry that detection found. Both run the same code; what
differs comes from `geom[]` and from the table of register values that `pt` selects (section 8).

The frame is the step list of TRM 7.6.3. A bring-up written from that list alone reached normal operating
mode, but the memory did not answer (`research/trm-only-bringup/`). `lp5_init()` follows the order in which
the vendor trainer does the same steps (`research/blob/1-main-detect.md`, sections 4 and 7). The work is done
in phases, each for all present channels before the next begins:

| Phase | Function (`lp5init.c`) | TRM 7.6.3 | From the vendor trainer's sequence |
|---|---|---|---|
| before A | in `lp5_init()` | condition of step 2 | the PHYs' APB clock (`pclk_ddr_root`) is slowed to 3 MHz for the time the PHY runs at 24 MHz |
| A, per channel | `pll_bypass()`, `chan_reset()` | 2 to 14 | only the A PLL is used (see below); the resets are asserted first, because the second pass arrives with a running channel; the controller's APB reset is a pulse in step 14; the waits of 5, 10 and 50 us |
| | `ctl_config()` | 15 | the values of the constants and of the port and scheduler settings; three registers that the vendor trainer writes twice are written once (below) |
| | `phy_zq_config()` | 23, with 31 and 32 | reference voltages and termination are set here, before the memory is started, not after it |
| | `ctl_addrmap()` | 15 | the two address-map layouts (section 5) |
| | `ctl_release()` | 16, 18 to 21 | step 17 is not done; the ports are off and `OPCTRL1.dis_hif` is set around steps 18 to 20 |
| | `phy_config()` | 22, with 39, 40 and 42 | the settings that the TRM places after the DLL lock are written here |
| | in `lp5_init()` | 26 | done before step 25, and by OR, so `MRCTRL0` is `0x38` and not 8 |
| final pass | `bus_settings()` | none | the vendor trainer's list of QoS and urgency settings |
| B | in `lp5_init()` | 24, 25 | |
| C | in `lp5_init()` | 27, and the wait of 28 | the length of the wait, 2210 us; its relation to the programmed reset timers is not worked out |
| D, per channel | `phy_resync()`, chip select pulse | 28 | the resync before the pulse and 2 us after it |
| | `mode_registers()` | 29 | which mode registers, and in which order |
| | `zq_calibrate()` | 30, 33 | one ZQ calibration command to the memory before step 30, then automatic ZQ on. Not from either source: the result of the PHY's calibration is read and printed (below) |
| | `pll_switch()` | 34 | the A PLL is reprogrammed inside the handshake; `dvfs_clk_mode` = 0 |
| after D | in `lp5_init()` | 34, the PCLK item | `pclk_ddr_root` is put back after both channels have switched |
| E | `dll_lock()` | 35 to 38 | the GRF's `dfi_init_complete` value is also set back to 0 |
| final pass | in `lp5_init()` | none | temperature derating on |

Step 41 of the list is the training (section 6).

- **The 24 MHz phase.** With the PLL in bypass the PHY runs from the 24 MHz oscillator, with the master DLL
  off and the lock value forced (`MDLL_CON0.ctrl_force` = `0x2ef`, step 24). The DFI initialisation, the
  mode register writes and both ZQ calibrations happen in that state.
- **One PLL for two.** Each channel has two PLLs (TRM 7.3.2). In the TRM the A PLL stays at 24 MHz, the B PLL
  is locked at the target frequency beforehand, and step 34 only moves the clock mux. `pll_switch()` does what
  the vendor trainer's init does: inside the frequency-change handshake between controller and PHY it
  reprograms the A PLL, waits for its lock and writes the mux to the A PLL. The B PLL is never touched.
- **Derating.** The final pass ends by setting `DERATECTL0.derate_enable`: the controller then reads MR4 at
  intervals and adapts the refresh rate and the derated timings to the temperature. The timing set of the
  operating point is computed for derating (`tools/lp5model.py`), and the vendor trainer also ends with the
  bit set. The write relies on the reset values of the other fields of that register and on the byte
  selection that `ctl_config()` writes to `DERATECTL1` and `DERATECTL2`; the conditions are in the comment at
  the end of `lp5_init()`.
- **Bus settings.** `bus_settings()` is the vendor trainer's list of common performance settings: QoS and
  urgency registers of CCI_GRF, NPU_GRF and DDR_GRF, which the TRM describes (DDR_GRF: 7.3.1.1 and 7.3.1.2),
  and seven INTERCONNECT registers, which it does not. The vendor trainer applies the list in its final pass
  only, and so does `lp5_init()`. Whether memory access works without them was not tested.
- **Single writes in `ctl_config()`.** The vendor trainer writes `RFSHMOD0`, `SCHED0` and `SCHED1` twice
  while the controller core is in reset: first with general values, then with the values of its
  per-channel list of port and scheduler settings, and it applies that list in its final pass only.
  `ctl_config()` writes each of the three once, with the list's value, in both passes. In the final pass
  the registers hold the same values as with two writes.
- **ZQ result line.** Step 33 of the TRM list waits for `ZQ_CON1.zq_done` and looks at nothing else.
  `zq_calibrate()` also reads the rest of that register, before it takes the start bit back, and prints one
  line per channel in each pass, for example
  `init ch0: PHY ZQ codes: pull-up 1, pull-down 6, zq_mon 0 (ZQ_CON1 00140071)`. The codes are the fields
  `zq_pmon` and `zq_nmon`; the fail flag is `zq_mon`, the only failure indication of the calibration that
  the TRM documents. The flag is printed and does not end the run: it was seen set on both boards tested
  with this code, in runs that passed every memory test ([status.md](status.md)).
- **Programming window.** Most controller fields that are changed after the core has left reset are
  "quasi-dynamic" (TRM 7.6.1): they may be written only between `SWCTL.sw_done` = 0 and `sw_done` = 1, and
  count once `SWSTAT.sw_done_ack` follows. `ddrctl_sw_done()` (`ddrctl.c`) opens and closes that window;
  `lp5init.c` and `train.c` call it around every such write. `ddrctl.h` lists the programming modes. In
  `lp5init.c` the closing goes through `window_close()`, which ends the run if the controller does not
  acknowledge within 10 ms. Whether an opening was acknowledged is not looked at, and `train.c` looks at
  neither ([status.md](status.md)).
- **Mode register writes** go through the controller with `ddrctl_mrw()` (`meminit.c`), in the sequence the
  TRM's descriptions of `MRCTRL0` and `MRSTAT` ask for.
- **Failures.** Every way in which `lp5_init()` can fail prints one line that names the channel and the
  step: a wait that runs out after 200 ms (DFI init, ZQ, normal operating mode, PLL lock, DLL lock), a
  programming window that is not closed, a mode register write that does not go out. The two waits on SoC
  registers, in `soc_prepare()` and `sgrf_set_map()`, belong to no channel. Section 9 has the lines.

## 4. Detection: `lp5_detect()`

In `train.c`, after the detection pass, per channel:

- The read-delay sweep (`rd_sweep()`, section 6), here by reads of MR12. No answer on channel 0 means there
  is no LPDDR5 memory: `trainer_main()` then tries LPDDR4X (`docs/lpddr4.md`). No answer on channel 1: the
  channel is left out.
- MR8 of rank 0. A second rank counts as fitted if MR12, MR5 and MR14 read the same on rank 0 and rank 1;
  then MR8 of rank 1 is read as well.
- Timeouts. A mode register read has 50 ms. A read of MR8 (or of MR0, below) that times out ends the run
  with a FAIL line, and so does an MR8 with a density code above 8, which the code takes as reserved.
  The reads that compare the two ranks are different: there a timeout counts as "no second rank"
  ([status.md](status.md)).
- The geometry. Column and bank address bits are fixed at 10 and 4. The row address bits of a rank come from
  the density field of its own MR8: `(code + 1) / 2 + 13`. An odd density code is a 3/4-size density. The
  controller and the hand-over word have one setting for that per channel, so a channel whose two ranks
  differ in it ends the run with a FAIL line. The IO width field of MR8 tells 16-bit dies from 8-bit dies
  in byte mode, where two dies make up a rank: one more row bit.
- A 16-bit rank beside a byte-mode rank must report in MR0 OP[1] that it can work with byte-mode latencies,
  else the run ends with a FAIL line. This case is untested.

The result is `geom[]` (`struct lp5_geom` in `io.h`). Byte mode changes the read and write latencies, so the
final pass picks the operating point for the detected die width. One point serves both channels: if the
channels differ in die width, the run ends with a FAIL line.

## 5. What follows from the geometry

- `ctl_config()`: `MSTR0.active_ranks`. `mode_registers()`: each write goes to the ranks that are fitted.
- One rank on a channel changes two values, both as in the vendor trainer's writes on a single-rank board:
  the WCK termination in MR18 is 40 ohm, where two ranks have 80 ohm each (`mr18()`), and
  `CAL_CON0.wr_per_rank_en` of the PHY is cleared (`phy_config()`).
- `ctl_addrmap()`: the controller's address map, `ADDRMAP1` to `ADDRMAP12`, from one of two layouts of the
  vendor trainer's table. Layout 6, for two ranks with the same number of row bits, has the rank bit directly
  below the row bits. Layout 2, for everything else, has it above the row bits, at the first bit above the
  address bits of the larger rank, or unused for a single rank. Row bits that the memory does not have are
  marked unused, and a 3/4-size density sets `ADDRMAP12.nonbinary_device_density`.
- `set_refresh()` (section 6, step 11) and `handover()` (section 7).

## 6. Training: `train_and_test()`

In `train.c`. The PHY has engines for read and write training; software configures them, starts them through
`SCHD_TRAIN_CON0` (`phy_train_run()`) and reads the results. A run of an engine that does not finish within
500 ms counts as failed, and `phy_train_run()` clears the engine's enables in that case as well, so that the
next run starts from the same state. The TRM section is 7.6.5. The TRM does not cover the read-delay sweep,
the PRBS step, the tuning and the reference of the delay tracking: there the code does what the vendor
trainer does (`research/blob/3-training.md`).

Per channel:

1. **`train_entry()`.** TRM 7.6.5, "Settings before training": `OFFSETD_CON0.upd_mode` = 0 and
   `clkm_cg_en_sw` = 1, which freezes the DLL's lock value. From the vendor trainer: the controller's
   automatic refresh and ZQ commands are off meanwhile, the delay tracking (`CAL_CON0.cal_vtc_en`) is off,
   and the step of the searches depends on the frequency.
2. **Read-delay sweep, `rd_sweep()`.** Finds `SCHD_TIME_CON0.phy_t_rddata_en`, for which the TRM gives the
   fixed value 6. As the vendor trainer does, every second value up to 18 is tried, and the lowest passing
   value plus 2 is kept (the highest passing value, if that is lower). Up to 799 MHz a pass is a correct
   read of MR12; above, a passing read training of rank 0. The controller's `DFITMG0.dfi_t_rddata_en` is set
   to match; a value whose `dfi_t_rddata_en` would not fit that 7-bit field is not tried. On the boards
   tested the passing values were always one run without a gap. If they are not,
   the choice is made within the longest run, so that the value kept has passed itself, and a WARNING line
   lists all passing values.
3. **Read training, `rd_train()`,** of all ranks, above 799 MHz. TRM 7.6.5.3: the PHY finds the window of
   every data line and of the read strobe. The pattern values are the vendor trainer's.
4. **Write training.** TRM 7.6.5.4 has three settings by frequency: under 533 MHz, from 533 to 1065 MHz, and
   from 1066 MHz. Up to 532 MHz the code runs `wr_train_low()`, the TRM's low-frequency setting in the way the
   vendor trainer does it: the PHY trains rank 0, software adds a quarter period to the result and writes it
   back for both ranks. Above 532 MHz it runs `wr_train_high()`, the TRM's setting for 1066 MHz and above,
   with four patterns and ten repeats. The TRM's setting for 533 to 1065 MHz is not implemented, which is one
   reason why `tools/gen_point.py` refuses points in that range (section 8).

   `wr_train_low()` and the PRBS step (7) write their results through the PHY's software registers: per
   rank ten words for the centres and ten for the left edges. The tenth "left" word of rank 1 is written at
   PHY offset `0x90c`, in front of its block, where the vendor trainer's PRBS step has it. The offset that
   would follow the block, `0x934`, is `DVFS0_CON5` in the TRM, a register of another kind, and is not
   written. In its own low-frequency routine the vendor trainer does write `0x934`; `wr_train_low()`
   differs from it there.
5. **`train_exit()`.** TRM 7.6.5, "Setting after training" and "Update DDRPHY DLL": the DLL locks again,
   `wrtrn_cyc_mode` = 0, `cal_vtc_en` = 1, a pulse of `ctrl_resync`; then refresh and ZQ commands again. As in
   the vendor trainer `cal_vtc_en` is set only above 532 MHz. The last item of the TRM's list,
   `CAL_CON0.dvfs_wr_train_en` = 1, is not set here: the TRM's text of the field wants it 0 during initial
   training, and the tuning trains again after this function. It is set once, at the end (step 12).
6. MR5, MR8 and MR4 of each rank are read and printed.
7. **PRBS fine tuning, `prbs_run()`,** from 1600 MHz. The PHY measures with a pseudo-random pattern, per rank
   and byte, how far the centre of the eye is from the trained position, and the margins to the left and to
   the right of it. The trained values plus that offset are written back through the PHY's software
   registers. The TRM describes the registers and names the step once (7.6.5.4) but gives no procedure: the
   sequence is the vendor trainer's. `prbs_run()` begins with `train_entry()` and ends by putting
   `cal_vtc_en` back to what it was, so the delay tracking that `train_exit()` switched on stays on. Then the
   reference of that tracking is set: the lock value the DLL had at training time
   (`MDLL_CON1.ctrl_lock_value_init`) is written to `MDLL_CON2` and taken over with a pulse of
   `lock_value_init_override`. That step is the vendor trainer's as well.

   **Repeats of a failed PRBS run.** One run is a read run or a write run on one rank. It counts as failed if it
   does not finish within 500 ms, if the PHY sets a fail bit for the rank or reports that a write run failed at
   its first step, or if a margin reads as its largest value, `0x3ff`. A failed run is repeated after a pause, 1
   ms (`PRBS_RETRY_PAUSE_US`) before the first repeat and twice as long before each further one, up to 16 ms: up
   to 8 runs where the result is applied (`PRBS_TRIES_APPLY`), and up to 3 in the measuring runs of the tuning
   (`PRBS_TRIES_MEASURE`), where a failure is the normal answer at a setting with a closed eye. A run that does
   not finish is not repeated. The repeats are there because the PHY's PRBS engine now and then reports a
   failure although the eye is open: about 3 % of the runs in the measurements. A repeat started at once often
   failed as well, and one started after a pause rarely did. The vendor trainer's recorded writes show repeats
   of the same kind. Why the runs fail is not known; the numbers are in [status.md](status.md). The console line
   of an applied run ends with the number of runs it took, for example
   `prbs ch0 wr rank0: offset +0 +0, eye 33+34 33+33, 2 runs`. If the last allowed run fails too, the line ends
   with `FAIL` and the training fails.

Then, for all channels:

8. **Walking-bit test, `walk_test()`,** on 16 words at the start of each fitted channel; the channels are not
   interleaved yet. It is the check the vendor trainer makes after its training.
9. **Tuning, `tune_channel()`,** above 1065 MHz, unless built with `-DNO_TUNE`. The TRM has none of it; the
   searches, their order and their limits are the vendor trainer's. Each candidate is judged by a measured
   eye: the reference voltage of the data receivers (64 codes, PRBS read eye of at least 25 steps), of the
   strobe receivers (the range in which read training passes), the memory's own reference in MR14 and MR15
   (10 % up and down, the best seven values in a row), then the receiver offset of every line ("DQ roc"),
   the receiver duty setting of every line ("DQ rds") and the receiver offset of each strobe ("DQS roc").
   Read and write training of each rank and PRBS fine tuning follow once more. A measuring PRBS run that
   does not finish prints a WARNING line and counts as a closed eye. A read training that fails or does not
   finish inside one of the searches, or inside the read-delay sweep of step 2, prints nothing; in the three
   receiver searches the setting it was made with is left out.
10. **Result print, `print_results()`,** between the lines `results begin` and `results end`: the per-line
    windows in the layout of the vendor trainer's own print, its header line `print_train_result-489: ch=N`
    included, so that `tools/margins.py` can compare captures of both.
11. **Refresh timing, `set_refresh()`.** The timing tables of an operating point are computed for the largest
    die size. This step replaces `t_rfc_min`, `t_xsr` and `t_pbr2pbr` by the values of the LPDDR5 refresh
    table for the size of the fitted dies, in one programming window. The size of a die is the density
    field of MR8; each rank is looked at by itself and the longest times are taken, so two ranks may differ
    in density or die width. The controller runs per-bank refresh.
    `t_rfc_min` and `t_pbr2pbr` are refresh registers, and the TRM's text of `RFSHCTL0` asks for a toggle
    of `refresh_update_level` to tell the controller that such registers have changed. `set_refresh()`
    toggles the bit once after the window, because no training follows whose own toggles would do that.
    The vendor trainer has no toggle of its own after these writes: there the bit changes in its next
    training step.
12. **The end of training,** above 1065 MHz, at the end of `train_and_test()`. Two things, each for all
    fitted channels before the next:
    - Periodic write training, TRM 7.6.5.5 and the last item of the list in 7.6.5: `periodic_wrtrn_en` for
      each fitted rank, an interval of one second in `SCHD_TRAIN_CON1`, then `periodic_en`. For a run the
      PHY takes the bus through the PHY master interface and the controller puts the memory into
      self-refresh meanwhile; that needs `DFIPHYMSTR.dfi_phymstr_en`, which `ctl_config()` sets.
    - The enables of DVFS write training, TRM 7.6.5.6: `SCHD_TRAIN_CON0.dvfs_wrtrn_en` for each fitted
      rank, then `CAL_CON0.dvfs_wr_train_en`, which is also the last item of "Setting after training" in
      7.6.5. From then on the PHY takes a write training that is not a periodic one as a DVFS write
      training. The field has to be 0 during initial training, which is why it is set here, after the last
      training, and not in `train_exit()`. Place, order and condition are the vendor trainer's: these are
      its last writes to each PHY. Between the two it also sets `dvfs_wrtrn_en` for the PHY's frequency
      sets DVFS0 and DVFS1 (`DVFS0_SCHD_TIME_CON3`, `DVFS1_SCHD_TIME_CON3`). This trainer uses the base
      set alone and leaves those two registers as they are.

    On the ROCK 4D the memory lost data within 30 s when periodic write training was missing. Later
    measurements show that the loss is not tied to that step alone; it is not understood
    ([status.md](status.md), [rock4d.md](rock4d.md)).
13. **Hand-over, `handover()`** (section 7), and then the address test, `addr_test()`: a word made from its
    own address in every 64 KiB of the detected memory, as the next stage sees it, and every word of the
    first and the last megabyte.
14. With `-DMEMTEST_FULL=n`: `full_test()`, n passes over every word.

Command bus training (TRM 7.6.5.1), gate training and write levelling are not run. The build of the vendor
trainer that was studied never runs them either.

### The read strobe without gate training

TRM 7.6.5.2 describes two ways to get a valid read strobe without gate training, and the values of the
operating points (which are the vendor trainer's, per frequency band) select one of them:

- **At 2736 MHz: auto DQS clean,** which the TRM calls mandatory above 3200 Mbit/s.
  `CAL_CON3.auto_dqs_clean` = 1, `TESTIRCV_CON0.dqs0_testircv` and `dqs1_testircv` = 3,
  `CAL_CON0.gate_cal_mode` = 0, the PHY's read termination on (`CAL_CON2.ctrl_rodt_disable` = 0), and the
  differential strobe receiver (`GNR_CON0.ctrl_dfdqs` = 1). The read preamble and postamble in MR10 are the
  ones the TRM asks for. The gate fields of `CAL_CON2` are not: the TRM gives `ctrl_gateduradj` = 1 and
  `ctrl_gateadj` = 9 or 0, the vendor trainer's values are 5 and 10.
- **At 528 MHz: the single-ended receiver.** `auto_dqs_clean` = 0 and `ctrl_dfdqs` = 0, with the PHY's read
  termination on. That is the TRM's second method, the single-ended receiver mode with termination, which it
  calls mandatory under 3200 Mbit/s.

At 528 MHz WCK also runs all the time (`MSTR4.wck_on`, MR18 OP[4], `WCK2CKSYNC_CON0`), which TRM 7.6.5 asks
for when the PHY trains at such a rate. At 2736 MHz it does not, and the PHY starts WCK itself for its own
commands (`SCHD_CMD_CON0`: step 42 of 7.6.3).

## 7. Hand-over: what the next stage finds

`handover()` in `train.c` writes, from the geometry:

- **The address decoding in SYS_SGRF** (`sgrf_set_map()`). Two channels with the same layout, the same row
  bits and ranks of the same size are interleaved ("stride"): all memory then appears from `0x40000000`. Otherwise the plain map of
  section 2 stays, with a warning; that case is untested. The values are the vendor trainer's.
- **`PMU1_GRF_OS_REG2` and `OS_REG3`:** Rockchip's "sys_reg" description of the memory, version 3, which
  U-Boot, TF-A and Linux read. The field positions are those of U-Boot's `sdram_common.h`.
  `OS_REG4` and `OS_REG5` are written as 0. `OS_REG6` gets two flags: WCK to CK ratio 4:1, and the PHY's
  16-bank mode.
- **`PMU0_GRF_OS_REG18` and `OS_REG19`:** a short form of the same, and MR8 of rank 0 of each channel. The
  vendor trainer leaves them for its own resume path.

At the return, besides usable DRAM: the controllers send per-bank refresh and ZQ commands by themselves, with
temperature derating; `PWRCTL` is 0, so the controllers never put an idle memory into power-down or
self-refresh; the PHYs run periodic write training once a second and have `CAL_CON0.dvfs_wr_train_en` set.
Outside the DDR blocks the payload leaves changed: the instruction cache invalidated and on (SCTLR_EL3.I),
CNTFRQ_EL0 = 24 MHz and the HPTIMER running, UART0 with its clock and pins, and the GRF and INTERCONNECT
values of `soc_prepare()` and `bus_settings()`. The registers x19 to x30 and the stack pointer are the boot
ROM's again, also after an exception.

Not written: the ATAGS block and the per-frequency data that the vendor trainer leaves in DRAM
([status.md](status.md)).

## 8. Operating points

An operating point is the set of values that depend on the frequency and on the die width: 33 per-frequency
controller registers and 52 further values (PLL dividers, PHY settings, mode registers).
`tools/lp5model.py` computes the controller timings, the latencies and the PHY's scheduler timings. Its
formulas are the vendor trainer's (`research/blob/2-ctl-phy-config.md`); its tables hold the JEDEC latencies
and the PHY settings the vendor trainer uses, as the head of the file says. `tools/gen_point.py` adds
the PLL dividers, the PHY and mode register values and the board's drive strength, termination and reference
voltage tables, and writes `build/lp5_point.h` with three points: the detection point (528 MHz, latencies of
16-bit dies), and `POINT` for 16-bit and for byte-mode dies. `pt` selects one at run time and the `PT_x`
macros read from it.

Every build first runs `python3 tools/gen_point.py check`. It compares what the model computes with the
register writes of the vendor trainer recorded in `traces/`: the PHY, mode register and PLL values at 528 and
2736 MHz, and the per-frequency controller registers of both full traces, which also contain the vendor
trainer's other set points (534, 1320 and 1968 MHz).

`make POINT=528` builds for another operating point. Only 528 and 2736 MHz have run on hardware. The frequency
must be one the PLL makes exactly and at most 3200 MHz; 533 to 1599 MHz is refused unless `POINT_UNTESTED=1`
is given, because `train.c` has the training steps of 528 MHz up to 532 MHz and those of 2736 MHz from
1600 MHz.

## 9. Reading the console log

The lines of a run in the order they appear, as the payload prints them now. In the tables N is a channel,
R a rank, n a decimal number, `..` a hexadecimal number, and a word in angle brackets says what stands
there.

The logs in `results/`, for example [../results/rock-4d/open.log](../results/rock-4d/open.log), are complete
runs of earlier builds. They differ from this list in three places: the `timer:` line had another text, the
`init chN: PHY ZQ codes` lines did not exist, and the `prbs` lines ended before the number of runs.

### A run that passes

| Line | Printed by | Section |
|---|---|---|
| `open-ddr rk3576 stage0 <build ID>` | `trainer_main()` | 1 |
| `cpu: midr .. part .., ELn, sctlr_el3 .. (mmu n, dcache n, icache n)` | `report_cpu()` | 1 |
| `bootrom: strap adc n, boot source ..` | `report_bootrom()` | 1 |
| `timer: ok, the counter counts (changed at read n)` | `trainer_main()`, with the result of `timer_runs()` | 1 |
| `speed: n loops/ms without I-cache, n with` | `trainer_main()`, with the results of `speed_test()` | 1 |
| `survey: first 8 words of each block, read-only`, then one line per block: name, address, the words or "fault" | `survey()` | 1 |
| `init chN: PHY ZQ codes: pull-up n, pull-down n, zq_mon n (ZQ_CON1 ..)` | `zq_calibrate()`: once per channel in each of the two passes, before the pass's `init:` line | 3 |
| `init: detection pass at WCK 528 MHz, 16-bit latencies, DLL lock .. ..`, later the same with "final" and the operating point | `lp5_init()` | 3 |
| `read chN: rdlat n, pass n..n, ttot n` | `rd_sweep()`: the passing range and the value kept. The range ends at the last value tried: at 2736 MHz that is 15 for a read latency of 15, because 17 would need a `dfi_t_rddata_en` of 128 | 4, 6 |
| `read chN: WARNING the passing values are not one run: mask .., n..n used` | `rd_sweep()`, before the line above, if a value between passing ones failed: bit n of the mask is set if the value n passed | 4, 6 |
| `detect chN: n ranks, MR8 .. .., rows n n, 16-bit dies, n MB` | `lp5_detect()` | 4 |
| `detect chN: no answer, channel not used` | `lp5_detect()`, for a channel 1 that is not fitted | 4 |
| `detect: no LPDDR5 memory answers on channel 0, trying LPDDR4X` | `trainer_main()` | 4 |
| `init: LPDDR4X detection pass at CK n MHz, DLL lock x x` (or `final pass`) | `lp4_init()`, see `docs/lpddr4.md` | 3, 5 |
| `detect chN: rank R (16-bit) uses byte-mode latencies` | `lp5_detect()` | 4 |
| `wr chN: rank0 centre .. .. cycles .. .., rank1 centre .. .. cycles .. ..` | `wr_train_high()` | 6 |
| `wr chN: unit n, edges .. .. .. .. .., cycles .. .., fail .. ..` | `wr_train_low()`, in a build for a point up to 532 MHz | 6 |
| `read chN rankR: MR5 .., MR8 .., MR4 ..` | `train_and_test()` | 6 |
| `prbs chN rd rankR: offset +n -n, eye n+n n+n, 1 run` | `prbs_run()`, for a read run (`rd`) and a write run (`wr`) of every rank: offset and margins of byte 0 and byte 1, and the number of runs it took (with the plural, runs, when it took more than one) | 6 |
| `train chN: DLL lock ..` | `train_and_test()`: the tracking reference | 6 |
| `mem chN: walking-bit test at .., n wrong words` | `train_and_test()` | 6 |
| `CHN RX Vref:n.n%, RX DQS Vref:n.n%, TX Vref:n.n%,n.n%` | `tune_channel()` | 6 |
| `DQ roc:`, `DQ rds:`, each with one entry per line, and `DQS roc: pn, nn, pn, nn` | `tune_channel()` | 6 |
| `results begin` | `train_and_test()` | 6 |
| `print_train_result-489: ch=N`, `DLL_LOCK_VAL:0x.., tFS:<n>fs, dll half off`, `RD Training result:`, `WR Training result:`, `cs:R`, `DQS0:0x.., DQS1:0x..`, `cycle:` and the rows that start with min, mid, max and range | `print_results()`: the layout of the vendor trainer's print | 6 |
| `results end` | `train_and_test()` | 6 |
| `handover: WARNING channels are not interleaved (stride 0); this layout is untested` | `handover()` | 7 |
| `handover: stride n, ddr_config n, masks .. .. .. .. ..` | `handover()` | 7 |
| `handover: OS_REG2 .., OS_REG3 .., n MB` | `handover()` | 7 |
| `mem: address test over n MB, n wrong words` | `train_and_test()`, for interleaved channels | 6 |
| `mem chN: address test over n MB, n wrong words` | `train_and_test()`, per channel if they are not interleaved | 6 |
| `stage6 done: training and memory tests pass on both channels` | `trainer_main()`. With one channel the line ends with "channel 0 (channel 1 is not used)" | 1 |
| `stage0 done, returning 0` | `trainer_main()` | 1 |

The tuning trains again, rank by rank: after the `DQS roc:` line of a channel there is one more `wr chN:`
line for each rank, and then the `prbs` lines a second time.

### A run that fails

A failed run ends with `FAIL: <step>, returning <code>` from `trainer_main()`, where the step is one of
"timer check", "init for the detection", "detection of the memory", "init at the operating point" and
"training, tuning, hand-over or memory tests", and the code is 1, 6 or 7. Before that line the step itself
prints what went wrong:

| Line | Printed by | Meaning |
|---|---|---|
| `FAIL init chN: <wait>: <address> is <value>, want <value> in <mask>` | `wait_bits()` in `lp5init.c` | a status did not come within 200 ms: "dfi_init_complete of the DFI init", "ZQ command idle", "ZQ command", "normal operating mode", "PHY ZQ calibration", "dfi_init_complete low before the PLL switch", "PLL lock", "dfi_init_complete after the PLL switch", "DLL lock" |
| `FAIL init: <wait>: <address> is <value>, want <value> in <mask>` | `wait_bits()` | the same for a register of no channel: "firewall request", "address map update" (the second also at the hand-over) |
| `FAIL init chN: <step>: the controller does not acknowledge sw_done` | `window_close()` | a programming window was not closed within 10 ms |
| `FAIL init chN: <step>: the controller does not acknowledge sw_done = 0` | `window_open()` | a programming window was not opened within 10 ms |
| `FAIL init chN: MRn write` | `mode_registers()` | a mode register write did not go out |
| `FAIL detect: no LPDDR5 and no LPDDR4X memory answers on channel 0` | `trainer_main()` | `lp5_detect()` found no read delay that gives a correct read of MR12, after `lp5_init(0)` and again after `lp4_init(0)` |
| `FAIL detect chN: LPDDR4X ranks of different die width (MR8 .. ..) are not supported` | `lp5_detect()` | |
| `FAIL init chN: LPDDR4X ranks with different row bits (n, n) are not implemented` | `lp4_ctl_addrmap()` | see `docs/lpddr4.md` |
| `FAIL init chN: MR13 or MR14 write` | `lp4_init()` | |
| `FAIL detect chN: the read of MRn of rank R timed out` | `lp5_detect()` | MR8, or MR0; MR12, MR5 or MR14 of rank 0 in the comparison of the ranks |
| `FAIL detect: the channels differ in die width, which is not supported` | `lp5_detect()` | one operating point serves both channels |
| `FAIL detect chN: MR8 of rank R is .., a reserved density code` | `lp5_detect()` | |
| `FAIL detect chN: MR8 .. ..: one rank has a 3/4-size density and the other has not, which is not supported` | `lp5_detect()` | |
| `FAIL chN: <step>: the controller does not acknowledge sw_done` | `window_close()` in `train.c` | a programming window was not closed within 10 ms: "dfi_t_rddata_en" (read-delay sweep, also in the detection), "refresh timing", "MR14 in INITMR3" (tuning, LPDDR4X) |
| `FAIL chN: <step>: the controller does not acknowledge sw_done = 0` | `window_open()` in `train.c` | the same windows, not opened within 10 ms |
| `FAIL chN: dfi_t_rddata_en n does not fit its field` | `set_dfi_rddata_en()` | a value above 127; the sweep does not try such a value |
| `FAIL detect chN: rank R is 16-bit, rank R byte mode, and rank R cannot use byte-mode latencies` | `lp5_detect()` | |
| `FAIL read chN: no read delay works` | `train_and_test()` | the read-delay sweep at the operating point |
| `FAIL read chN: read training, fail status .. ..` | `train_and_test()` | a line without a window, or the engine did not finish |
| `FAIL wr chN: the DLL lock value gives no unit for the write delays (MDLL_CON1 ..)` | `wr_train_low()` | the lock value is 0, or 1 in the DLL's normal mode |
| `FAIL wr chN: training did not finish` | `wr_train_high()`, `wr_train_low()` | the engine did not finish within 500 ms |
| `FAIL wr chN: write training, fail status .. ..` | `train_and_test()` | a line without a window, or the line above |
| `prbs chN wr rankR: offset +n -n, eye n+n n+n, 8 runs FAIL` | `prbs_run()` | the last allowed run of an applied PRBS step failed as well |
| `FAIL prbs chN rd rankR: run did not finish` | `prbs_run()` | an applied PRBS run did not finish within 500 ms |
| `prbs chN rd rankR: WARNING run did not finish, taken as an eye of width 0` | `prbs_run()` | the same in a measuring run of the tuning; the run goes on |
| `mem chN: word n wrote .. read ..` | `walk_test()` | the first four wrong words of the walking-bit test |
| `FAIL tune chN: no receiver vref gives an open read eye` | `tune_channel()` | search 1 found no code |
| `FAIL tune chN: write eye too small, n tx vref values pass` | `tune_channel()` | search 3 found fewer than seven values |
| `FAIL tune chN: write eye too small, of n passing tx vref values no 7 are in a row` | `tune_channel()` | search 3 found seven or more values, with gaps |
| `FAIL tune chN: the controller does not send the write of MR14 and MR15 (.., ..)` | `tx_vref_write()` | a mode register write of search 3 did not go out |
| `FAIL tune chN: training of rank R after tuning` | `tune_channel()` | |
| `tune chN: WARNING read training fails at the strobe receiver reference in use, which is kept` | `tune_channel()` | search 2 found no range: the training failed at the code it started from; the run goes on |
| `mem: at .. wrote .. read ..` | `addr_test()` | the first six wrong words of an address test |
| `FAIL exception: vector n, esr .. (class ..), elr .., far ..` | `exc_handler()` | an exception that nothing expected; the return code is `0xe0` + n and no `FAIL:` line follows |

A memory test that finds wrong words prints the first of them and the count in its result line; the `FAIL:`
line follows. Most of the lines in this table have not been seen on a board, because the tested boards do
not fail there ([status.md](status.md)).

### Lines of the build options

| Line | Option |
|---|---|
| `stage0 done, stopping after init` | `-DSTOP_AFTER_INIT`: the last line |
| `selftest: probe .. -> n (..)`, `selftest: reading it without a probe`, `selftest: no fault, value ..` | `-DSELFTEST=<address>` |
| `memtest: pass n, <address> to <address> done, n wrong words so far`, `memtest: at .. wrote .. read ..`, `memtest: n MB tested, n wrong words` | `-DMEMTEST_FULL=n` |
| `retention: verify n: n wrong words`, `bad <address>` | `-DRETENTION=<seconds>` with `-DMEMTEST_FULL` |

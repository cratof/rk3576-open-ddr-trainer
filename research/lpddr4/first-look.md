# LPDDR4X: first look

Written 2026-12-30, at the start of the LPDDR4 work. From three things: a run of this trainer on an LPDDR4X
board, a run of the vendor trainer (`ddr-v1.15`) on the same board with a dump of the registers it leaves, and
the same dump of an LPDDR5 board (ROCK 4D) for comparison. Written before any LPDDR4X code
existed; for the state of the code see `docs/lpddr4.md`.

The board is an ArmSoM Sige5: RK3576, 8 GB LPDDR4X (Rocfour MC4X2GM32CQ200A-42T), 2 channels of 4 GB, 2 ranks
per channel, byte-mode dies, manufacturer ID 0x13. All runs were loaded over USB in Maskrom mode, and the
registers were read over SWD with core 0 stopped at the return to the boot ROM (`tools/run.py --dump`).

## What this trainer does on LPDDR4X today

It stops in `lp5_detect()`: no read delay gives a correct read of MR12 on channel 0.

    init: detection pass at WCK 528 MHz, 16-bit latencies, DLL lock 1e0 1df
    FAIL detect: no LPDDR5 memory answers on channel 0 (other memory types are not supported)
    FAIL: detection of the memory (lp5_detect()), returning 6

The boot ROM gets 6 in x0. A second loader stage behind the trainer prints nothing. `rkdeveloptool db` reports
success all the same, so the failure shows on the console only. After a power cycle the board's own loader
trains the memory as before.

## What the vendor trainer does

Its console, shortened (the lines of the receiver calibration are left out):

    LPDDR4X, 2112MHz
    channel[0] BW=16 Col=10 Bk=8 CS0 Row=17 CS1 Row=17 CS=2 Die BW=8 Size=4096MB
    channel[1] BW=16 Col=10 Bk=8 CS0 Row=17 CS1 Row=17 CS=2 Die BW=8 Size=4096MB
    Manufacturer ID:0x13
    CH0 RX Vref:24.9%, RX DQS Vref:27.8%, TX Vref:25.8%,23.8%
    change to F1: 528MHz
    change to F2: 1068MHz
    change to F3: 1560MHz
    change to F0: 2112MHz

It returns after 0.96 s. The line format is the one of its LPDDR5 runs (`results/rock-4d/blob-v1.15.log`): a
read-delay sweep (`ttot`), the detection, the reference voltages, the receiver calibration, then the four
operating points.

**The frequency in that log is the CK frequency.** For LPDDR5 the vendor trainer prints the WCK frequency
(2736 MHz, with CK at 684 MHz). For LPDDR4X the MR2 values below fit only if 2112 MHz is CK: 4224 Mbit/s per
data line, and a command bus that runs three times as fast as the LPDDR5 one on these boards.

## The controller after the vendor trainer, against LPDDR5

155 of the 296 dumped controller registers of channel 0 are equal on the two boards, 281 of the 558 PHY
registers. The fields that select the memory type:

| Register | LPDDR4X | LPDDR5 | Meaning |
|---|---|---|---|
| `MSTR0` | `03080002` | `01080008` | bit 1 `lpddr4` in place of bit 3 `lpddr5`; `active_ranks` 3 here because this board has two ranks; `burst_rdwr` 8 in both |
| `TMGCFG_FREQn` | 0 at all four points | 1 at two of the four | `frequency_ratio`: LPDDR4 runs 1:2 everywhere |
| `DDR_GRF_CHA_CON6`, `CHB_CON6` | `00008005` | `00008000` | not decoded yet |
| `DDRPHY_GNR_CON0` | `44005028` | `4608100f` | not decoded yet |
| `ADDRMAP1`..`7` | differ | | 17 row bits, 8 banks and no bank groups, and two ranks |

Equal in both: `RANKCTL`, `ODTMAP`, `DBICTL`, `DFIMISC`, `DFIUPD0`, `DFIPHYMSTR`, `SCHED0`, `PWRCTL`, `HWLPCTL`,
`DERATECTL0`, `DFITMG1`, `DFIUPDTMG0`/`1`, and the write-levelling registers of the PHY (`WR_LVL_CON0`..`3`).

Every timing register differs (`DRAMSET1TMGn`, `DFITMG0`, `DFITMG2`, `RFSHSET1TMGn`, `ZQSET1TMG0`, `DERATE*`,
`INITTMG0`/`1`), and so do the PLL registers of the DDR CRU.

### The mode registers it programs

For LPDDR4 the controller keeps the mode register values of each operating point in `INITMR0`..`3`
(`research/ddrctl-fields.md` has the TRM's assignment). For LPDDR5 the vendor trainer leaves `INITMR0` at one
value for all points and the other three at 0. Read from the dump:

| Point | CK | MR1 | MR2 | MR3 | MR11 | MR12 | MR13 | MR14 | MR22 |
|---|---|---|---|---|---|---|---|---|---|
| F0 | 2112 MHz | `7c` | `3f` | `31` | `36` | `24` | `00` | `12` | `86` |
| F3 | 1560 MHz | `5c` | `2d` | `31` | `36` | `24` | `00` | `12` | `86` |
| F2 | 1068 MHz | `4c` | `24` | `31` | `36` | `24` | `00` | `12` | `86` |
| F1 | 528 MHz | `14` | `09` | `31` | `00` | `5c` | `00` | `5c` | `86` |

MR2 holds the read and write latency codes: 7, 5, 4 and 1, which are the codes of the LPDDR4 latency table
for these four CK frequencies. MR11 (termination in the memory) is 0 at 528 MHz and `36` above it, and the
two reference voltages (MR12 for the command bus, MR14 for data) change with it. These readings of the fields
are from memory of the LPDDR4 standard and are to be checked against a datasheet.

## What this means for the work

- **The controller driver stays.** The controller builds LPDDR4 commands itself once `MSTR0.lpddr4` is set;
  `ddrctl.c` and the mode register access need no new command code.
- **A second timing model.** `tools/lp5model.py` and `tools/gen_point.py` need an LPDDR4 counterpart. The dump
  gives the target values of four points to check a model against, as it did for LPDDR5.
- **A second init sequence.** `lp5init.c` is LPDDR5 in every value: clock ratio, PHY mode, mode registers,
  WCK. The PHY values for 0.6 V signalling have to be the ones the vendor trainer uses on this board.
- **Training.** Writes are timed by DQS, not by WCK. Which of command bus training, gate training and write
  levelling the vendor trainer runs for LPDDR4X is not known yet; for LPDDR5 it runs none of them. With CK at
  2112 MHz the command bus is the first suspect.
- **Detection.** The vendor trainer tries LPDDR4X and LPDDR4 before LPDDR5 (`research/blob-sequence.md`). Here
  LPDDR5 can stay first and LPDDR4X follow when channel 0 does not answer, so that the LPDDR5 path runs
  exactly as before.

## Open questions

1. Which training steps does LPDDR4X need on this PHY at 2112 MHz, and in what order?
2. What do `DDR_GRF_CHx_CON6` bits 2 and 0 and the changed fields of `DDRPHY_GNR_CON0` select?
3. Does the memory come up at 528 MHz with fixed delays and no training, as LPDDR5 does? That is the first
   milestone: detect, initialise and pass the pattern test at 528 MHz.
4. LPDDR4 (1.1 V, not LPDDR4X): no board with it is on the bench.

## Keeping LPDDR5 intact

The work is on the branch `lpddr4`. LPDDR4 code goes into files of its own (`lp4init.c`, an LPDDR4 model for
`gen_point.py`), entered only after LPDDR5 detection has failed. Before the branch is merged, the LPDDR5 boards
are tested again: `make test`, the cold-start loop, and a register dump that must equal the one of `main` in
every controller register.

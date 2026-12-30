# The memory of the first 8 GB board

Written 2026-12-25 from the datasheet of the part and the console output of Rockchip's trainer, before that
trainer was studied (see `SOURCES.md`). The confirmation by mode register reads and the last section were added
afterwards.

## Which part

The first board has the **SK hynix H9JCNNNFA5MLYR-N6E**. Its datasheet, which is not included in this
repository, describes it as follows:

| | SK hynix H9JCNNNFA5MLYR-N6E (Rev 1.00, 572 pages) |
|---|---|
| Density | 64 Gb (8 GB), 2 channels, 2 chip selects |
| Dies | 8 dies of 8 Gb, x8 each (byte mode) |
| Manufacturer ID (MR5) | per JEP166: SK hynix is 0x06 |
| Package | 315-ball FBGA 12.4 x 15 mm |
| Speed grade | LPDDR5-6400 |

First evidence: the console output of Rockchip's trainer on this board says `Manufacturer ID:0x6` and, per
channel, `BW=16 Col=10 Bk=16 CS0 Row=16 CS1 Row=16 CS=2 Die BW=8 Size=4096MB`. "Die BW=8" is byte mode, as in
the datasheet, and 16 row bits match its 8 Gb x8 die in 16-bank mode (65536 rows).

Confirmed by the open trainer's own mode register reads: MR5 = 0x06 and MR8 = 0x50 (byte mode, density code 4)
on both channels and both ranks, see `results/8gb-board/open.log`.

The trainer does not assume a part: it reads MR8 and chooses byte-mode or 16-bit latencies from it
(`lp5_detect` in `src/train.c`).

## Facts taken from the SK hynix datasheet

- Power-up timings tINIT1 to tINIT5: listed in `lpddr5-params.md` section 1.1.
- The memory starts its initial ZQ calibration by itself when RESET_n goes high.
- Byte-mode devices only support the byte-mode latency sets, so read and write latencies come from the
  byte-mode tables.
- The datasheet is the full LPDDR5 specification text (mode registers, training, timing tables), with the
  tables for 16-bit dies beside those for byte mode.

## Other memories

This note and `lpddr5-params.md` cover only the part above. The trainer was later run on three more
memory ICs, all with 16-bit dies: SK hynix H58G56BK7BX068 on the Radxa ROCK 4D (4 GB, one rank per channel),
and Rayson RS2G32LO5D4FDB-31BT and SCY SL5D64G32C4A on further units of the 8 GB board (two ranks per channel; MR5
reads 0xff and MR8 0x19 on both). No datasheet of these three was used. What was tested on each is in
`docs/status.md`, the logs are in `results/`.

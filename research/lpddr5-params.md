# LPDDR5 parameters for the DDR init

Written 2026-12-25, before Rockchip's trainer was studied; `SOURCES.md` says what was used later. The latencies and timings the trainer uses now are computed by `tools/lp5model.py`. Sections 7.2 and 8 carry later remarks where a question of this note was answered.

Every statement of this note is taken from:

- **H** = the SK hynix H9JCNNNFA5MLYR-N6E datasheet, Rev 1.00 (the memory of the first 8 GB board). Page numbers below are **PDF page indexes** (`p.N`); the number printed at the foot of the page is N − 6 up to p.535 and N − 2 from p.536 on.

The datasheet is not included in this repository; `SOURCES.md` lists it.

H embeds SK hynix's LPDDR5 spec rev 1.00 (based on JESD209-5A). Many values in it are still "TBD"; those are listed in section 8. Everything here is restated, not copied. "x8" = byte-mode die, "x16" = standard die. H prints the tables for x16 dies beside those for byte mode; the x16 and 16 Gb columns below are taken from them, for comparison.

The part:

| | SK hynix H9JCNNNFA5MLYR-N6E |
|---|---|
| Package | 315-ball, 2 channels, 2 CS per channel, 64 Gb (8 GB) |
| Dies | 8 × 8 Gb, **byte mode (x8)**: per channel and per CS, one lower-byte die (DQ[7:0]) and one upper-byte die (DQ[15:8]) (H p.3-4) |
| Speed grade | LPDDR5-6400 |
| Latency family | byte-mode (RL Set 1 as baseline, x8 nWR, x8 tWR/tWTR) |
| ZQ balls | ball map shows only `ZQ_A` (H15); the mirror position is RFU (H p.5) |

---

## 1. Power-up and initialization

H p.37-41 (section 4.1), ZQ p.42-51.

### 1.1 Timing parameters (H Table 18/19 p.40-41)

| Symbol | Min | Max | Meaning |
|---|---|---|---|
| tINIT0 | – | 20 ms | supply ramp time (first rail at 300 mV → all rails in range) |
| tINIT1 | 200 µs | – | RESET_n low after supplies are stable |
| tINIT2 | 10 ns | – | CS low before RESET_n rises |
| tINIT3 | 2 ms | – | CS low after RESET_n rises |
| tINIT4 | 5 tCK | – | stable CK before the first CS high |
| tINIT5 | 2 µs | – | idle time before the first MRW/MRR |
| tZQLAT | max(30 ns, 4 nCK) | – | quiet time after ZQCal Latch |
| tCKb | 18 ns (tested min) | – | boot clock period; a faster boot clock is "system dependent" |
| tPW_RESET | 100 ns | – | RESET_n low for a reset with power kept on |

### 1.2 Sequence

1. Ramp supplies: VDD1 first or together with VDD2H, VDD2H ≥ VDD2L, VDD2L > VDDQ − 200 mV. RESET_n low (≤ 0.2 × VDD2H). All other inputs between VILmin and VIHmax; CS at or below ViLPD(max). Ramp ≤ tINIT0.
2. Hold RESET_n low ≥ tINIT1 after the rails are in range. CS must be low ≥ tINIT2 before RESET_n goes high.
3. Raise RESET_n. Around the same moment CK_t/CK_c must start toggling or at least sit at valid complementary levels.
4. Keep CS low ≥ tINIT3 after RESET_n high. The die runs its first ZQ calibration by itself during this time (finished before CK must be stable).
5. CK must be toggling and stable for ≥ tINIT4 before CS is first driven high. The first CS pulse is the power-down-exit style pulse (figure p.39 shows tCSH/tCSL/tCACSH/tCSCAL labels and a NOP there; values in section 4.5). CK period must be within tCKb.
6. Wait ≥ tINIT5, then MRW/MRR are legal. For a **single-rail VDD2** board, write MR13 OP[7]=1 here, before any CBT (H p.39 note 3). If DVFSC is never used: VDD2L must be fed with the VDD2H voltage and MR13 OP[7]=1, MR19 OP[1:0]=00 must be kept at all times (H p.387).
7. Issue **MPC ZQCal Latch** to every die (required once after power-up/reset regardless of ZQUF), then wait tZQLAT with DES only if CA ODT is on; no DQ activity during tZQLAT. No ZQCal Start is needed: default mode is background calibration.
8. Command bus training (CBT) for the target FSP (section 4.9).
9. WCK2CK leveling (MR18 OP[6]) (section 4.10).
10. DQ training: Read DQ Calibration, Write/Read FIFO, VREF(DQ) by MRW (section 4.11).
11. Write any remaining MRs, then normal operation.

Steps 8-10 are described as optional / at the system architect's discretion, but operation faster than tCKb is not guaranteed without them (H p.40).

Reset with power kept on: RESET_n low ≥ tPW_RESET, CS low ≥ 10 ns before release, then repeat from step 3 (H p.41).

### 1.3 State after power-up or reset (H Table 16 p.37)

| Item | Field | Default |
|---|---|---|
| Frequency set point | MR16 OP[3:0] | 0000: FSP-OP = FSP-WR = 0 |
| WL set | MR3 OP[5] | 0 = Set A |
| WL | MR1 OP[7:4] | 0000 → WL = 4 (the 2:1 code) |
| RL / nRBTP | MR2 OP[3:0] | 0000 → RL = 6, nRBTP = 0 |
| nWR | MR2 OP[7:4] | 0000 → nWR = 5 |
| DBI | MR3 OP[7:6] | 00 = off |
| CA ODT / DQ ODT | MR11 OP[6:4] / OP[2:0] | 000 / 000 = off |
| VREF(CA) | MR12 OP[6:0] | 1010000 = 50.0 % VDDQ |
| VREF(DQ) | MR14, MR15 OP[6:0] | 1010000 = 50.0 % VDDQ |
| VDD2 rail mode | MR13 OP[7] | 0 = dual rail |
| CKR | MR18 OP[7] | 1 = **2:1** |
| ZQ mode | MR28 OP[5] | 0 = background |

Other per-register defaults are in section 2. Receivers power up configured for low-speed, unterminated operation.

### 1.4 Boot clock limits

- Slowest legal CK anywhere: tCK(avg) max = 200 ns → **5 MHz** (H Table 418-421 p.541-542). Lowest latency row: data rate > 40 Mbps, CK > 5 MHz (4:1) or > 10 MHz (2:1).
- Guaranteed boot clock: tCKb ≥ 18 ns → ≤ 55.6 MHz.
- LPDDR5 has no DLL and no DLL-off mode; low frequency just selects the lowest latency rows.

### 1.5 Which MRs must be set before normal operation

The spec does not give one ordered list. What it does state:

- All writable MRs "shall be set to specified data" for guaranteed operation; RFU bits written as 0; RFU registers not written (H p.138 notes).
- MR13 OP[7] (VDD2 mode) before CBT.
- For a new operating point: select FSP-WR in MR16, write all per-FSP registers (list in section 2.3), then switch FSP-OP together with VRCG=1 (section 4.4). CKR must be 2:1 while in WCK2CK leveling.
- DVFSC (MR19 OP[1:0]) may only change through an FSP switch, never by rewriting the active set point (H p.387).
- A workable order, derived from the above (my arrangement, not a quoted list): MR13 → MR16 (FSP-WR, VRCG) → MR18 (CKR, WCK FM/ODT) → MR1 → MR2 → MR3 → MR10 → MR11 → MR17 → MR19/20/22 → MR12/14/15 → MR41/25/28/37/40 as needed → FSP-OP switch.

---

## 2. Mode registers

H p.136-187. Access column: R, W, R/W as in H Table 55 (p.136-138). MR1, 3, 11, 16, 17, 37, 40 are readable although mostly configuration. **FSP** = field has three copies selected by MR16 (H Table 225 p.316).

RZQ = 240 Ω, so RZQ/1..6 = 240, 120, 80, 60, 48, 40 Ω.

### 2.1 Read-only identification / status

| MR | Bits | Meaning | Page |
|---|---|---|---|
| MR0 | OP[0] | 1 = separate DQ/RDQS NT-ODT timing supported | p.139 |
| | OP[1] | latency mode: 0 = x16 latencies, 1 = **byte-mode latencies** (expected 1 on H) | |
| | OP[2] | enhanced WCK always-on supported | |
| | OP[3] | optimized refresh supported | |
| | OP[4] | DMI behaviour mode 2 selectable (via MR13 OP[4]) | |
| | OP[5] | unified NT-ODT behaviour | |
| MR4 | OP[4:0] | refresh multiplier: 00001=8x, 00010=6x, 00011=4x, 00100=3.3x, 00101=2.5x, 00110=2x, 00111=1.7x, 01000=1.3x, **01001=1x**, 01010=0.7x, 01011=0.5x, 01100=0.25x, 01101=0.25x+derating, 01110=0.125x, 01111=0.125x+derating; 00000 / 11111 = below / above limits | p.147 |
| | OP[5] | ZQUF: new ZQ code waiting for a Latch (0 after init) | |
| | OP[6] | ZQ master die | |
| | OP[7] | TUF: OP[4:0] changed since last read (reads 1 first time; cleared by reading) | |
| MR5 | OP[7:0] | manufacturer ID. H only refers to JEP166 (value not printed) | p.149 |
| MR6 / MR7 | OP[7:0] | revision ID-1 / ID-2 (vendor specific; 00h = A, 01h = B) | p.149 |
| MR8 | OP[1:0] | type: 00 is the only code defined (S16 and S32 SDRAM, that is every bank mode); others reserved | p.150 |
| | OP[5:2] | density per die: 0000=2Gb, 0001=3Gb, 0010=4Gb, 0011=6Gb, **0100=8Gb**, 0101=12Gb, 0110=16Gb, 0111=24Gb, 1000=32Gb | |
| | OP[7:6] | IO width: 00 = x16, **01 = x8** | |
| MR27 | OP[0], OP[5:1], OP[7:6] | RFM required, RAAIMT (n×8), RAAMULT (2x/4x/6x/8x) | p.170 |
| MR29 | OP[7:0] | PPR resource per bank | p.172 |
| MR35/36 | | WCK2DQI oscillator count LSB/MSB | p.177 |
| MR38/39 | | WCK2DQO oscillator count LSB/MSB | p.179 |
| MR47-54 | | serial ID bytes | p.186-187 |

Expected MR8: H die = `01 0100 00`b = **50h**.

MRR data format: BL16 burst; the 8 OP bits appear on the first 8 UI of DQ[7:0] (lower-byte die) or DQ[15:8] (upper-byte die); a x16 die answers on DQ[7:0] (H p.309-310).

### 2.2 Writable registers

| MR | Acc | Bits | Field | Encoding (default marked *) | FSP | Page |
|---|---|---|---|---|---|---|
| MR1 | R/W | OP[3] | CK mode | 0* differential, 1 single-ended | yes | p.140 |
| | | OP[7:4] | WL | code table section 3.2 (0000*) | yes | |
| | | OP[2:0] | – | RFU in this spec revision | | |
| MR2 | W | OP[3:0] | RL + nRBTP | code table section 3.1 (0000*) | yes | p.142 |
| | | OP[7:4] | nWR | code table section 3.3 (0000*) | yes | p.145 |
| MR3 | R/W | OP[2:0] | PDDS (pull-down drive) | 001 RZQ/1 … 101 RZQ/5, **110* RZQ/6**; 000, 111 reserved | yes | p.146 |
| | | OP[4:3] | BK/BG ORG | 00 BG mode, 01 8B, **10* 16B**, 11 reserved | yes | |
| | | OP[5] | WLS | 0* Set A, 1 Set B | yes | |
| | | OP[6] | DBI-RD | 0* off, 1 on | yes | |
| | | OP[7] | DBI-WR | 0* off, 1 on | yes | |
| MR10 | W | OP[0] | RDQS postamble mode | 0* toggle, 1 static | yes | p.151 |
| | | OP[3:2] | WCK postamble | 00* 2.5 tWCK, 01 4.5, 10 6.5 (read and write; must exceed tRPST) | yes | |
| | | OP[5:4] | RDQS preamble | 00* static 4 tWCK + toggle 0; 01 static 2 + toggle 2; 10 static 0 + toggle 4; 11 static tRDQS_PRE (2-4 tWCK) + toggle 4 (only > 3200 Mbps) | yes | |
| | | OP[7:6] | RDQS postamble | 00* 0.5 tWCK, 01 2.5, 10 4.5 | yes | |
| MR11 | R/W | OP[2:0] | DQ ODT | 000* off, 001 RZQ/1 … 110 RZQ/6 | yes | p.152 |
| | | OP[3] | NT-ODT enable | 0* off | yes | |
| | | OP[6:4] | CA ODT | 000* off, 001 RZQ/1 … 110 RZQ/6 | yes | |
| MR12 | R/W | OP[6:0] | VREF(CA) | % of VDDQ = 10.0 + 0.5 × code; 1010000* = 50 %; max code 127 = 73.5 %. Codes 0-9 test only. Usable level 75 mV … 350 mV | yes | p.153-154 |
| | | OP[7] | VBS | byte-mode: 0 writes the lower-byte die, 1 the upper-byte die. Not sticky; write 0 on x16 | | |
| MR13 | W | OP[1:0] | thermal offset | 00* none, 01 5 °C, 10 10 °C | | p.155 |
| | | OP[2] | VRO | 1 = put VREF on DQ (test) | | |
| | | OP[4] | DMI behaviour mode | 0* mode 1, 1 mode 2 (optional, MR0 OP[4]) | | |
| | | OP[5] | DMD | 0* data mask enabled, 1 disabled (masked write illegal) | | |
| | | OP[6] | CBT mode | 0* mode 1, 1 mode 2 | | |
| | | OP[7] | Dual VDD2 | 0* dual rail, 1 single 1.05 V rail | | |
| MR14 | R/W | OP[6:0] | VREF(DQ[7:0]) | same scale as MR12, 1010000*. Max level 350 mV for WCK ≤ 1600 MHz, 225 mV above | yes | p.156-157 |
| | | OP[7] | VDLC | x16 only: 1 = upper byte uses MR14 too. Ignored by byte-mode dies | | |
| MR15 | R/W | OP[6:0] | VREF(DQ[15:8]) | same scale, 1010000* | yes | p.158-159 |
| MR16 | R/W | OP[1:0] | FSP-WR | 00* FSP0, 01 FSP1, 10 FSP2 | | p.160 |
| | | OP[3:2] | FSP-OP | 00* FSP0, 01 FSP1, 10 FSP2 | | |
| | | OP[5:4] | CBT | 00* normal, 01 CBT using FSP0, 10 FSP1, 11 FSP2 | | |
| | | OP[6] | VRCG | 0* normal, 1 fast-response (high current) | | |
| | | OP[7] | CBT phase | 0* CA sampled on CK rising edge is echoed, 1 falling edge | | |
| MR17 | R/W | OP[2:0] | SoC ODT | 000* off, 001 RZQ/1 … 110 RZQ/6 (tells the DRAM the controller's termination; sets pull-up/VOH calibration target) | yes | p.161 |
| | | OP[3] | ODTD-CK | 0 CK ODT allowed, **1* disabled** | yes | |
| | | OP[4] | ODTD-CS | 0 CS ODT on (RZQ/3), **1* disabled**; only if MR21 OP[3]=1 | yes | |
| | | OP[5] | ODTD-CA | 0 CA ODT allowed, **1* disabled** | yes | |
| | | OP[6] | x8ODTD lower | byte-mode: 1 = lower-byte die never terminates CA/CS/CK | | |
| | | OP[7] | x8ODTD upper | same for the upper-byte die | | |
| MR18 | W | OP[2:0] | WCK ODT | 000* off, 001 RZQ/1 … 110 RZQ/6 | yes | p.162 |
| | | OP[3] | WCK FM | 0* low-frequency mode, 1 high-frequency mode (selects tWCK2DQ _LF/_HF; _LF up to 3200 Mbps) | yes | |
| | | OP[4] | WCK ON | 0* off, 1 WCK always-on mode | yes | |
| | | OP[6] | WCK2CK leveling | 0* off, 1 leveling mode | | |
| | | OP[7] | CKR | 0 = 4:1, **1* = 2:1** (2:1 only up to 3200 Mbps) | yes | |
| MR19 | R/W | OP[1:0] | DVFSC | 00* high speed (VDD2H only), 01 low speed (VDD2L) | yes | p.163 |
| | | OP[3:2] | DVFSQ | 00* VDDQ 0.5 V, 01 VDDQ 0.3 V (forces all ODT off) | yes | |
| | | OP[4] | WCK2DQ OSC FM | 0* LF oscillator, 1 HF oscillator | yes | |
| | | OP[5] | OSC FM support | read-only | | |
| MR20 | W | OP[1:0] | RDQS | 00 off, **01* RDQS_t only**, 10 differential, 11 RDQS_c only | yes | p.164 |
| | | OP[3:2] | WCK mode | 00* differential, 01 single-ended WCK_t, 10 single-ended WCK_c (LF mode only) | yes | |
| | | OP[4] | MRWDL | byte-mode: 1 = lower-byte die ignores certain MRWs | | |
| | | OP[5] | MRWDU | byte-mode: 1 = upper-byte die ignores certain MRWs | | |
| | | OP[6] | RDC DMI mode | 0* DMI pattern from MR33/34, 1 DMI low | | |
| | | OP[7] | RDC DQ mode | 0* MR31/32 bits mean "invert", 1 they mean "drive low" | | |
| MR21 | R/W | OP[0],[1],[2],[3] | support flags (R) | write data copy, read data copy, Write-X, ODTD-CS | | p.165 |
| | | OP[4],[5],[6] | enables (W) | WDCFE, RDCFE, WXFE, all 0* | | |
| | | OP[7] | WXS (R) | | | |
| MR22 | W | OP[5:4] | write link ECC | 00* off, 01 on | yes | p.166 |
| | | OP[7:6] | read link ECC | 00* off, 01 on | yes | |
| MR23 | W | OP[7:0] | PASR segment mask | 0* = refresh segment | | p.166 |
| MR24 | R/W | OP[2:0] / OP[6:4] | DFE quantity lower / upper byte | 000* off, 001 min … 011 max (vendor specific) | yes | p.167 |
| | | OP[7] | DFE supported (R) | | | |
| MR25 | W | OP[4] | CK pair TERM | 0* no rank on this CK pair terminates, 1 one does | | p.168 |
| | | OP[5] | CA inputs TERM | same for CA | | |
| | | OP[6] | PARC | 0* off | | |
| | | OP[7] | optimized refresh | **1* enabled** | | |
| MR26 | R/W | OP[0] | DCM start/stop | 0* stop | | p.169 |
| | | OP[1] | DCM flip | 0* | | |
| | | OP[5:2] | DCM results (R) | lower/upper byte, flip 0/1 | | |
| | | OP[6] / OP[7] | RDQSTFS (R) / RDQSTFE | RD/WR-based WCK-RDQS_t training support / enable | | |
| MR28 | W | OP[0] | ZQ reset | 1 = reset to default codes (self-clearing after tZQRESET) | | p.171 |
| | | OP[1] | ZQ stop | 1 = halt background calibration | | |
| | | OP[3:2] | ZQ interval | 00 32 ms, **01* 64 ms**, 10 128 ms, 11 256 ms | | |
| | | OP[5] | ZQ mode | 0* background, 1 command-based | | |
| MR30 | W | OP[3:0] / OP[7:4] | DCA lower / upper byte | 0000* 0; 0001…0111 = −1…−7 steps; 1001…1111 = +1…+7; 1000 RFU. Byte-mode: each die uses its own nibble | yes | p.173 |
| MR31 / MR32 | W | OP[7:0] | per-bit invert (or low-fix) mask for RDC, lower / upper byte | default **55h**; byte-mode: MR31 only acts on the lower-byte die, MR32 on the upper | | p.174-175 |
| MR33 / MR34 | W | OP[7:0] | RDC pattern A / B | defaults **5Ah / 3Ch** | | p.176 |
| MR37 | R/W | OP[7:0] | WCK2DQI oscillator run time | 0* stop by MPC; 1…63 → n×16 CK; 01xxxxxx 2048; 10xxxxxx 4096; 11xxxxxx 8192 | | p.178 |
| MR40 | R/W | OP[7:0] | WCK2DQO oscillator run time | same coding | | p.180 |
| MR41 | W | OP[4] | PPRE | 0* | | p.181 |
| | | OP[7:5] | NT DQ ODT | 000 off, 001 RZQ/1, 010 RZQ/2, **011* RZQ/3**, … 110 RZQ/6 | yes | |
| MR46 | W | OP[0] | enhanced RDQS training mode | 0* | | p.186 |
| | | OP[1] | RDQS toggle mode | 0* | | |
| | | OP[2] | FIFO RDQS (WCK-RDQS_t/parity) training | 0* | | |

Notes:

- There is **no PU-CAL field** in LPDDR5. Pull-up strength follows VOH calibration against the SoC ODT value in MR17 OP[2:0] (H p.161 note 6, p.564).
- MR9 is a vendor test register: write only 00h.
- Byte-mode addressing of the two dies of a rank (they share CS/CA/CK): MR12 OP[7] (VBS) for VREF(CA); MR14 belongs to the lower-byte die, MR15 to the upper (no VDLC); MR20 OP[5:4] masks MRWs to one die for MR13 OP[1:0], MR25 OP[5:4], MR41 OP[4], MR41 OP[7:5] (H p.314).

### 2.3 Complete per-FSP list (H Table 225 p.316)

MR1 OP[3], OP[7:4]; MR2 all; MR3 all; MR10 OP[0], [3:2], [5:4], [7:6]; MR11 OP[2:0], [3], [6:4]; MR12 OP[6:0]; MR14 OP[6:0]; MR15 OP[6:0]; MR17 OP[5:0]; MR18 OP[2:0], [3], [4], [7]; MR19 OP[1:0], [3:2], [4]; MR20 OP[1:0], [3:2]; MR22 OP[5:4], [7:6]; MR24 OP[2:0], [6:4]; MR30 all; MR41 OP[7:5].

Not per-FSP (single copy): MR13, MR16, MR18 OP[6], MR20 OP[7:4], MR21, MR23, MR25, MR26, MR28, MR31-34, MR37, MR40, MR46.

---

## 3. Latency tables (DVFSC off, link ECC off)

All latencies in nCK. Each row is legal only for lower < rate ≤ upper. WCK frequency = data rate / 2.

Row boundaries (shared by all tables in this section):

| Code | CKR | Data rate (Mbps) | CK (MHz) | WCK (MHz) |
|---|---|---|---|---|
| 0000 | 2:1 | 40 – 533 | 10 – 133 | 20 – 267 |
| 0001 | 2:1 | 533 – 1067 | 133 – 267 | 267 – 533 |
| 0010 | 2:1 | 1067 – 1600 | 267 – 400 | 533 – 800 |
| 0011 | 2:1 | 1600 – 2133 | 400 – 533 | 800 – 1067 |
| 0100 | 2:1 | 2133 – 2750 | 533 – 688 | 1067 – 1375 |
| 0101 | 2:1 | 2750 – 3200 | 688 – 800 | 1375 – 1600 |
| 0000 | 4:1 | 40 – 533 | 5 – 67 | 20 – 267 |
| 0001 | 4:1 | 533 – 1067 | 67 – 133 | 267 – 533 |
| 0010 | 4:1 | 1067 – 1600 | 133 – 200 | 533 – 800 |
| 0011 | 4:1 | 1600 – 2133 | 200 – 267 | 800 – 1067 |
| 0100 | 4:1 | 2133 – 2750 | 267 – 344 | 1067 – 1375 |
| 0101 | 4:1 | 2750 – 3200 | 344 – 400 | 1375 – 1600 |
| 0110 | 4:1 | 3200 – 3733 | 400 – 467 | 1600 – 1867 |
| 0111 | 4:1 | 3733 – 4267 | 467 – 533 | 1867 – 2134 |
| 1000 | 4:1 | 4267 – 4800 | 533 – 600 | 2134 – 2400 |
| 1001 | 4:1 | 4800 – 5500 | 600 – 688 | 2400 – 2750 |
| 1010 | 4:1 | 5500 – 6000 | 688 – 750 | 2750 – 3000 |
| 1011 | 4:1 | 6000 – 6400 | 750 – 800 | 3000 – 3200 |

The same 4-bit code is used in MR2 OP[3:0] (RL), MR1 OP[7:4] (WL) and MR2 OP[7:4] (nWR). CKR itself comes from MR18 OP[7].

### 3.1 Read latency, nRBTP, read WCK sync (H Table 195 p.246, Table 182 p.197, MR2 p.142)

RL set selection: Set 0 = x16 with read DBI and read data copy off; Set 1 = one of {byte mode, read DBI or read data copy}; Set 2 = both. So **H (byte mode) uses Set 1 with DBI off, Set 2 with read DBI on.**

tWCKENL_RD = RL + 1 − (tWCKPRE_Static + tWCKPRE_Toggle_RD), so it also has three variants.

| Code | CKR | RL S0 | RL S1 | RL S2 | nRBTP | tWCKENL_RD S0 / S1 / S2 | tWCKPRE_Static | tWCKPRE_Toggle_RD |
|---|---|---|---|---|---|---|---|---|
| 0000 | 2:1 | 6 | 6 | 6 | 0 | 0 / 0 / 0 | 1 | 6 |
| 0001 | 2:1 | 8 | 8 | 8 | 0 | 0 / 0 / 0 | 2 | 7 |
| 0010 | 2:1 | 10 | 10 | 12 | 0 | 1 / 1 / 3 | 2 | 8 |
| 0011 | 2:1 | 12 | 14 | 14 | 0 | 2 / 4 / 4 | 3 | 8 |
| 0100 | 2:1 | 16 | 16 | 18 | 2 | 3 / 3 / 5 | 4 | 10 |
| 0101 | 2:1 | 18 | 20 | 20 | 2 | 5 / 7 / 7 | 4 | 10 |
| 0000 | 4:1 | 3 | 3 | 3 | 0 | 0 / 0 / 0 | 1 | 3 |
| 0001 | 4:1 | 4 | 4 | 4 | 0 | 0 / 0 / 0 | 1 | 4 |
| 0010 | 4:1 | 5 | 5 | 6 | 0 | 1 / 1 / 2 | 1 | 4 |
| 0011 | 4:1 | 6 | 7 | 7 | 0 | 1 / 2 / 2 | 2 | 4 |
| 0100 | 4:1 | 8 | 8 | 9 | 1 | 2 / 2 / 3 | 2 | 5 |
| 0101 | 4:1 | 9 | 10 | 10 | 1 | 3 / 4 / 4 | 2 | 5 |
| 0110 | 4:1 | 10 | 11 | 12 | 2 | 3 / 4 / 5 | 3 | 5 |
| 0111 | 4:1 | 12 | 13 | 14 | 2 | 4 / 5 / 6 | 3 | 6 |
| 1000 | 4:1 | 13 | 14 | 15 | 3 | 5 / 6 / 7 | 3 | 6 |
| 1001 | 4:1 | 15 | 16 | 17 | 4 | 6 / 7 / 8 | 4 | 6 |
| 1010 | 4:1 | 16 | 17 | 19 | 4 | 6 / 7 / 9 | 4 | 7 |
| 1011 | 4:1 | 17 | 18 | 20 | 4 | 7 / 8 / 10 | 4 | 7 |

### 3.2 Write latency and write WCK sync (H Table 198 p.248, Table 181 p.195)

WL is the same for x8 and x16 and independent of DBI/ECC. Set A/B by MR3 OP[5]. tWCKENL_WR = WL + 1 − (Static + Toggle_WR).

| Code | CKR | WL A | WL B | tWCKENL_WR A | tWCKENL_WR B | tWCKPRE_Static | tWCKPRE_Toggle_WR |
|---|---|---|---|---|---|---|---|
| 0000 | 2:1 | 4 | 4 | 1 | 1 | 1 | 3 |
| 0001 | 2:1 | 4 | 6 | 0 | 2 | 2 | 3 |
| 0010 | 2:1 | 6 | 8 | 1 | 3 | 2 | 4 |
| 0011 | 2:1 | 8 | 10 | 2 | 4 | 3 | 4 |
| 0100 | 2:1 | 8 | 14 | 1 | 7 | 4 | 4 |
| 0101 | 2:1 | 10 | 16 | 3 | 9 | 4 | 4 |
| 0000 | 4:1 | 2 | 2 | 0 | 0 | 1 | 2 |
| 0001 | 4:1 | 2 | 3 | 0 | 1 | 1 | 2 |
| 0010 | 4:1 | 3 | 4 | 1 | 2 | 1 | 2 |
| 0011 | 4:1 | 4 | 5 | 1 | 2 | 2 | 2 |
| 0100 | 4:1 | 4 | 7 | 1 | 4 | 2 | 2 |
| 0101 | 4:1 | 5 | 8 | 2 | 5 | 2 | 2 |
| 0110 | 4:1 | 6 | 9 | 2 | 5 | 3 | 2 |
| 0111 | 4:1 | 6 | 11 | 2 | 7 | 3 | 2 |
| 1000 | 4:1 | 7 | 12 | 3 | 8 | 3 | 2 |
| 1001 | 4:1 | 8 | 14 | 3 | 9 | 4 | 2 |
| 1010 | 4:1 | 9 | 15 | 4 | 10 | 4 | 2 |
| 1011 | 4:1 | 9 | 16 | 4 | 11 | 4 | 2 |

### 3.3 nWR and fast sync (H Table 200 p.250 = Table 62 p.145; Table 185 p.200)

tWCKPRE_Static is the same value as in 3.1/3.2. For CAS(WS_FS) the toggle time is not a fixed number; it lasts until the following read/write. Max(tWCKENL_FS + tWCKPRE_Static) = 6 nCK is used as the minimum distance CAS(WS_FS) → CAS(WS_OFF) (H p.464).

| Code | CKR | nWR x16 | nWR **x8** | tWCKENL_FS |
|---|---|---|---|---|
| 0000 | 2:1 | 5 | 5 | 0 |
| 0001 | 2:1 | 10 | 10 | 0 |
| 0010 | 2:1 | 14 | 15 | 1 |
| 0011 | 2:1 | 19 | 20 | 1 |
| 0100 | 2:1 | 24 | 25 | 1 |
| 0101 | 2:1 | 28 | 29 | 2 |
| 0000 | 4:1 | 3 | 3 | 0 |
| 0001 | 4:1 | 5 | 5 | 0 |
| 0010 | 4:1 | 7 | 8 | 1 |
| 0011 | 4:1 | 10 | 10 | 1 |
| 0100 | 4:1 | 12 | 13 | 1 |
| 0101 | 4:1 | 14 | 15 | 1 |
| 0110 | 4:1 | 16 | 17 | 1 |
| 0111 | 4:1 | 19 | 20 | 1 |
| 1000 | 4:1 | 21 | 22 | 2 |
| 1001 | 4:1 | 24 | 25 | 2 |
| 1010 | 4:1 | 26 | 28 | 2 |
| 1011 | 4:1 | 28 | 29 | 2 |

### 3.4 DQ ODT latency for writes (H Table 233 p.326; Table 234 p.327)

ODTLoff = WL + BL/n_min + RU(tWCK2DQI(max)/tCK), tabulated as WL + k:

| Data rate ≤ (Mbps) | CKR | ODTLon | ODTLoff 16B BL16 | 16B BL32 | 8B BL32 | BG BL16 | BG BL32 |
|---|---|---|---|---|---|---|---|
| 533 | 2:1 | WL − 1 | WL + 5 | WL + 9 | WL + 9 | – | – |
| 1067, 1600 | 2:1 | WL − 2 | WL + 5 | WL + 9 | WL + 9 | – | – |
| 2133, 2750 | 2:1 | WL − 3 | WL + 5 | WL + 9 | WL + 9 | – | – |
| 3200 | 2:1 | WL − 4 | WL + 5 | WL + 9 | WL + 9 | – | – |
| 533, 1067, 1600 | 4:1 | WL − 1 | WL + 3 | WL + 5 | WL + 5 | – | – |
| 2133, 2750, 3200 | 4:1 | WL − 2 | WL + 3 | WL + 5 | WL + 5 | – | – |
| 3733 | 4:1 | WL − 2 | – | – | WL + 5 | WL + 3 | WL + 7 |
| 4267 … 6400 | 4:1 | WL − 3 | – | – | WL + 5 | WL + 3 | WL + 7 |

tODTon and tODToff: 1.5 ns min, 3.5 ns max, all frequencies. CA ODT value update after MRW: tODTUP ≤ 250 ns (p.324). NT-ODT tables are on p.339-346 (not extracted).

### 3.5 Effective burst length BL/n = tCCD(min) (H Table 305 p.438)

LPDDR5 has no tCCD_S/tCCD_L symbols; column-to-column spacing is BL/n.

| CKR | Bank mode | WCK | Burst | BL/n (tCCD) | BL/n_min | BL/n_max |
|---|---|---|---|---|---|---|
| 2:1 | 16B | ≤ 1600 MHz | BL16 / BL32 | 4 / 8 | 4 / 8 | 4 / 8 |
| 2:1 | 8B | ≤ 1600 MHz | BL32 | 8 | 8 | 8 |
| 2:1 | 8B | ≤ 1600 MHz | MRR, WFF, RFF, RDC (BL16) | 8 | 8 | 8 |
| 4:1 | 16B | ≤ 1600 MHz | BL16 / BL32 | 2 / 4 | 2 / 4 | 2 / 4 |
| 4:1 | BG | > 1600 MHz | BL16, same BG | 4 | 2 | 4 |
| 4:1 | BG | > 1600 MHz | BL16, other BG | 2 | 2 | 4 |
| 4:1 | BG | > 1600 MHz | BL32, same BG | 8 | 6 | 8 |
| 4:1 | BG | > 1600 MHz | BL32, other BG | 2 | 6 | 8 |
| 4:1 | 8B | any | BL32 | 4 | 4 | 4 |
| 4:1 | 8B | any | MRR, WFF, RFF, RDC (BL16) | 4 | 4 | 4 |

tCCDMW (masked write to the same bank, H Table 201 p.252): 2:1 16B or 8B: 16 tCK; 4:1 16B: 8 tCK; 4:1 BG: 16 tCK; 4:1 8B: 16 tCK.

---

## 4. AC timing

"max(a, n nCK)" means both conditions must hold.

### 4.1 Core timing, DVFSC off, write link ECC off (H Tables 358-363 p.488-489)

Values are the same at every CK frequency. The x16 column is H Tables 358-360 (p.488), the x8 column H Tables 361-363 (p.489).

| Symbol | x16 | **x8 (H)** | Bank-mode dependence |
|---|---|---|---|
| tRCD min | max(18 ns, 2 nCK) | same | |
| tRPab min | max(21 ns, 2 nCK) | same | |
| tRPpb min | max(18 ns, 2 nCK) | same | |
| tRAS min | max(42 ns, 3 nCK) | same | |
| tRAS max | min(9 × tREFI × refresh multiplier, 70.2 µs) | same | |
| tRC min | tRAS + tRPab (after PREab) or tRAS + tRPpb (after PREpb) | same | |
| tWR min | max(34 ns, 3 nCK) | **max(36 ns, 3 nCK)** | |
| tRRD min | max(5 ns, 2 nCK) | same | 8B mode: max(10 ns, 2 nCK) |
| tFAW min | 20 ns | same | 8B mode: 40 ns |
| tRBTP min | 2:1: max(7.5 ns, 4 nCK) − 4 nCK; 4:1: max(7.5 ns, 2 nCK) − 2 nCK | same | measured from read burst end (BL/n_min after RD) |
| tWTR_S min (BG, other bank group) | max(6.25 ns, 4 nCK) | **max(8.25 ns, 4 nCK)** | BG mode only |
| tWTR_L min (BG, same bank group) | max(12 ns, 4 nCK) | **max(14 ns, 4 nCK)** | BG mode only |
| tWTR min (16B and 8B) | max(12 ns, 4 nCK) | **max(14 ns, 4 nCK)** | |
| tPPD min | 2 nCK | same | |

With DVFSC on (≤ 1600 Mbps, 16B/8B only; H Tables 370-373 p.492): tRCD max(19 ns, 2 nCK); tWR 41 ns (x16) / 43 ns (x8); tWTR 19 ns / 21 ns; tRBTP uses 8.5 ns; the rest unchanged.

Temperature derating values (MR4 = 01101 / 01111): all TBD in H (p.493).

Command-to-command formulas, same bank, DQ ODT off (H Table 306 p.440; other cases p.441-455):

- ACT → RD/WR/MWR: RU(tRCD/tCK). ACT → PRE: RU(tRAS/tCK).
- RD → PRE: BL/n_min + RU(tRBTP/tCK).
- WR → RD: WL + BL/n_max + RU(tWTR/tCK). WR → PRE: WL + BL/n_min + 1 + RU(tWR/tCK).
- RD → WR: RL + BL/n_max + RU(tWCK2DQO(max)/tCK) − WL, plus the tRTW tables (p.456-463) when ODT is on.
- PRE → ACT: RU(tRP/tCK). PRE → PRE: tPPD.
- ACT-1 → ACT-2: consecutive or up to 8 nCK apart; only CAS/RD/WR/MWR/PRE (other bank) in between (p.190 note 4).

### 4.2 Refresh (H Tables 210/211 p.271)

| Symbol | **8 Gb die (the dies of H)** | 16 Gb die | Note |
|---|---|---|---|
| tREFW | 32 ms | 32 ms | at 1x |
| REF commands per tREFW | 8192 | 8192 | |
| tREFI (REFab average) | 3.906 µs | 3.906 µs | × MR4 multiplier |
| tREFIpb | 488 ns | 488 ns | |
| tRFCab | **210 ns** | **280 ns** | |
| tRFCpb | **120 ns** | **140 ns** | |
| tpbR2pbR | 90 ns | 90 ns | |
| tpbR2act | 7.5 ns (BG/16B), 10 ns (8B) | same | |

Refresh multipliers: MR4 OP[4:0] (section 2.1). Up to 8 REFab may be postponed and up to 8 pulled in at 1x and hotter (fewer at colder multipliers: 8x:1, 6x:1, 4x:2, 3.3x:2, 2.5x:3, 2x:4, 1.7x:5, 1.3x:6); max gap between two REFab is 9 × tREFIe at 1x (H Table 209 p.269). One extra REF is required between SRX and the next SRE.

### 4.3 Self refresh (H Table 213 p.278)

| Symbol | Value |
|---|---|
| tSR min (SRE → SRX) | max(15 ns, 2 nCK) |
| tXSR min (SRX → valid command) | tRFCab + max(7.5 ns, 2 nCK) → 217.5 ns (8 Gb), 287.5 ns (16 Gb) at high CK |
| tESPD min (SRE → PDE) | 2 nCK |

MRR, MRW, WFF, RFF, RDC, MPC are allowed during tXSR (1 nCK after SRX).

### 4.4 Mode register access, FSP, VREF, VRCG

| Symbol | Value | Page |
|---|---|---|
| tMRR min | 4 nCK (4:1), 8 nCK (2:1); DES only | p.313 |
| tMRW min | max(10 ns, 5 nCK) | p.313 |
| tMRD min | max(14 ns, 5 nCK) | p.313 |
| tMRRI min | tRCD + 2 nCK (extra wait after tXP before MRR) | p.313 |
| tVRCG_ENABLE | 150 ns (DES only) | p.370 |
| tVRCG_DISABLE | 100 ns (DES only) | p.370 |
| tFC_Short / _Middle / _Long min | 200 ns + 0.5 tCK / 200 ns + 0.5 tCK / 250 ns + 0.5 tCK | p.318 |
| tCKFSPE min | max(7.5 ns, 4 nCK) clock kept valid after the FSP MRW | p.318 |
| tCKFSPX min | max(7.5 ns, 4 nCK) clock valid before first command | p.318 |
| tVREFCA_Short / _Long | 200 ns + 0.5 tCK / 250 ns + 0.5 tCK (VRCG on) | p.372 |
| tVREFCA_Weak | 1 ms (VRCG off) | p.372 |
| tVREFDQ_Short / _Long / _Weak | 200 ns + 0.5 tCK / 250 ns + 0.5 tCK / 1 ms | p.374 |
| tODTUP max | 250 ns | p.324 |

tFC class depends on the VREF(CA) code distance between the two set points: 1 step = Short, 2-32 steps = Middle, more than 32 = Long. tCK in these formulas is the period when the MRW was issued. "Short" VREF = one code step; "Long" = two or more steps up to full range.

FSP switch procedure (H p.317): one MRW to MR16 changing FSP-OP **and setting VRCG=1 in the same write**; DES while CK stays valid for tCKFSPE; change CK frequency (CS low); CK valid tCKFSPX before the next command and tFC elapsed; later MRW VRCG=0 and wait tVRCG_DISABLE.

Clock stop / frequency change rules (H p.369-370): CS low, banks idle (or in tRFC), CK_t low / CK_c high while stopped, refresh still owed; several associated counts are TBD.

Single-ended CK/WCK/RDQS (H p.428-433): only ≤ 1600 Mbps and with every ODT off. CK mode may only change through an FSP switch, with tCKFSPE_SE = tCKFSPX_SE = max(15 ns, 8 nCK) and tMRW_PST = 2 nCK extra clocks after the MRW. If any FSP copy has MR1 OP[3]=1, a VRCG-enable MRW also needs tMRW_PST.

### 4.5 Power-down and CS pulse (H Table 216 p.299)

There is no CKE pin. PDE is a command; exit is a CS high pulse.

| Symbol | Value |
|---|---|
| tCMDPD min (command → PDE) | 3 nCK |
| tCSPD min (PDE → CS high) | 10 ns + 1 tCK |
| tCSLCK min (clock valid after PDE) | max(5 ns, 3 nCK) |
| tCKCSH min (clock valid before CS high) | 2 nCK |
| tCSH min (CS high pulse at exit) | 3 ns |
| tCSL min (CS low after the pulse) | 4 ns |
| tCACSH min (CA low before CS high) | 1.75 ns |
| tCSCAL min (CA low at exit) | 1.75 ns |
| tXP min (exit → command) | max(7 ns, 3 nCK) here; the CBT tables write tXP = max(7.5 ns, 3 nCK) |
| tMRWPD min | max(14 ns, 6 nCK) (longer after VREF/VRCG writes: 200 ns/250 ns/1 ms, 150 ns/100 ns, p.301) |
| tZQPD min | 3 nCK |
| tOSCPD min | max(40 ns, 8 nCK) |
| RD/RFF/RDC/MRR → PDE | RL + RU(tWCK2DQO(max)/tCK) + BL/n_max + RU(tWCKPST/tCK) (NT-ODT off) |

WCK2CK sync is lost in power-down; a CAS sync is needed again after exit.

### 4.6 ZQ calibration (H Table 22 p.50; p.42-51)

| Symbol | Value |
|---|---|
| tZQCAL4 / tZQCAL8 / tZQCAL16 min | 1.5 µs / 3 µs / 6 µs for ≤ 4 / ≤ 8 / ≤ 16 dies on one ZQ resistor (ZQCal Start → Latch, command-based mode; also wait after clearing ZQ Stop) |
| tZQLAT min | max(30 ns, 4 nCK) |
| tZQRESET min | max(50 ns, 3 nCK) |
| tZQSTOP max | 30 ns |
| tZQINT max | 32 / 64 / 128 / 256 ms (MR28 OP[3:2]) |

- Background mode (default): the DRAM recalibrates itself; the controller polls MR4 OP[5] (or just periodically) and sends ZQCal Latch. ZQCal Start is ignored.
- Command-based mode (MR28 OP[5]=1): ZQCal Start to the ZQ master die (MR4 OP[6]), wait tZQCALx, then ZQCal Latch to every die.
- ZQ needs VDDQ at 0.5 V nominal (not during DVFSQ). ZQ reset gives ±30 % default impedance and clears ZQ Stop and ZQUF.
- No DQ traffic during tZQLAT; CA must be DES during tZQLAT if CA ODT is on.

### 4.7 WCK / DQ timing (H Table 425 p.547)

| Symbol | Value |
|---|---|
| tWCK2DQI_LF (write, ≤ 3200 Mbps) | 300 ps min / **TBD** max |
| tWCK2DQI_HF (> 3200 Mbps) | 300 / 700 ps |
| tWCK2DQO_LF (read; the tDQSCK equivalent) | 650 / 1900 ps |
| tWCK2DQO_HF | 650 / 1600 ps |
| drift, write LF / HF | 0.7 / 0.6 ps/°C; 50 / 25 ps per 50 mV |
| drift, read LF / HF | 1.8 / 1.5 ps/°C; 5.0 / 3.0 ps/mV |
| tWCK2CK (after leveling) | ±0.5 tWCK (4:1), ±0.25 tWCK (2:1), ps limits TBD |
| tDQSQ max / tQH min (≥ 3200 Mbps) | 0.26 UI / 0.76 UI; below 3200: tbd (p.552) |
| tRPRE, tRPST, tLZ, tHZ | **TBD** in H Table 192 (p.239); lengths are programmed in MR10 |
| tWCKPST | MR10 OP[3:2]: 2.5 / 4.5 / 6.5 tWCK |
| write preamble/postamble section | "TBD" (H p.242) |

LF/HF selection is MR18 OP[3]. tWCK2DQ is per byte.

WCK2CK sync rules (H p.193-200): CAS with WS_WR or WS_RD must be immediately followed by the WR/MWR/WFF or RD/RDC/RFF/MRR command; CAS(WS_FS) stands alone and may go to several ranks at once. The controller drives WCK_t low / WCK_c high from tWCKENL after the CAS, holds it static for tWCKPRE_Static, then toggles (first cycle at half rate) for tWCKPRE_Toggle; data starts at WL or RL (+ tWCK2DQ). WCK must keep toggling to the end of the burst plus tWCKPST. Sync is lost when WCK is stopped; sync-off timing tables are on p.202-206, CAS constraints on p.464-477.

### 4.8 Interval oscillator (H Table 274 p.386)

tOSCODQI = tOSCODQO = tOSCINT = max(40 ns, 8 nCK) (stop → MRR of the count, stop → next start). Counter is 16 bit; overflow at 2^16 means discard. DCM measurement time tDCMM ≥ 2 µs (p.99).

### 4.9 Command bus training (H p.58-87; Table 26 p.66 mode 1, Table 29 p.82 mode 2)

| Symbol | Value |
|---|---|
| tCBTWCKPRE_static min | max(20 ns, 2 nCK): WCK static (t low, c high) after the entry MRW before toggling |
| tWCK2DQ7H min | max(5 ns, 12 nWCK): WCK toggling before DQ7 rises |
| tDQ7HWCK min | max(5 ns, 12 nWCK): WCK toggling after DQ7 rises |
| tDQ7HCK min | max(5 ns, 3 nCK): CK valid after DQ7 high |
| tDQ7FSP max | 20 ns: CA ODT switches to the trained FSP |
| tCAENT min | 250 ns: DQ7 high → first CA pattern (mode 1) |
| tDQ72DQ min | 250 ns: DQ7 high → DQ[6:0] VREF input valid (mode 2) |
| tCKPRECS min | 2 tCK + tXP: clock valid before CS high |
| tCKPSTCS min | max(7.5 ns, 3 nCK): clock valid after CS high |
| tADR max | 20 ns: CA sample → DQ output |
| tCACD min | RU(tADR/tCK) between CA patterns |
| tVREFCA_long / _short max | 250 ns / 200 ns (mode 2, VREF set through DQ) |
| tDStrain, tDHtrain min | max(5 ns, 12 nWCK) (mode 2 DQ[6:0] setup/hold to DMI0 strobe) |
| tCA2DMIL min | 30 ns (mode 2) |
| tCBTRTW min | max(20 ns, 12 nWCK) (mode 2, DMI low → DQ input) |
| tDQ7LCK min | max(5 ns, 3 nCK): clock valid before DQ7 falls |
| tDQ7LWCK min | max(5 ns, 12 nWCK) |
| tMRZ min | 1.5 ns: DQ7 low → DQ drivers off |
| tXCBT min | max(5 nCK, 250 ns): exit → next command |
| tCBTWCKODTFIX, tCBTODTOFF, tCBTNTODTOFF max | 20 ns each |

Procedure, mode 1 (MR13 OP[6]=0):

1. From a working set point X: set FSP-WR = Y, write all per-FSP MRs for the target frequency. MR20 OP[3:2] must be 00 (differential WCK) in both set points.
2. Drive WCK static, DQ7 low; MRW MR16 OP[5:4] = CBT with FSP Y. During CBT the DRAM forces WCK ODT to 40 Ω and DQ/NT ODT off.
3. After tCBTWCKPRE_static start WCK; after tWCK2DQ7H raise DQ7. The DRAM switches to set point Y. WCK may stop after tDQ7HWCK; WCK need not be aligned to CK.
4. Change CK to the target frequency. After tCAENT, send patterns: each CS high pulse samples CA[6:0], which is echoed asynchronously on DQ[6:0] (CA6→DQ6 … CA0→DQ0) within tADR. MR16 OP[7] chooses the rising- or falling-edge sample. In byte mode each die answers on its own byte.
5. Return CK to the old frequency, lower DQ7 (DRAM returns to set point X, trained values are not kept), wait tDQ7LWCK + tVREFCA_Long (mode 1 text) or + tXCBT (mode 2 text), MRW MR16 OP[5:4]=00, wait tMRD.
6. Write the chosen VREF(CA) to MR12 of set point Y, then do the FSP switch.

Mode 2 (MR13 OP[6]=1) additionally lets the controller change VREF(CA) without leaving CBT: DQ[6:0] carry the MR12 code, strobed by DMI0 rising; DMI0 low turns the DQ echo off. Only DES and the exit MRW are legal inside CBT. In mode 1 VREF(CA) is changed by leaving CBT and writing MR12. Multi-rank: train the terminating rank first; WCK ODT and NT-ODT off on all ranks during CBT (p.61).

### 4.10 WCK2CK leveling (H p.89-93, Table 30 p.93)

| Symbol | Value |
|---|---|
| tWLWCKON min | 2 tCK: WCK driven (t low, c high) before the entry MRW |
| tWLMRD min | max(14 ns, 5 tCK): entry MRW → first WCK edge |
| tWCKTGGL | exactly 7.5 tWCK per measurement |
| tWLO | 0 … max(2 tCK, 20 ns): result valid on DQ |
| tWCK_INT min | max(25 ns, 2.5 tWCK) between WCK bursts |
| tWLWCKOFF min | max(14 ns, 5 tCK): exit MRW → WCK may stop |
| tWLDQOFF max | max(14 ns, 5 tCK): DQ released after exit |
| search range | ±0.5 tWCK |

Procedure: CKR must be **2:1** in the mode (WCK runs at 2 × CK regardless of the target ratio). Drive WCK static; MRW MR18 OP[6]=1; wait tWLMRD; send exactly 7.5 WCK cycles; after tWLO read all DQ of the byte: 0 = WCK early relative to CK, 1 = WCK late; move the WCK delay only while WCK is static low/high; repeat until the 0→1 edge is found; MRW MR18 OP[6]=0. Only DES and the exit MRW are allowed. NT-ODT is forced off in the mode. Do this before write training.

### 4.11 DQ training commands (H p.100-130, Table 348 p.478)

- **RDC** (Read DQ Calibration): after RL the die sends MR33 then MR34 (LSB first, 16 bits) on every DQ of its byte; MR31/MR32 bit n = 1 inverts DQn (or forces it low if MR20 OP[7]=1). Defaults give 5A,3C with DQ0/2/4/6 inverted. DMI: off when DBI/ECC/data copy are all off; DBI is never applied. Needs WCK sync like a read (CAS WS_RD + RDC, or already synced). Burst is BL16 in all bank modes. Works with banks idle or active, during refresh or self refresh without power-down. RL for H = Set 1 (Set 2 with read DBI on) (Table 41 p.104).
- **WFF / RFF** (Write/Read FIFO): up to 8 WFF bursts (BL16 each) stored, read back in order by RFF, non-destructive, wraps after 8. Timing identical to WR/RD including CAS sync. Between WFF and RFF only training-related MRW (MR16 FSP-WR/FSP-OP/VRCG), CAS, REF, DES/NOP (p.106-107).
- Spacing (Table 348): tRTRRD = RL + BL/n_max + max(RU(7.5 ns/tCK), 4 nCK) for RD/MRR/RDC/RFF ↔ RDC/WFF…; tWRWTR = WL + BL/n_max + max(RU(7.5 ns/tCK), 4 nCK) for WR → WFF; WFF → RFF: WL + BL/n_max + RU(tWTR/tCK); WFF → WFF, RFF → RFF, RDC → RDC: 2 nCK (4:1), 4 nCK (2:1); RFF → WFF: tRTW (TBD).
- **RDQS toggle mode** (MR46 OP[1]) and **enhanced RDQS training mode** (MR46 OP[0]): need CAS(WS_FS) first; tERQE = tERQX ≤ max(35 ns, 4 nCK); RDQS must be enabled in MR20 OP[1:0]; a list of MRs is frozen while active (p.120-127).
- VREF(DQ) training is plain MRW to MR14/MR15 (per die in byte mode) plus tVREFDQ.
- Duty-cycle adjust: MR30 (DCA), monitor via MR26 (DCM) (p.94-99).

---

## 5. Addressing

H Tables 5-10 p.26-31: Tables 6, 8 and 10 for x8 dies, Tables 5, 7 and 9 for x16 dies.

| | **8 Gb x8 die (H)** | 16 Gb x16 die |
|---|---|---|
| Rows per bank, BG mode | 65,536 (R0-R15), 4 BG × 4 banks | 65,536 (R0-R15), 4 BG × 4 banks |
| Rows per bank, 16B mode | 65,536 (R0-R15), 16 banks | 65,536 (R0-R15), 16 banks |
| Rows per bank, 8B mode | 65,536 (R0-R15), 8 banks | 65,536 (R0-R15), 8 banks |
| Columns | C0-C5 (64) in all modes | C0-C5 |
| Burst address | B0-B3 (BG, 16B), B0-B4 (8B); B0-B2 implied 0 | same |
| Native burst | 16 (BG, 16B), 32 (8B) | same |
| Page size | 1 KB (BG, 16B), 2 KB (8B) | 2 KB (BG, 16B), 4 KB (8B) |
| Bank bits | BG: BA0-1 + BG0-1; 16B: BA0-3; 8B: BA0-2 | same |

A byte-mode die has one more row bit and half the page of an x16 die of the same density; two 8 Gb x8 dies form the equivalent of one 16 Gb x16 die (H p.567). So per rank and channel the package exposes 16 Gb, with 65,536 rows per bank in every bank mode.

ACT carries R0-R17 (R17 only needed for ≥ 24 Gb x8). Unused address bits must still be at valid levels.

Allowed bank modes (H Table 11 p.32, MR3 note p.146):

| DVFSC | CKR | BG | 8B | 16B |
|---|---|---|---|---|
| off | 4:1 | up to 6400 Mbps, **only above 3200** | up to 6400 (any rate) | ≤ 3200 |
| off | 2:1 | not supported | ≤ 3200 | ≤ 3200 |
| on | 4:1 or 2:1 | not supported | ≤ 1600 | ≤ 1600 |

Default after reset is 16B. Above 3200 Mbps the choice is BG or 8B. WR32/RD32 exist only in BG/16B modes; 8B always bursts 32.

Telling a byte-mode die from an x16 die: MR8 OP[7:6] = 01 (H reads 50h) against 00; MR0 OP[1] = 1 on byte-mode dies.

---

## 6. Command encoding

H Table 178 p.189-190 (checked against the rendered page). One command = one CK cycle: CS sampled high at the rising edge; CA[6:0] sampled at the rising edge (R1) and the falling edge (F1). Written below as CA0…CA6. V = valid either level, X = don't care.

| Command | R1: CA0 CA1 CA2 CA3 CA4 CA5 CA6 | F1: CA0 … CA6 |
|---|---|---|
| DES | CS low | X |
| NOP | L L L L L L L | X |
| PDE | L L L L L L H (then CS low at the next rising edge) | X |
| ACT-1 | H H H R14 R15 R16 R17 | bank[3:0] on CA0-3, R11 R12 R13 |
| ACT-2 | H H L R7 R8 R9 R10 | R0 R1 R2 R3 R4 R5 R6 |
| PRE | L L L H H H H | bank on CA0-3, V, V, AB |
| REF | L L L H H H L | bank on CA0-2, RFM (CA3), SB0 (CA4; V in 8B), V (CA5; SB1 in 8B), AB (CA6) |
| MWR | L H L C0 C3 C4 C5 | bank on CA0-3, C1 C2 AP |
| WR (WR16) | L H H C0 C3 C4 C5 | bank on CA0-3, C1 C2 AP |
| WR32 (BG/16B) | L L H L C3 C4 C5 | bank on CA0-3, C1 C2 AP |
| RD (RD16) | H L L C0 C3 C4 C5 | bank on CA0-3, C1 C2 AP |
| RD32 (BG/16B) | H L H C0 C3 C4 C5 | bank on CA0-3, C1 C2 AP |
| CAS | L L H H WS_WR WS_RD WS_FS | DC0 DC1 DC2 DC3 WRX WXSA WXSB/B3 |
| MPC | L L L L H H OP7 | OP0 OP1 OP2 OP3 OP4 OP5 OP6 |
| SRE | L L L H L H H | V V V V V DSM PD |
| SRX | L L L H L H L | V |
| MRW-1 | L L L H H L H | MA0 … MA6 |
| MRW-2 | L L L H L L OP7 | OP0 … OP6 |
| MRR | L L L H H L L | MA0 … MA6 |
| WFF | L L L L L H H | all L |
| RFF | L L L L L H L | all L |
| RDC | L L L L H L H | all L |

Bank field on F1 CA0-CA3: BG mode BA0 BA1 BG0 BG1; 16B BA0 BA1 BA2 BA3; 8B BA0 BA1 BA2 + V (for RD in 8B the fourth bit is B4).

- MRW = MRW-1 immediately followed by MRW-2. ACT = ACT-1 then ACT-2.
- PDX: CS high pulse (tCSH) with CA low, clock running.
- SRE with PD=1 enters self refresh + power-down; DSM=1 deep sleep; both 1 illegal.
- AB=1: all banks. AP=1: auto-precharge.

CAS operands (H Table 179 p.192):

| Use | WS_WR | WS_RD | WS_FS | other operands |
|---|---|---|---|---|
| sync for write (then WR/MWR/WFF) | H | L | L | DC0-3/WRX optional |
| sync for read (then RD/MRR/RDC/RFF) | L | H | L | B3 optional |
| fast sync (stand-alone) | L | L | H | all L |
| sync off (WS_OFF) | H | H | H | all L |
| WCK suspend (enhanced always-on only) | H | L | H | all L |
| no sync, just DC/WRX/B3 | L | L | L | as needed |

MPC opcodes OP[7:0] (H Table 271 p.377): 81h start WCK2DQI osc, 82h stop WCK2DQI osc, 83h start WCK2DQO osc, 84h stop WCK2DQO osc, **85h ZQCal Start**, **86h ZQCal Latch**. Others reserved.

---

## 7. Operating points

### 7.1 Bring-up at CK = 24 MHz (tCK = 41.67 ns)

- Legal: min CK is 5 MHz (tCK max 200 ns); boot limit tCKb ≥ 18 ns is met.
- No DLL exists, so no DLL-off rules. Only the lowest latency row applies; all "max(ns, nCK)" parameters collapse to their nCK term.
- **The reset defaults already match this point**: FSP0, CKR 2:1, code 0000 → WL = 4, RL = 6 (Set 0 = Set 1 = Set 2 = 6, so byte mode makes no difference), nWR = 5, nRBTP = 0, all ODT off, VREF 50 %, differential CK/WCK, RDQS_t only, 16B mode, WCK low-frequency mode. With 2:1: WCK = 48 MHz, 96 Mbps (row 40-533 Mbps, CK 10-133 MHz).
- If the controller prefers 4:1 (MR18 OP[7]=0): WCK = 96 MHz, 192 Mbps, row CK 5-67 MHz, code 0000 → WL = 2, RL = 3, nWR = 3.
- WCK sync at code 0000: 2:1 → write tWCKENL_WR 1, static 1, toggle 3; read tWCKENL_RD 0, static 1, toggle 6; fast 0 + 1. 4:1 → write 0 / 1 / 2; read 0 / 1 / 3; fast 0 + 1.
- ODT: leave everything off (default). Termination and CBT are only required for mid/high frequency (H p.58). MR17 OP[2:0]=000 then defines the unterminated pull-up.
- Single-ended CK/WCK/RDQS would be legal (≤ 1600 Mbps, ODT off) but brings an FSP switch for CK; not needed. RDQS default is single-ended RDQS_t (MR20 OP[1:0]=01); set 10 for differential or 00 if unused.
- tWCK2DQO ≤ 1.9 ns is small against tWCK = 20.8 ns (2:1), so reads are plausible before any DQ training; for writes H leaves the tWCK2DQI_LF maximum TBD. WCK2CK alignment still matters (±0.25 tWCK at 2:1).
- Still required: MPC ZQCal Latch once; MR13 OP[7] per the board's VDD2 wiring; refresh.

Timings in nCK at 41.67 ns:

| Parameter | nCK |
|---|---|
| tINIT4 / tINIT5 (2 µs) | 5 / 48 |
| tZQLAT | 4 |
| tMRW / tMRD | 5 / 5 |
| tMRR | 8 (2:1), 4 (4:1) |
| tRCD, tRPab, tRPpb, tRRD | 2 each |
| tRAS min | 3 |
| tWR | 3 (nWR code gives 5 at 2:1, 3 at 4:1) |
| tWTR | 4 |
| tRBTP | 0 |
| tRFCab | 6 (8 Gb: 210 ns), 7 (16 Gb: 280 ns) |
| tXSR | tRFCab + 2 nCK = 293.3 ns → 8 (8 Gb); 363.3 ns → 9 (16 Gb) |
| tXP | 3 |
| tREFI (1x) | 93 (3.906 µs) |
| tVRCG_ENABLE / DISABLE | 4 / 3 |
| tFC_Long (250 ns + 0.5 tCK) | 7 |

### 7.2 The four fast points: 534, 1320, 1968, 2736 "MHz"

These cannot be CK frequencies: CK max is 800 MHz (H Table 15 p.36). The datasheet cannot say which quantity the controller's number names; two readings are self-consistent, and which one applies must come from the controller/PLL documentation:

(Answered later: reading A applies, the number is the WCK frequency, and the trainer runs every point up to 1600 at CKR 2:1, so 534 and 1320 use the 2:1 tables, not the 4:1 rows below. See `blob/4-freq-change.md`, "Summary of the answers".)

- **Reading A: number = WCK frequency** (= data rate / 2). With CKR 4:1, CK = number / 4.
- **Reading C: number = data rate in Mbps.** WCK = number / 2; with CKR 4:1, CK = number / 8.

All points are within the 6400 Mbps grade under either reading. H uses RL Set 1 (Set 2 with read DBI) and x8 nWR.

Reading A (number = WCK MHz), CKR 4:1:

| Point | Data rate | CK | Code | RL S0/S1/S2 | nRBTP | WL A/B | nWR x16/x8 | tWCKENL_RD S0/S1/S2 | tWCKENL_WR A/B | Static | Toggle RD/WR | tWCKENL_FS | Bank modes | WCK FM |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 534 | 1068 Mbps | 133.5 MHz | 0010 (see note) | 5/5/6 | 0 | 3/4 | 7/8 | 1/1/2 | 1/2 | 1 | 4/2 | 1 | 16B or 8B | LF |
| 1320 | 2640 | 330 | 0100 | 8/8/9 | 1 | 4/7 | 12/13 | 2/2/3 | 1/4 | 2 | 5/2 | 1 | 16B or 8B | LF |
| 1968 | 3936 | 492 | 0111 | 12/13/14 | 2 | 6/11 | 19/20 | 4/5/6 | 2/7 | 3 | 6/2 | 1 | BG or 8B | HF |
| 2736 | 5472 | 684 | 1001 | 15/16/17 | 4 | 8/14 | 24/25 | 6/7/8 | 3/9 | 4 | 6/2 | 2 | BG or 8B | HF |

Reading C (number = Mbps), CKR 4:1:

| Point | WCK | CK | Code | RL S0/S1/S2 | nRBTP | WL A/B | nWR x16/x8 | tWCKENL_RD S0/S1/S2 | tWCKENL_WR A/B | Static | Toggle RD/WR | tWCKENL_FS | Bank modes | WCK FM |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 534 | 267 MHz | 66.75 MHz | 0001 (see note) | 4/4/4 | 0 | 2/3 | 5/5 | 0/0/0 | 0/1 | 1 | 4/2 | 0 | 16B or 8B | LF |
| 1320 | 660 | 165 | 0010 | 5/5/6 | 0 | 3/4 | 7/8 | 1/1/2 | 1/2 | 1 | 4/2 | 1 | 16B or 8B | LF |
| 1968 | 984 | 246 | 0011 | 6/7/7 | 0 | 4/5 | 10/10 | 1/2/2 | 1/2 | 2 | 4/2 | 1 | 16B or 8B | LF |
| 2736 | 1368 | 342 | 0100 | 8/8/9 | 1 | 4/7 | 12/13 | 2/2/3 | 1/4 | 2 | 5/2 | 1 | 16B or 8B | LF |

Boundary note for the 534 point: the tables' limits are rounded (533 Mbps ↔ 66.67 MHz CK at 4:1; 1067 Mbps ↔ 133.33 MHz). 1068 Mbps / 133.5 MHz (reading A) lies just above the 1067 / 133 limit, so strictly it belongs to code 0010, not 0001. Likewise 534 Mbps / 66.75 MHz (reading C) is just above 533 / 66.67, so code 0001, not 0000. Using the lower row would violate that row's upper limit by about 0.1 %; the upper row is the compliant choice.

Under reading A the first two points could also run at CKR 2:1 (CK 267 and 660 MHz: codes 0010 and 0100 of the 2:1 block); the last two exceed 3200 Mbps and need 4:1.

Other settings that change with these points: > 3200 Mbps → MR18 OP[3]=1 (HF), MR3 OP[4:3] must leave the default 16B, VREF(DQ) ≤ 225 mV when WCK > 1600 MHz, RDQS preamble code 11 becomes available; tWCK2DQ HF limits apply. Termination, CBT, WCK2CK leveling and DQ training are expected for all four.

---

## 8. Open questions / unclear in the datasheet

1. **Unit of the four fast points** (WCK MHz vs Mbps): not decidable from the DRAM datasheet (section 7.2). Answered later: WCK MHz (`blob/4-freq-change.md`).
2. **Fitted part not yet confirmed by MR read.** Expect MR8 = 50h, MR0 OP[1] = 1 for H. H does not print its MR5/MR6/MR7 values (only "see JEP166"). Confirmed later: MR8 reads 50h and MR5 06h (`memory.md`).
3. **TBD in H**: tRPRE, tRPST, tLZ/tHZ(DQS) (p.239); write preamble/postamble section (p.242); tWCK2DQI_LF max (p.547); tDQSQ/tQH below 3200 Mbps (p.552); tWCK2CK ps limits (p.93); tRTW RFF → WFF (p.478); clock-stop/frequency-change clock counts (p.369-370); rank-to-rank offsets (p.547); temperature derating (p.493); ZQ capacitance; DVFSC/DVFSQ FSP timing (p.318).
4. **tXP** is max(7 ns, 3 nCK) in the power-down table (p.299) but max(7.5 ns, 3 nCK) inside the CBT tables (p.66, p.82). Use 7.5 ns.
5. **CBT mode 1 exit wait**: the mode-1 text says tDQ7LWCK + tVREFCA_LONG, the mode-2 text says tDQ7LWCK + tXCBT; tVREFCA_Long is not in the mode-1 table. Using max(tXCBT, 250 ns + 0.5 tCK) covers both.
6. **MR46**: the bit table defines OP[2] as FIFO RDQS training, but its note refers to "MR46 OP[3]" (p.186).
7. **MR18/MR19 cross-reference**: the oscillator text (p.378) says "MR18 OP[5]" selects the oscillator frequency mode; the register tables put that in MR19 OP[4] (MR18 OP[5] is RFU). Follow the register tables.
8. **MR1 OP[2:0]** are RFU in this spec revision; write 0.
9. **MR33 note** in H refers to DBI-RD as "MR3 OP[6:5]"; the MR3 table has DBI-RD at OP[6] only.
10. **ZQ sharing in the H package**: the ball map shows a single ZQ_A ball and RFU where a second would be; whether all 8 dies share one resistor (→ tZQCAL8 = 3 µs for command-based mode) is not stated. Irrelevant in background mode apart from sending ZQCal Latch to every die.
11. **Which CS pulse/command ends tINIT3**: the figure shows a power-down-exit style CS pulse with NOP; the text only says CS "receives one toggling" after tINIT4. No explicit minimum between that pulse and the first MRW other than tINIT5.
12. **Byte-mode MRW fan-out**: both dies of a rank see every MRW. Per-die values exist only through MR12 OP[7], MR14 vs MR15, MR30 nibbles, MR31 vs MR32, MR17 OP[7:6] and the MR20 OP[5:4] mask (which covers only four fields). Whether MR20 OP[5:4] themselves are per-FSP or how they interact with other MRs is not described further.
13. Not extracted (available in H if needed): NT-ODT latency tables (p.332-363), tRTW tables (p.456-463), WCK sync-off tables (p.202-206), CAS constraint tables (p.464-477), rank-to-rank tables (p.483-487), link-ECC timing (p.490-491), CK/WCK jitter and Rx mask specs (p.541-563).

# Group 2: controller (DDRCTL) and PHY configuration in ddr-v1.15-b56024d209

Written 2026-12-26. Read-only analysis of the disassembly and the raw binary. Addresses are `0x3ffXXXXX`,
written as the last five hex digits. "Trace" means two files in `traces/`: line numbers up to 1532 are lines of
`traces/blob-v1.15-writes-to-mrr53.txt` (first LPDDR5 point: lines 1042-1532), line numbers from 2063 on are lines of
`traces/blob-v1.15-writes-full.txt` (second point: lines 2063-2240, and the end of the run from line 3251).

Status of the formulas: every per-frequency controller register and the three PHY `SCHD_TIME_CON*` registers
were recomputed with a Python model of the code (appendix A) and compared with the trace at **two** points.
All 30 values agree at both points:

| Point | freq | CK | CKR | bank org | die width | RL / WL / nWR |
|---|---|---|---|---|---|---|
| 1 (lines 1061-1093, 1160-1162) | 528 | 264 MHz | 2:1 | 16B | x16 (not yet detected) | 8 / 4 / 10 |
| 2 (lines 2069-2101, 2202-2204) | 2736 | 684 MHz | 4:1 | BG | x8 (byte mode, detected) | 16 / 8 / 25 |

No formula disagrees with the trace. The points do not exercise: write/read link ECC, DBI, BL32, 8B mode,
NT-ODT, and the "WCK always on with DQ ODT on" branch of the rank-gap code (see Open points).

## 0. Conventions and units

- `freq` is the number the trainer calls MHz everywhere (`change to F1: 528MHz`, `DVFS_CON[11:0]`). For LPDDR5 it
  is **half the data rate**, i.e. the WCK frequency: `rate = 2*freq` Mbps. The DDR PLL is programmed to `freq`.
- `CKR` (WCK:CK) is 2:1 when `freq <= 1600`, else 4:1. `ck = freq/2` (2:1) or `freq/4` (4:1), integer division,
  is the CK frequency in MHz. All "cycles" below are CK cycles.
- `cyc(ns) = (ns*ck + 999) / 1000` (round up). `cyc(7.5) = (7*ck + ck/2 + 999)/1000`. `RD()` = round down.
  All divisions are unsigned integer divisions.
- Bank organisation: `freq <= 1600` -> 16B mode (MR3 OP[4:3] = 10b), else BG mode (00b). 8B mode (01b) is
  supported by the timing code but never selected by this build.
- `BL` = 16 (from the parameter block). `bl` (dt+0x210), `bl_min` (dt+0x214), `bl_max` (dt+0x218) are the JEDEC
  BL/n values in CK: CKR 2:1: all `BL/4` (=4). CKR 4:1 16B/8B: all `BL/8` (=2). CKR 4:1 BG: `bl = bl_max = BL/4`
  (=4), `bl_min` = 2 (BL16) or `3*(BL/16)` (BL32).

## 1. Data structures

### 1.1 Symbols

The binary names these data objects, and the notes use the names: `phy_vref_tab` (a constant table, section
2.4), `dram_timing_g`, `timing_config_g` and `sdram_params_g` with their twins for the frequency-switch code
`dram_timing_fsp_g`, `timing_config_fsp_g` and `sdram_params_fsp_g`, `final_sdram_params`, `eye_scan_params`,
`boot1_parm`, `dram_info` and `printf_buffer`.

The file ends at 0x3ff95000, so everything except `phy_vref_tab` is zero-initialised RAM filled at run time. The
contents at point 1 and 2 can be recomputed with the model (appendix A); a memory dump of `dram_timing_g` (700 bytes) after
88598 returns would confirm the few fields the registers do not expose.

### 1.2 `dram_info` (0xb8 bytes), "di"

| Off | Meaning |
|---|---|
| ch*0x20 + 0 | controller base (0x28000000 / 0x29000000), ch = 0,1 |
| ch*0x20 + 8 | PHY base (0x2a020000 / 0x2a030000) |
| 0x40 | PMU1_GRF base 0x26026000 (868b0 writes +0x208..0x214, 826a8 writes +0x218) |
| 0x78 | pointer to a register block; 868b0 writes +0x48 and +0x4c (not identified, see Open points) |
| 0x88, 0x8c | list of channel indexes to handle, 0xf = slot unused |
| 0x98 | "derate" flag: enables DERATE* programming and MR4 derating. 1 on this board |
| 0x9c | per-bank refresh flag. 1 on this board |
| 0xac | density mode for 839d0 (1: double, 2: force largest class) |
| 0xb4 | if 1, 86b14 ORs 0x90 into the MR13 byte |

### 1.3 `sdram_params` (0x1d0 bytes), "sp"

| Off | Meaning |
|---|---|
| ch*0x6c + 0x00 | cap_info (same field order as U-Boot `struct sdram_cap_info`): rank |
| +0x04 / +0x08 | col / bk |
| +0x0c | bw (2 = 32 bit, 1 = 16 bit, 0 = 8 bit). 1 here; 0 would set MSTR0 bit 12 |
| +0x10 | dbw, die width: 1 = x16, 0 = x8 (byte mode) |
| +0x14 | row_3_4 |
| +0x18 / +0x1c | cs0_row / cs1_row |
| +0x20 / +0x24 | cs2_row / cs3_row (cs0/cs1 "high 16 bit" rows in U-Boot) |
| +0x28.. | ddrconfig and further copies of rows (printing only) |
| 0xd8 | freq |
| 0xdc | dramtype (9) |
| 0xe0 | 4 (num_channels field of `sdram_base_params`; `min(n,2)-1` goes to OS_REG2 bit 12) |
| 0xec / 0xf0 / 0xf4 | PHY drive codes: CK / CA / DQ, `(240/ohm - 1) & 7` (written by 849c8) |
| 0xf8 | PHY ODT code `(240/ohm) & 7`, 0 = off |
| 0xfc + ch*0x14 | mode register byte block, see 1.4 |
| 0x128 | pointer to timing_config ("tc") |
| 0x130 | pointer to dram_timing ("dt") |
| 0x180 + 4*ch | PHY DQ vref: first in 1/1000 of VDDQ, replaced by its phy_vref_tab index |
| 0x188 + 4*ch | PHY DQS vref index |
| 0x190 + 16*ch | trained PHY vref override (used when 849c8 arg5 != 0) |
| 0x194 + 16*ch | trained DRAM DQ vref override (same condition) |
| 0x1b0 + 8*ch | DQS vref value for 8df64 |

### 1.4 Mode register byte block `sp + 0xfc + ch*0x14`

| Off | MR | Written by | Value at point 1 / 2 |
|---|---|---|---|
| 0xfc | MR1 | 86b14 (dt+0x134) | 0x00 / 0x90 |
| 0xfd | MR2 | 86b14 (dt+0x138) | 0x11 / 0x99 |
| 0xfe | MR3 | 86b14 (dt+0x13c), low 3 bits replaced by 849c8 | 0x16 / 0x06 |
| 0xff | MR10 | 86b14 (dt+0x200) | 0x08 / 0x99 |
| 0x100 | MR11 | 849c8 | 0x00 / 0x36 |
| 0x101 | MR12 (CA vref) | 849c8 | 0x50 / 0x34 |
| 0x102 | MR13 | 86b14: `dt+0x154 \| 0x10` (\| 0x90 if di+0xb4 == 1); 879a8 ORs 0x40 | 0x50 |
| 0x103, 0x104 | MR14, MR15 (DQ vref) | 849c8 | 0x50 |
| 0x105 | MR16 | 86b14 (dt+0x15c, always 0) | 0 |
| 0x106 | MR17 | 849c8 | 0x16 / 0x86 |
| 0x107 | MR18 | 86b14 (dt+0x204), low 3 bits replaced by 849c8 | 0x90 / 0x0b |
| 0x108 | MR20 | 86b14 (dt+0x164 = 2) | 0x02 |
| 0x109 | MR25 | 86b14 writes 0x80, 849c8 ORs 0x30 | 0xb0 |
| 0x10a | MR41 | 849c8 (bits 7:5 = NT-ODT code) | 0x00 |

### 1.5 `timing_config` (0x98 bytes), "tc". Filled by 82410 and 88598, input of 8f120

| Off | Meaning | Source |
|---|---|---|
| 0x00 | speed bin (0x15, unused for LP5) | cfg+0x28 |
| 0x04 | rank count | cfg+4 (2) |
| 0x08, 0x0c | density of cs0, cs1 in bytes | constant 0xc0000000 for LP5 (88598 always passes 0) |
| 0x10 | die width in bits: `8 << (cfg[0x20] >> 4)`; 16 by default, 8 = byte mode | cfg+0x20 |
| 0x28 | dramtype | arg |
| 0x2c | freq | arg |
| 0x30 | 1 (number of dram_info entries walked by 8f120) | const |
| 0x34 | BL = 16 | common.b[0] |
| 0x38 | common.b[1] = 0 | |
| 0x3c | 1 when freq <= 300 | 82410 |
| 0x40 | DRAM ODT enabled (1 when `freq > lp5_info[6] & 0xfff` = 800) | 88598 |
| 0x44 | read DBI (MR3 OP[6]) | common.b[7] = 0 |
| 0x48 | write DBI (MR3 OP[7]) | common.b[8] = 0 |
| 0x4c | DRAM drive strength, ohm | lp5_info byte 0x0f or 0x13 (40) |
| 0x50 | DRAM DQ ODT, ohm (0 = off) | lp5_info byte 0x14 (40) if tc+0x40 |
| 0x54 | DRAM CA ODT, ohm | `(lp5_info[5] >> 18) & 0xff` (80) if `freq > lp5_info[9] & 0xfff` (800) |
| 0x58 | RDQS preamble code (MR10 OP[5:4]) | rec.b[9] |
| 0x5c | NT-ODT, ohm | lp5_info byte 0x2b (0) if tc+0x40 and rank != 1 |
| 0x60 | LPDDR5X only | |
| 0x68 | 0x80 when CKR 2:1 (MR18 OP[7]), else 0 | 88598 |
| 0x6c | MR3 OP[4:3] in place: 0x10 = 16B, 0 = BG, 8 = 8B | 88598 |
| 0x70 | write link ECC (MR22 OP[5:4]) | never set here |
| 0x74 | read link ECC (MR22 OP[7:6]); rejected if freq < 1600 | never set here |
| 0x78 | WCK always on (MR18 OP[4], MSTR4 bit 0): 1 when the WCK2CK table row has column 1 == 0 | 88598 |
| 0x7c | 2 -> MR20 (RDQS_t and RDQS_c) | const |
| 0x80 | 0 -> MR10 OP[1] | const |
| 0x84 | RDQS postamble code (MR10 OP[7:6]) | rec.b[0x13] |
| 0x88 | MR10 OP[0] | rec.b[0x14] |
| 0x90 | 2 -> MR10 OP[3:2] (WCK postamble 6.5 tWCK) | const |
| 0x8c, 0x94 | 0 | const |

`cfg` is the static template at 93ca8 (LP5; 93c68 for LP4): twelve words with the geometry that detection
starts from (16-bit channel, 2 ranks, 17 rows in both, 16 banks, 10 columns, 16-bit dies), the speed bin and the
type, then a pointer to the common block (93be8), then the frequency. `common` is 16 bytes at 93be8: byte 0 is
the burst length (16), byte 1 is 0, bytes 7 and 8 are the read and write DBI flags (0). Its bytes 2 to 4 are
default drive and ODT values that 88598 replaces.

### 1.6 `dram_timing` (0x2bc bytes = 175 words), "dt". Filled by 8f120 and the tail of 88598

Only fields read by this group are listed. "tab" = latency record, "nwr" = nWR record (section 2).

| Off | Name | Formula (LPDDR5) | pt 1 | pt 2 |
|---|---|---|---|---|
| 0x000 | freq | tc+0x2c | 528 | 2736 |
| 0x004, 0x018 | 200 us | cyc(200000) | 52800 | 136800 |
| 0x008 | | cyc(10) | 3 | 7 |
| 0x00c, 0x01c | 2 ms | cyc(2000000) | 528000 | 1368000 |
| 0x010 | | 5 | | |
| 0x014 | 2 us | cyc(2000) | 528 | 1368 |
| 0x020 | tREFI | `3900*ck/1000` (round down) | 1029 | 2667 |
| 0x024, 0x028 | tRCD, tRPpb | max(cyc(18), 2) | 5 | 13 |
| 0x02c | tRPab | max(cyc(21), 2) | 6 | 15 |
| 0x030 | tWR | max(cyc(34), 3); byte mode: max(cyc(36), 3) | 9 | 25 |
| 0x038 | rd2pre | `(16B ? bl : bl_min) + nRBTP` | 4 | 6 |
| 0x03c | tRC (ab) | tRPab + tRAS | 18 | 44 |
| 0x040 | tRC | tRPpb + tRAS | 17 | 42 |
| 0x044 | tRRD | max(cyc(5), 2); 8B: max(cyc(10), 2) | 2 | 4 |
| 0x048 | tCCD | bl | 4 | 4 |
| 0x04c | tWTR (16B/8B) | x16: max(cyc(12), 4); byte mode: max(cyc(14), 4). Not written in BG mode | 4 | - |
| 0x050 | rd2wr | see 3.3 | 9 | 18 |
| 0x054 | tRASmax | `min(70200*ck/1000, 9*tREFI)` | 9261 | 24003 |
| 0x058 | tRAS | max(cyc(42), 3) | 12 | 29 |
| 0x05c | tFAW | cyc(20); 8B: cyc(40) | 6 | 14 |
| 0x060 | tRFCab | cyc(380 / 280 / 210 / 180 / 130) for density > 2G / 1G / 512M / 256M / else | 101 | 260 |
| 0x064 | tRFCpb | cyc(190 / 140 / 120 / 90 / 60) | | |
| 0x06c | | cyc(3.5), set by 88598 | | |
| 0x070 | tXSR | max(cyc(7.5), 2) + tRFCab | 103 | 266 |
| 0x078 | tXP | max(cyc(7), 3) | 3 | 5 |
| 0x09c | tMRD | max(cyc(14), 5) | 5 | 10 |
| 0x0a0 | tMRR | 8 (CKR 2:1), 4 (4:1) | 8 | 4 |
| 0x0a8 | ODTLon | 2:1: WL-1 (rate <= 533), -2 (<= 1600), -3 (<= 2750), else -4. 4:1: WL-1 (<= 1600), -2 (<= 3733), else -3 | 2 | 5 |
| 0x0ac | ODTLoff | 16B/8B: 2:1 WL+5 (BL16) / WL+9; 4:1 WL+3 / WL+5. BG: WL+3 / WL+7 | 9 | 11 |
| 0x0b0, 0x0b4 | NT-ODT off/on latency | see 8f120 at 8fcdc-90088 (only used for rank gaps with NT-ODT) | | |
| 0x0c8, 0x0d4 | | cyc(1.5) | | |
| 0x0cc | tODTon(min) | RD(1.5 ns) = `(ck + ck/2)/1000` | 0 | 1 |
| 0x0d0, 0x0d8 | tODToff(max) | cyc(3.5) | 1 | 3 |
| 0x134 | MR1 | tab[6] | 0x00 | 0x90 |
| 0x138 | MR2 | `tab[5] \| nwr[6]` | 0x11 | 0x99 |
| 0x13c | MR3 | `wdbi<<7 \| rdbi<<6 \| tc+0x6c \| 6` | 0x16 | 0x06 |
| 0x14c | MR11 (not used for the block; 849c8 recomputes) | | | |
| 0x154 | MR13 base | 0 | | |
| 0x164 | MR20 | tc+0x7c | 2 | 2 |
| 0x168 | MR22 | `recc<<6 \| wecc<<4` | 0 | 0 |
| 0x170 | tpbR2pbR | cyc(90) (cyc(60) for the smallest class) | 24 | 62 |
| 0x174 | tPPD | 2 | | |
| 0x17c | tSR | max(cyc(15), 2) | 4 | 11 |
| 0x19c | tZQLAT | max(cyc(30), 4) | 8 | 21 |
| 0x1d4 | tRRD_S | copy of dt+0x44 | | 4 |
| 0x1d8 | tWTR_L | max(cyc(12), 4); byte mode BG: max(cyc(14), 4) | 4 | 10 |
| 0x1ec | AL | 0 | | |
| 0x1f0 | RL | tab[RL set] | 8 | 16 |
| 0x1f4 | WL | tab[3] (set A) | 4 | 8 |
| 0x1f8 | BL | tc+0x34 | 16 | 16 |
| 0x1fc | nWR | nwr[2*wecc + bytemode] | 10 | 25 |
| 0x200 | MR10 | `tc80<<1 \| tc58<<4 \| tc90<<2 \| tc84<<6 \| tc88` | 0x08 | 0x99 |
| 0x204 | MR18 | `tc+0x68 \| (rate > 3200 ? 8 : 0) \| (wck_on ? 0x10 : 0)` | 0x90 | 0x08 |
| 0x20c | MR41 NT-ODT bits | from tc+0x5c | 0 | 0 |
| 0x210 / 0x214 / 0x218 | bl / bl_min / bl_max | section 0 | 4/4/4 | 4/2/4 |
| 0x21c | tWCKENL_WR | tab[7] | 0 | 3 |
| 0x22c | tWCKENL_RD | tab[12 + RL set] | 0 | 7 |
| 0x238 | tWCKENL_FS | tab[17] | 0 | 2 |
| 0x220, 0x224, 0x228, 0x230, 0x234 | tWCKPRE_* | tab[9], tab[10], tab[11], tab[15], tab[16] (not read by this group) | | |
| 0x23c | tpbR2act | cyc(7.5); 8B: cyc(10) | 2 | 6 |
| 0x240 | tCMDPD-like | 2 | | |
| 0x244 | tWTR_S | max(cyc(6.25), 4); byte mode BG: max(cyc(8.25), 4) | 4 | 6 |
| 0x248 | nRBTP | 2:1: max(cyc(7.5), 4) - 4; 4:1: max(cyc(7.5), 2) - 2 | 0 | 4 |
| 0x24c | tCCD_S | 0 (2:1, 16B); BG: 2 (BL16) or BL/16 | 0 | 2 |
| 0x250 | tCSPD | cyc(10) + 1 | 4 | 8 |
| 0x254 | tESPD-like | 3 | | |
| 0x258 | tCSLCK | max(cyc(5), 3) | 3 | 4 |
| 0x25c | tCKCSH | 2 | | |
| 0x264 | tCSH | cyc(3) | 1 | 3 |
| 0x270 | RDQS postamble, CK | 2:1: tc+0x84; 4:1: (tc+0x84 == 2) | 0 | 1 |
| 0x278 | RU(tWCKDQO max) | `(ck*19 + 9999)/10000` (rate <= 3200), `(ck*16 + 9999)/10000` above | 1 | 2 |
| 0x280 | tMRW | max(cyc(10), 5) | 5 | 7 |
| 0x284 | tPDN | cyc(10) + 1 | 4 | 8 |
| 0x288 | tXSR_DSM | cyc(200000) | 52800 | 136800 |
| 0x290 | WCK postamble, CK | 2:1: tc+0x90 + 1; 4:1: (tc+0x90 != 0) | 3 | 1 |
| 0x298 | tZQCAL-like | cyc(3000) | 792 | 2052 |
| 0x2a4 / 0x2a8 | diff_rank_rd_gap + 1 / diff_rank_wr_gap + 1 | see 3.4 | 9 / 5 | 15 / 12 |
| 0x2ac / 0x2b0 | rd2wr_dr / wr2rd_dr | see 3.4 | 9 / 1 | 19 / 8 |
| 0x2b4 | rd2wr_s | BG: rd2wr + bl_min - bl_max; else rd2wr (taken before the WECC +1) | 9 | 16 |

88598 copies after 8f120 (LP5): dt+0x84 = dt+0x250, +0x88 = +0x17c, +0x8c = +0x258, +0x90 = +0x25c, +0x180 =
max(dt+0x254, dt+0x240), +0x98 = +0x1e4 = +0x1e8 = 0, +0x6c = cyc(3.5), +0x194 = max(cyc(14), 10).

### 1.7 Parameter block ("ddrbin param" area) at 92ff0

Header `0x12345678`, then `{offset in words, size in words}` byte pairs. 82e1c returns `92ff0 + 4*offset`:
LP4 = byte 0x18 (-> 93050), LP5 = byte 0x1a (-> **930b8**, 13 words), LP4X = byte 0x20 (-> 93084). Global info =
byte 0x0a (-> 93030).

`lp5_info` at 930b8 (same idea as U-Boot `struct lp4_info`):

| Word | Use |
|---|---|
| 0 | F0 = 2736 MHz (bits 11:0), F1 = 534 (bits 23:12) |
| 1 | F2 = 1320, F3 = 1968 |
| 2 | F4, F5 (not set) |
| 3 | drive when ODT on: PHY DQ 30, PHY CA 30, PHY CK 30, DRAM 40 ohm |
| 4 | drive when ODT off, same order and the same values |
| 5 | byte 0: DRAM DQ ODT 40; bits 17:8: PHY ODT 40; bits 25:18: DRAM CA ODT 80; bits 26, 27: flags |
| 6 | bits 11:0: DRAM DQ ODT enable above 800 MHz; bits 23:12: 800 |
| 9 | bits 11:0: CA ODT enable above 800; bits 23:12: WCK/CK ODT enable above 800; byte 3: WCK ODT 40 ohm |
| 10 | byte 3: NT-ODT ohm (0 = off); bits 16/17/18 -> MR17 OP[3]/OP[4]/OP[5] |
| 11 | vref when ODT on, 1/1000 VDDQ: PHY 241 (9:0), DRAM DQ 250 (19:10), DRAM CA 360 (29:20) |
| 12 | vref when ODT off: 500 / 500 / 500 |

Global info word 5 (93044): bit 3 goes to SCHED0 bit 2 (0 here).

### 1.8 Per-frequency record, 21 bytes, returned by 84950(dramtype, freq)

LP5 table at 93bf8, bands `<= 533`, `<= 800`, `<= 1600`, `<= 2133`, `> 2133` (LP4 table at 93b90, 4 bands).

The values of the bytes that `tools/lp5model.py` uses, in hex:

| Band | b0 | b2 | b5 | b6 | b7 | b8 | b9 | b10 | b11 | b12 | b13 | b14 | b15 | b16 | b18 | b19 | b20 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| <= 533 | 1 | 0 | a | 3 | 0 | 0 | 0 | 0 | 0 | c | 5 | 0 | 0 | 0 | 1 | 0 | 0 |
| <= 800 | 1 | 0 | a | 3 | 0 | 0 | 0 | 0 | 0 | c | 5 | 0 | 0 | 0 | 1 | 0 | 0 |
| <= 1600 | 0 | 0 | a | 5 | 0 | 0 | 0 | 0 | 0 | c | 7 | 0 | 0 | 0 | 1 | 0 | 0 |
| <= 2133 | 0 | 0 | a | 5 | 0 | 0 | 1 | 0 | 0 | c | 7 | 1 | 1 | 3 | 0 | 2 | 1 |
| > 2133 | 0 | 0 | a | 5 | 0 | 0 | 1 | 0 | 0 | b | 7 | 1 | 1 | 3 | 0 | 2 | 1 |

Where each byte goes:

| Byte | Goes to |
|---|---|
| b0 | MDLL_CON0 bit 0; DVFSn_CON1 bit 30 |
| b1 | DVFSn_CON1 bit 31 |
| b2 | "PHY ODT off": 849c8 uses the ODT-off drive word and no PHY ODT; CAL_CON2 bit 30; DVFSn_CON2 bit 29; picks tc+0x4c |
| b3 | CAL_CON0 bit 29 (only with 2 ranks); 1 in every band |
| b4 | CAL_CON0 bit 28 (only when 879a8 arg5 != 0, else the bit is 1); 1 above 1600 MHz only |
| b5 | CAL_CON2 bits 23:20 |
| b6 | CAL_CON2 bits 27:24 |
| b7 | GNR_CON0 bit 6 |
| b8 | CAL_CON2 bit 29 |
| b9 | CAL_CON2 bit 31 (ctrl_rpre_opt); tc+0x58 -> MR10 OP[5:4] |
| b10 | GNR_CON0 bit 15 (ctrl_twpre) |
| b11 | ORed into LP_CON0 |
| b12 | CAL_CON2 bits 15:12 (ctrl_readadj; bit 3 = subtract); also the gap term in 3.3 |
| b13 | CAL_CON2 bits 19:16; also the gap term in 3.3 |
| b14 | GNR_CON0 bit 26 |
| b15 | CAL_CON3 bit 11 |
| b16 | TESTIRCV_CON0 bits 7:0 (`b16 \| b16<<4`) |
| b17 | not read in this group |
| b18 | CLKMODE_CON bit 4 (ctrl_phy_dll_2x) |
| b19 | tc+0x84 -> MR10 OP[7:6]; CAL_CON1 bits 15:14 |
| b20 | tc+0x88 -> MR10 OP[0] |

## 2. Constant tables

### 2.1 LPDDR5 latency tables, 18 words per row (used by 8f120)

Row = first band with `rate <= limit`, `rate = 2*freq`. RL set index: x16 no DBI = 0, x16 + DBI or byte mode = 1,
byte mode + DBI = 2 (with read link ECC: x16 = 0, byte mode = 1). WL is always column 3 (set A); column 4 (set B)
is never read.

Columns: `0-2` RL set 0/1/2, `3` WL set A, `4` WL set B, `5` MR2 OP[3:0], `6` MR1 value, `7` tWCKENL_WR (set A),
`8` tWCKENL_WR set B (never read), `9` tWCKPRE_static, `10` tWCKPRE_toggle_WR, `11` tWCKPRE_total_WR,
`12-14` tWCKENL_RD for RL set 0/1/2, `15` tWCKPRE_toggle_RD, `16` tWCKPRE_total_RD, `17` tWCKENL_FS.
(Names of columns 9-11, 15, 16 are my reading of the values against JEDEC; the code only copies them.)

The tables below give the columns that `tools/lp5model.py` carries: 0, 1, 3, 6, 7, 12, 13 and 17. Column 5 is
the row number. Limits are in Mbps, the values in hex.

CKR 2:1, table at **94138**, 6 rows:

| Row | Limit | 0 | 1 | 3 | 6 | 7 | 12 | 13 | 17 |
|---|---|---|---|---|---|---|---|---|---|
| 0 | 533 | 6 | 6 | 4 | 00 | 1 | 0 | 0 | 0 |
| 1 | 1067 | 8 | 8 | 4 | 00 | 0 | 0 | 0 | 0 |
| 2 | 1600 | a | a | 6 | 20 | 1 | 1 | 1 | 1 |
| 3 | 2133 | c | e | 8 | 30 | 2 | 2 | 4 | 1 |
| 4 | 2750 | 10 | 10 | 8 | 30 | 1 | 3 | 3 | 1 |
| 5 | 3200 | 12 | 14 | a | 50 | 3 | 5 | 7 | 2 |

CKR 4:1, table at **942e8**, 14 rows with the limits 533 / 1067 / 1600 / 2133 / 2750 / 3200 / 3733 / 4267 / 4800 /
5500 / 6000 / 6400 / 7500 / 8533. Rows 0 to 5 cannot be reached, because 4:1 needs freq > 1600. Rows 6 to 11:

| Row | Limit | 0 | 1 | 3 | 6 | 7 | 12 | 13 | 17 |
|---|---|---|---|---|---|---|---|---|---|
| 6 | 3733 | a | b | 6 | 60 | 2 | 3 | 4 | 1 |
| 7 | 4267 | c | d | 6 | 60 | 2 | 4 | 5 | 1 |
| 8 | 4800 | d | e | 7 | 80 | 3 | 5 | 6 | 2 |
| 9 | 5500 | f | 10 | 8 | 90 | 3 | 6 | 7 | 2 |
| 10 | 6000 | 10 | 11 | 9 | a0 | 4 | 6 | 7 | 2 |
| 11 | 6400 | 11 | 12 | 9 | a0 | 4 | 7 | 8 | 2 |

CKR 4:1 with read link ECC, table at **946d8**, 8 rows for the bands 3733 .. 8533 (row numbers as in the table
above; RL set 2 does not exist). Not used on this board.

Note on MR1: the table stores the MR1 value keyed by WL set A, so two bands with the same WL get the same code
(2:1: 0x00 for both <= 533 and <= 1067; 0x30 for both <= 2133 and <= 2750). At 528 MHz the blob writes MR1 = 0x00,
where the JEDEC table would give 0x10. This is what the trace shows (MR1 = 00).

### 2.2 nWR tables, 7 words per row

Columns: `0` nWR x16, `1` nWR byte mode, `2` x16 with write link ECC, `3` byte mode with write link ECC,
`4`, `5` (never read), `6` MR2 OP[7:4] in place. Index = `2*wecc + bytemode`.

The tables below give columns 0 and 1, in hex. Column 6 is the row number shifted left by four bits.

CKR 2:1 at **93f08** (same six bands):

| Row | Limit | 0 | 1 |
|---|---|---|---|
| 0 | 533 | 5 | 5 |
| 1 | 1067 | a | a |
| 2 | 1600 | e | f |
| 3 | 2133 | 13 | 14 |
| 4 | 2750 | 18 | 19 |
| 5 | 3200 | 1c | 1d |

CKR 4:1 at **93fb0** (same 14 bands), rows 6 to 11:

| Row | Limit | 0 | 1 |
|---|---|---|---|
| 6 | 3733 | 10 | 11 |
| 7 | 4267 | 13 | 14 |
| 8 | 4800 | 15 | 16 |
| 9 | 5500 | 18 | 19 |
| 10 | 6000 | 1a | 1c |
| 11 | 6400 | 1c | 1d |

### 2.3 WCK2CK sync tables, 6 words per row (88598 and 879a8)

Row = first with `2*freq <= col0`. Columns 1..5 go to WCK2CKSYNC_CON1 (see 879a8). Column 1 == 0 means "WCK
always on".

CKR 2:1 at **93d08** (6 rows):

| Limit | 1 | 2 | 3 | 4 | 5 |
|---|---|---|---|---|---|
| 533 | 0 | 0 | 0 | 0 | 1 |
| 1067 | 0 | 0 | 0 | 0 | 2 |
| 1600 | 10 | 26 | 8 | 1e | 2 |
| 2133 | 10 | 2e | 8 | 20 | 3 |
| 2667 | 14 | 30 | 8 | 20 | 4 |
| 3200 | 14 | 38 | 8 | 24 | 4 |

CKR 4:1 at **93d98** (10 rows, with the limits 1600 / 2133 / 2750 / 3200 / 3733 / 4267 / 4800 / 5500 / 6000 /
6400). The rows above 3200:

| Limit | 1 | 2 | 3 | 4 | 5 |
|---|---|---|---|---|---|
| 3733 | 5 | 3c | 2 | 28 | 3 |
| 4267 | 6 | 44 | 2 | 28 | 3 |
| 4800 | 6 | 48 | 2 | 2c | 3 |
| 5500 | 6 | 4c | 2 | 30 | 4 |
| 6000 | 7 | 54 | 2 | 34 | 4 |
| 6400 | 7 | 58 | 2 | 34 | 4 |

First column decimal (limit for `2*freq`), the others hex (columns 1..5). In the 2:1 table rows 0 and 1 (WCK
always on) cover freq <= 533. Rows 0 to 3 of the 4:1 table cannot be reached (4:1 needs freq > 1600).

### 2.4 `phy_vref_tab` at 93e88, 64 x u16, in 1/1000 of VDDQ

One entry per PHY vref code 0 to 63: the reference voltage of that code. The values rise from 106 for code 0
to 638 for code 63 in steps of about 8; code 16 is 241. The open trainer has the same table as `phy_vref_tab`
in `src/train.c`.

The PHY vref code is the index of the first entry `>=` the wanted value (value clamped to 106..638).

## 3. Controller functions

### 3.1 88598 `calc_timing(sp, tc, dt, freq, dramtype, keep_cap)` -> 0 / -1

Called before every (re)configuration. x0 = sp, x1 = tc, x2 = dt, w3 = freq, w4 = dramtype, w5 = flag.

1. dramtype 7/8 -> template 93c68, 9 -> template 93ca8, else print "unsupported dram type", return -1. Store
   dramtype and freq into the template (+0x2c, +0x38).
2. If w5 == 0: fill both cap_info records of sp from the template (rank 2, col 10, bk, bw 1, dbw 1, rows 17/17)
   and `sp+0xd8 = freq`, `+0xdc = dramtype`, `+0xe0 = 4`. If w5 != 0: only `sp+0xd8 = freq`.
3. `sp+0x128 = tc`, `sp+0x130 = dt`; clear tc; 82410(template, tc, 0) fills tc from the template and the common
   block (table 1.5).
4. With `info = 82e1c(dramtype)` and `rec = 84950(dramtype, freq)`: set tc+0x4c, +0x40, +0x50, +0x5c, +0x54,
   +0x58 as in table 1.5.
5. LP5: tc+0x80 = 0, +0x84 = rec.b19, +0x88 = rec.b20, +0x8c = 0, +0x94 = 0, +0x7c = 2, +0x90 = 2.
   `freq <= 1600`: tc+0x68 = 0x80, tc+0x6c = 0x10, table 93d08; else both 0, table 93d98. If the selected row
   has column 1 == 0: tc+0x78 = 1.
   LP4: "LP4 branch, skipped".
6. Clear dt, call 8f114(0) (clears a global at 96220), call 8f120(tc, dt); non-zero result is returned.
7. LP5: the copies listed under table 1.6. (LP4: adds 2 to five fields, skipped.)

### 3.2 82410 `fill_timing_config(template, tc, density)`

Copies speed bin, rank count, per-rank density (`density`, or 0xc0000000 for LP5 / 0x80000000 otherwise when
the argument is 0), die width, dramtype, freq, BL, DBI flags and default ODT values into tc. The speed-bin
remapping at the top (bins 0x15 / 0x18 by frequency) only applies to DDR3/DDR4 type codes. For LP5: tc+0x3c = 1
when freq <= 300; tc+0x40 = 1 when freq > 533 (overwritten by 88598).

### 3.3 86b14 `set_ctl_timing(di, ch, sp, fsp)` : per-frequency controller registers

x0 = di, w1 = channel, x2 = sp, w3 = register set (0..3; register offset `fsp << 20`). tc = sp+0x128,
dt = sp+0x130, base = di[ch].ctl, rec = 84950(dramtype, tc.freq). All stores are plain writes unless "RMW".
Order as executed. Fields use the names of `research/ddrctl-fields.md`.

| # | Register (offset) | Value |
|---|---|---|
| 1 | TMGCFG (0xd00) | 0 if CKR 2:1, 1 if 4:1 (frequency_ratio). LP4: 0 |
| 2 | DRAMSET1TMG0 (0x000) | `wr2pre<<24 \| t_faw<<16 \| t_ras_max<<8 \| t_ras_min` with wr2pre = `WL + bl_min + tWR + 1`, t_faw = dt+0x5c, t_ras_max = `dt+0x54 >> 10`, t_ras_min = dt+0x58 |
| 3 | DRAMSET1TMG6 (0x018) | `tXP + 2` |
| 4 | RFSHSET1TMG0 (0x600) | di+0x9c != 0: `0x80100000 \| (tREFI >> 3) \| margin<<24`, margin = `min(max(((tREFI>>3) + 0xff) >> 8, 1) - 1, 2)` (LP5 with di+0x98 != 0; `+0x1f >> 5` if di+0x98 == 0). So t_refi_x1_sel = 1, refresh_to_x1_x32 = 0x10, t_refi = tREFI/8 in CK. di+0x9c == 0: `0x02100000 \| (tREFI >> 5)` |
| 5 | RFSHSET1TMG1 (0x604) | dt+0x60 (tRFCab; 839d0 later replaces it with tRFCpb) |
| 6 | HWLPTMG0 (0xb80) | 0x00020000 |
| 7 | DFITMG2 (0x588) | `(WL - 2) \| 0x200` (dfi_tphy_wrcslat = WL-2, dfi_tphy_rdcslat = 2) |
| 8 | DFILPTMG1 (0x5a4) | RMW `(old & 0xffffe0e0) \| 0x801` (dfi_tlp_resp = 8, wakeup_data = 1) |
| 9 | DFIUPDTMG0 (0x5a8) | 0x00500003 |
| 10 | DERATEVAL0 (0xb04), only if di+0x98 | `(tRCD+d)<<24 \| (tRAS+d)<<16 \| (tRPab+d)<<8 \| (tRRD+d)`, `d = (freq + 999 + (freq*7 >> 3)) / 1000` (1.875 ns counted at `freq`, not at ck) |
| 11 | DERATEVAL1 (0xb08), same condition | `(3*freq + 999 + (3*freq >> 2)) / 1000 + dt+0x3c` (tRC with tRPab, plus 3.75 ns at `freq`) |
| 12 | DERATEINT (0xb00), same condition | `freq * 167000` |
| 13 | MSTR4 (0x10010) | RMW bit 0 = tc+0x78 (wck_on) |
| 14 | RANKTMG0 (0xd04) | `(dt+0x2a4 - 1) \| (dt+0x2a8 - 1) << 8` |
| 15 | DRAMSET1TMG1 (0x004) | `t_xp<<16 \| rd2pre<<8 \| t_rc`: t_xp = dt+0x78, rd2pre = `(16B ? bl : bl_min) + nRBTP`, t_rc = dt+0x40 |
| 16 | DRAMSET1TMG2 (0x008) | `WL<<24 \| RL<<16 \| rd2wr<<8 \| wr2rd`; rd2wr = `max(dt+0x50, G)`; wr2rd = BG: `tWTR_L + bl_max + WL`, 16B: `dt+0x4c + WL + bl` |
| 17 | RANKTMG1 (0xd08) | `max(max(dt+0x50, dt+0x2ac), G) << 8 \| max(dt+0x2b0, H)` (rd2wr_dr, wr2rd_dr) |
| 18 | DRAMSET1TMG3 (0x00c) | `t_mr<<16 \| rd2mr<<8 \| wr2mr`, with `m = max(cyc(7.5), 4)`: wr2mr = `m + tWR + bl_max + WL`, rd2mr = `RL + dt+0x278 + bl_max + nRBTP + m`, t_mr = dt+0x9c |
| 19 | DRAMSET1TMG4 (0x010) | `(tRCD - AL)<<24 \| bl<<16 \| t_rrd<<8 \| tRPpb`; t_rrd = 16B: dt+0x44, BG: dt+0x1d4 |
| 20 | DRAMSET1TMG5 (0x014) | `max(dt+0x25c, 8)<<24 \| dt+0x258<<16 \| dt+0x17c<<8 \| dt+0x250` (t_cksrx = 8, t_cksre, t_ckesr, t_cke) |
| 21 | DRAMSET1TMG7 (0x01c) | dt+0x264 (tCSH) |
| 22 | DRAMSET1TMG9 (0x024) | RMW `(old & 0xffe0ff00) \| tCCD_S<<16 \| (WL + bl_min + tWTR_S)`; t_rrd_s keeps its reset value 4 |
| 23 | DRAMSET1TMG12 (0x030) | `max(dt+0x254, dt+0x240) << 16` (= 3) |
| 24 | DRAMSET1TMG13 (0x034) | `ODTLoff<<24 \| (4 * (16B ? bl : bl_max))<<16 \| tPPD` |
| 25 | DRAMSET1TMG14 (0x038) | `dt+0x70 \| 0x80000` (t_xsr, t_osco = 8) |
| 26 | DRAMSET1TMG23 (0x05c) | `dt+0x284 \| (((dt+0x288 + 0x3ff) >> 10) + 1) << 16` |
| 27 | DRAMSET1TMG24 (0x060) | `bank_org<<24 \| rd2wr_s<<16 \| max_rd_sync<<8 \| max_wr_sync`: bank_org = 0 (BG) or 2 (16B and also 8B), rd2wr_s = `max(dt+0x2b4, G)`, max_rd_sync = `bl_max + RL + dt+0x290`, max_wr_sync = `bl_max + WL + dt+0x290` |
| 28 | DRAMSET1TMG25 (0x064) | `(bl_min + WL + nWR + 1)<<8 \| (bl_min + nRBTP)` |
| 29 | DRAMSET1TMG30 (0x078) | 0x000c0c15 (constant) |
| 30 | RFSHSET1TMG2 (0x608) | `dt+0x23c<<24 \| dt+0x170<<16` (t_pbr2act, t_pbr2pbr) |
| 31 | DFITMG0 (0x580) | 2:1: `0x07000200 \| RL<<17 \| (2*WL - 2)`; 4:1: `0x07000400 \| RL<<18 \| (4*WL - 2)`. So dfi_t_ctrl_delay = 7, dfi_t_rddata_en = CKR*RL, dfi_tphy_wrdata = CKR, dfi_tphy_wrlat = CKR*WL - 2 |
| 32 | DFITMG4 (0x590) | 2:1: `tWCKENL_RD<<25 \| tWCKENL_WR<<17 \| tWCKENL_FS<<9`; 4:1: shifts 26 / 18 / 10 (values times CKR, in WCK cycles). dfi_twck_dis = 0 |
| 33 | ZQSET1TMG0 (0x800) | `dt+0x19c<<16 \| (dt+0x298 + 10)` |

Then (LP5) the MR bytes of table 1.4 are stored and dt+0x154 gets bit 4 set.

The gap terms G and H (code 87154-871c4):

```
a = rec.b12; if a > 7: a = -(a & 7)            # sign-magnitude: 0xc -> -4, 0xb -> -3
x = rec.b13 + a + 7
CKR 2:1: g = x >> 1; h = (a < 0) ? (a - 2) / 2 : 0     # signed division, truncating
CKR 4:1: g = x >> 2; h = (a < 0) ? (a - 6) / 4 : 0
G = g - WL + RL + bl_max
H = max(WL + bl_min - RL + 1 - h, 0)
```

Point 1: a = -4, x = 8, g = 4, h = -3, G = 12, H = 4. Point 2: a = -3, x = 11, g = 2, h = -2, G = 14, H = 0.
rec.b12 / b13 are also the PHY's ctrl_readadj / CAL_CON2[19:16], so G and H add the PHY read path adjustment to
the JEDEC turnaround. At both points rd2wr is the JEDEC value only when it exceeds G (point 2: 18 > 14).

LPDDR5 does not write INITMR0..3, DFITMG1, DFITMG5, DFILPTMG0, DFIUPDTMG1, RFSHSET1TMG4, PERF*, SCHEDTMG0,
PWRTMG (8a404 writes PWRTMG = 0xd) or DQSOSCCTL0 here.
LP4 path (86d1c-87044, also INITMR0..3, RANKTMG0 = 0x808): "LP4 branch, skipped".

rd2wr (dt+0x50) from 8f120 (90094-90104), `o` = tc+0x50 (DQ ODT on), `q` = dt+0x278, `p` = dt+0x270:

```
BG:  o != 0: x = RL + bl_max + q + p - (RD(1.5ns) + ODTLon); rd2wr = x + 1;
             if NT-ODT and !wecc and !tc94: rd2wr = x + 2
     o == 0: rd2wr = q - WL + RL + bl_max
     rd2wr_s = rd2wr + bl_min - bl_max;  if wecc: rd2wr += 1
16B: o != 0: x = RL + bl + q + p - ODTLon + 1 - RD(1.5ns); rd2wr = x;
             if tc7c and NT-ODT and !wecc and !tc94: rd2wr = x + 2 (2:1) or x + 1 (4:1)
     o == 0: rd2wr = q - WL + RL + bl
     rd2wr_s = rd2wr;  if wecc: rd2wr += 1
```

### 3.4 Rank-to-rank gaps (8f120, 90108-90344)

`w7`, `w8`: CKR 2:1: w7 = tc84, w8 = (tc84 == 3) ? 4 : 2. CKR 4:1: w7 = (tc84 != 0), w8 = (tc84 == 3) + 1.
`w11`: 2:1: tc90 + 1; 4:1: (tc90 == 2) ? 2 : 1. `ecc` = wecc or recc.

WCK always on (tc+0x78 = 1), DQ ODT off (point 1):

```
dt+0x2a8 = bl_min + 1
dt+0x2a4 = 4/CKR + bl_min + 1 + w8
dt+0x2ac = q - WL + bl_min + RL + w7      (+ w7 again if ecc)
dt+0x2b0 = 1 - RL + bl_min + WL           (+ w8 if ecc)
```

WCK always on, DQ ODT on, no NT-ODT:

```
dt+0x2a8 = ODTLoff + cyc(3.5) - ODTLon
dt+0x2a4 = 4/CKR + w8 + bl_min + 1
dt+0x2ac = RL + q - (ODTLon + RD(1.5ns)) + 1     (+ w7 if ecc)
dt+0x2b0 = ODTLoff + cyc(3.5) - RL               (+ w8 if ecc)
```

WCK always on, DQ ODT on, NT-ODT on:

```
dt+0x2a4 = dt+0xb0 - dt+0xb4
dt+0x2a8 = ODTLoff + cyc(3.5) - ODTLon
dt+0x2ac = RL + bl_min + q + 1 - (ODTLon + RD(1.5ns)) + w7
dt+0x2b0 = ODTLoff + cyc(3.5) - RL + w8          (the + w7 / + w8 are skipped when tc94 != 0 and no ecc)
```

WCK not always on (point 2), `A = bl_max + RL + w11`, `C = bl_max + WL`:

```
DQ ODT on:  dt+0x2a4 = A - tWCKENL_RD
            dt+0x2a8 = C + max(cyc(3.5), w11) - tWCKENL_WR
            dt+0x2ac = A - min(ODTLon + RD(1.5ns), tWCKENL_WR)
            dt+0x2b0 = C + max(cyc(3.5), w11) - tWCKENL_RD
DQ ODT off: dt+0x2a4 = A - tWCKENL_RD;  dt+0x2a8 = C + w11 - tWCKENL_WR
            dt+0x2ac = A - tWCKENL_WR;  dt+0x2b0 = C + w11 - tWCKENL_RD
```

Finally dt+0x1d4 = dt+0x44.

### 3.5 875d0 `config_pctl_regs_init(di, ch, sp, flag)` : static controller registers

x23 = ctl base, x19 = base + 0x10000. `div = sp+0xd8 / 24` (the init runs with the PLL bypassed at 24 MHz, so
the init timers are scaled from `freq` down to 24 MHz).

1. 86b14(di, ch, sp, 0).
2. Non-LP5 only: ZQCTL0 |= 0x20000000 (unless flag != 0 and sp+0x10 != 0). LP5: skipped.
3. MSTR0 (0x10000) = `(rank == 2 ? 0x03000000 : 0x01000000) | (BL == 16 ? 0x00080000 : 0x00040000) |
   (bw == 0 ? 0x1000 : 0) | type` with type = 8 for LP5 (2 for LP4/LP4X). Trace: 0x03080008. Any other type:
   prints "config_pctl_regs_init-4312: DRAM type unsupported!" and still writes.
4. RFSHMOD0 (0x10200) = di+0x9c ? (LP5 ? 0x10f : 0x136) : 0.
5. ZQCTL2 (0x10288) = 1. DFIUPD0 (0x10508) = 0x80008000.
6. DBICTL (0x10c94) = `1 | (rdbi ? 4 : 0) | (wdbi ? 2 : 0)`.
7. INITTMG0 (0x10d00) = `(((dt+0x14 / div + 0x3ff) >> 10) + 1) << 16 | (((dt+0x0c / div + 0x3ff) >> 10) + 1)`
   (0x00020019 at 528, 0x0002000d at 2736). INITTMG1 (0x10d04) = `(((dt+0x18 / div + 0x3ff) >> 10) + 1) << 16`.
8. SCHED0 (0x10380): RMW bit 2 = bit 3 of global info word 5 (0); LP5: then bits 14:8 = 0x1f.
   LP5: SCHED1 (0x10384) bits 15:12 = 3; SCHED3 (0x1038c) bits 15:8 = 2, then bits 7:0 = 0x10.
9. Register 0x10394 (not in the TRM list): clear bits 29:28. RANKCTL (0x10c90): bits 23:12 = 0x00f.
   HWLPCTL (0x10184) |= 1. DFILPCFG0 (0x10500) = `(old & 0xffeefeee) | 0x00100011`. CLKGATECTL (0x1018c) = 0.
   DFIMISC (0x10510) |= 4.
10. If di+0x98: DERATECTL1 (0x10104) = 1, DERATECTL2 (0x10108) = 1, DERATECTL6 (0x10118) |= 1.
11. DFIPHYMSTR (0x10518) |= 1. ZQSET1TMG1 of all four sets (0x804 + n*0x100000): bits 19:0 = 0xf0000.
    DFIMISC |= 4 again.
12. If flag != 0: tail call to 8d364(di, ch, 92ff0) (inside the "perf info" code, not in this group).

No waits and no SWCTL handling here; the caller (8a404) does that.

### 3.6 839d0 `set_refresh_by_density(ctl, fsp, cap, dramtype, freq, mode)`

1. `size = max(81df8(cap, 0), 81df8(cap, 1))` (bytes per rank; second only with 2 ranks).
   `n = size >> (20 + bw - dbw)`; mode 1: `n *= 2`; mode 2: `n = 0x1000`.
2. LP5: `ck = TMGCFG[fsp] bit 0 ? freq/4 : freq/2`. Class by n:

   | n | tRFCab | tRFCpb | tpbR2pbR |
   |---|---|---|---|
   | <= 0x100 | 130 | 60 | 60 |
   | <= 0x200 | 180 | 90 | 90 |
   | <= 0x400 | 210 | 120 | 90 |
   | <= 0x800 | 280 | 140 | 90 |
   | > 0x800 | 380 | 190 | 90 |

   tpbR2pbR is 120 instead of 90 when the global at 95f60 is 1 (message "tpbr2pbr 120ns" in 8ac70).
   LP4 classes: skipped.
3. `rfc = RFSHMOD0 bit 8 ? cyc(tRFCpb) : cyc(tRFCab)`; `xsr = ((tRFCab + 7)*ck + ck/2 + 999) / 1000`, at least 2.
4. SWCTL = 0; RFSHSET1TMG1[fsp] bits 11:0 = rfc; DRAMSET1TMG14[fsp] bits **7:0** = xsr; RFSHSET1TMG2[fsp] bits
   23:16 = cyc(tpbR2pbR); then 839b8 (SWCTL = 1, wait SWSTAT).

   Only 8 bits of t_xsr are replaced, so bit 8 of the earlier value survives: trace line 3257 writes 0x00080195
   (old 0x10a, new xsr 0x95). Harmless (longer than needed), but our code should write the whole field.
   Trace lines 3256-3258: 0x53, 0x00080195, 0x063e0000 = class "<= 0x400" at ck = 684.

### 3.7 868b0 `save_cap_and_refresh(di, sp)`

1. For each channel index in di+0x88 / di+0x8c: unused (0xf) -> `w |= 0xffff8000`; else read MR8 with
   83c40(ctl, 1, 0, 8, dramtype) and build `w |= dbw << (ch + 12) | (rank - 1) << ch`, plus bit `ch + 8` when
   `cs1_row - 1 == cs0_row` and bit `ch + 4` when `cs0_row == cs1_row + 1`; `m |= MR8 << (8*ch)`. `w` starts as
   `dramtype << 27`. Store w to `[di+0x78] + 0x48`, m to `[di+0x78] + 0x4c`.
2. For each present channel with col != 0: 82180 builds OS_REG2/3; channels 0/1 share one pair written to
   PMU1_GRF +0x208 / +0x20c (and 0 to +0x210 / +0x214); channels 2/3 would use +0x210 / +0x214.
   Trace lines 3251-3254, 3267-3270: 0x26026208 = 0x3bf63bf6, 0x2602620c = 0x30001005.
3. 81df8 twice (result unused), 8dedc (empty), 839d0(ctl, 0, cap, dramtype, sp+0xd8, di+0xac).
4. If di+0x98: DERATECTL0 (0x10100) |= 1. Then 8dbb8(di, ch, sp).

### 3.8 82180 `sdram_org_config(cap, base, &os_reg2, &os_reg3, channel)`

Same as U-Boot `sdram_org_config()`: encodes dramtype (bits 15:13 of reg2 and 13:12 of reg3), channel count,
row_3_4, rank, col, bk, bw, dbw, cs0/cs1 rows (with the extended bits in reg3) and version 3 (reg3 bits 29:28)
into the two Rockchip OS registers. It writes no DDR register (the brief's "address map writer" is 8215c below).

### 3.9 8215c `copy_words(dst, src, len)`

Copies `len / 4` 32-bit words from `src` to `dst`. 8a404 uses it to copy the address map table to
ADDRMAP3..ADDRMAP11 (ctl + 0x3000c, trace lines 1134-1142). The table itself is built outside this group.

### 3.10 81df8 `sdram_get_cs_cap(cap, cs, dramtype)` -> bytes

`shift = bw + col + bk + (dramtype == 0 ? (dbw == 0) + 1 : 0)`; size of cs n = `1 << (shift + csn_row)` (cs1 only
if rank > 1, cs2/3 only if rank == 4); returns the size of rank `cs`, or the sum of all when `cs > 3`.
The rest of the map entry "81df8" is three more functions reached by tail calls: 81db8 (print type and "MHz"),
81ebc (print "BW= Col= Bk= ... Size=...MB", applies the 3/4 row factor), 820f0 (print "channel[n]" then 81ebc).

### 3.11 Small ones

- 88578(x, ch, sp): tail call 820f0(ch, ch == 0, cap(ch), sp+0xd8, 0): prints the channel's geometry.
- 82618(dst, src, len, tag): writes a 16-byte header {len, tag, 0, 0} then copies `len` bytes of src to dst+16.
- 82658(): builds a 0x128-byte record with the string "ddr-v1.15-b56024d209" at +4 and stores it as ATAG
  0x5441005a through 81b70.
- 826a8(di): `fsp = MSTR2 & 3`; writes PMU1_GRF + 0x218 = `TMGCFG[fsp] bit 0 | (PHY0 CAL_CON0 bit 15) << 1`
  (frequency ratio and bank organisation for later stages). Trace line 3283: 0x26026218 = 1.
- 82e1c(dramtype): pointer to lp4_info / lp4x_info / lp5_info (1.7), 0 and "unsupported dram type" otherwise.
- 84950(dramtype, freq): per-frequency record (1.8).

## 4. PHY functions

### 4.1 87914 `set_phy_clkmode(di, ch, sp, slot)`

LP5: value = `(CKR 2:1 ? 0xa : 0xc) | rec.b18 << 4`; other types: 9. Written to CLKMODE_CON (0xa94) for slot 0,
DVFS0_CLKMODE_CON (0xbf0) for slot 1, DVFS1_CLKMODE_CON (0xbf4) for slot 2. Bits 2:0 = 2 (MC:CK:WCK 1:1:2) or
4 (1:1:4), bit 3 = DLL 2x clock, bit 4 = ctrl_phy_dll_2x. Trace: 0x1a at 528, 0x0c at 2736.

### 4.2 8823c `phy_cfg(di, ch, sp, phase, arg)`

- phase == 1: 87914(di, ch, sp, 0); GNR_CON0 = `(old & 0xfcf7ffff) | (LP5 ? 0x02080000 : 0)` (trace 0x46085011).
- else: 879a8(di, ch, sp, 0, 0, arg); RANK1_CON0 (0xa1c) bit 18 (per_rank_rl_enable) cleared.

### 4.3 879a8 `set_phy_timing(di, ch, sp, slot, fsp, flag)`

x19 = PHY base, x26 = ctl base, `ck` as in section 0, rec = 84950, `e` = row of the WCK2CK table (2.3).
Register per slot: slot 0 = live register, slot 1 = DVFS0 shadow, slot 2 = DVFS1 shadow.

| # | Register slot 0 / 1 / 2 | Value (LPDDR5) | pt 1 | pt 2 |
|---|---|---|---|---|
| 1 | SCHD_TIME_CON0 0xa2c / 0xa3c / 0xa4c | `tMRW<<18 \| tMRR<<14 \| t<<6 \| WL`, tMRW = dt+0x280, tMRR = dt+0xa0, `t = (6*ck + ck*117/1000 + 999)/1000` (phy_t_rddata_en = 6.117 ns in CK) | 0x00160084 | 0x001d0148 |
| 2 | SCHD_TIME_CON1 0xa30 / 0xa40 / 0xa50 | `0x67c00000 \| tRCD<<14 \| rd2pre<<8 \| bl` (tNOP = 6, tWTR = 0x1f, tRTP field = dt+0x38, tCCD = dt+0x48) | 0x67c14404 | 0x67c34604 |
| 3 | SCHD_TIME_CON2 0xa34 / 0xa44 / 0xa54 | `0x03c00000 \| tRPab<<13 \| tMRD<<6` (tURTW = 0x1e) | 0x03c0c140 | 0x03c1e280 |
| 4 | WCK2CKSYNC_CON1 0xae0 / 0xae4 / 0xae8 | `e[3]<<28 \| e[5]<<24 \| e[4]<<16 \| e[1]<<8 \| e[2]`; 0 if no row matches | 0x02000000 | 0x2430064c |
| 5 | WCK2CKSYNC_CON0 0xadc / 0xaf4 / 0xaf8 | `e[1] == 0` (1 = WCK always driven by MC) | 1 | 0 |
| 6 | SCHD_CMD_CON0 0xa70 / 0xa48 / 0xa58 | RMW bit 0 = `e[1] != 0` | 0 | 1 |
| 7 | MR block byte 0x102 | `|= 0x40` (in RAM) | | |
| 8 | LP5_MR_OP0 0xa88 | `MR16<<24 \| MR12<<16 \| MR11<<8 \| MR10` from block bytes 0x105, 0x101, 0x100, 0xff | 0x00500008 | 0x00343699 |
| 9 | LP5_MR_OP1 0xa8c | `MR18<<8 \| MR17` (bytes 0x107, 0x106) | 0x9016 | 0x0b86 |
| 10 | LP5_MR_OP2 0xe34 / 0xe38 / 0xe3c | `MR3<<24 \| MR2<<16 \| MR3<<8 \| MR2` (bytes 0xfe, 0xfd) | 0x16111611 | 0x06990699 |

Slot 0 only, in this order:

| # | Register | Value | pt 1 | pt 2 |
|---|---|---|---|---|
| 11 | SCHD_TIME_CON3 0xa38 | `bl << 4` (tBL_divn); 0x80 for LP4 | 0x40 | 0x40 |
| 12 | GNR_CON0 0x000 | RMW `(old & 0xffffc0c0) \| (BL == 16 ? 0x1000 : 0x2000) \| RL` | 0x46085008 | 0x46085010 |
| 13 | RANK1_CON0 0xa1c | RMW bits 5:0 = RL | 0x00020808 | 0x00020810 |
| 14 | GNR_CON0 | LP5: clear bit 14 | 0x46081008 | 0x46081010 |
| 15 | DVFS_CON 0x0b8 | RMW bits 11:0 = freq | 0x2210 | 0x2ab0 |
| 16 | MDLL_CON0 0x0b0 | RMW `(old & 0xfff800fe) \| 0x2ef00 \| rec.b0` | 0x2002ef7f | 0x2002ef7e |
| 17 | CAL_CON0 0x004 | RMW bits 29:28 = `{rank > 1 ? rec.b3 & 1 : 0, flag ? rec.b4 & 1 : 1}` | 0x789606c0 | 0x789606c0 |
| 18 | CAL_CON0 | LP5: bit 15 = (tc+0x6c != 0), i.e. 1 = 16B mode | 0x789686c0 | 0x789606c0 |
| 19 | CAL_CON2 0x00c | `b9<<31 \| b2<<30 \| b8<<29 \| b6<<24 \| b5<<20 \| b13<<16 \| b12<<12` (plain write; LP4 adds 0x300) | 0x03a5c000 | 0x85a7b000 |
| 20 | GNR_CON0 | RMW `(old & 0xfbff7fbf) \| b14<<26 \| b10<<15 \| b7<<6` | 0x42081008 | 0x46081010 |
| 21 | LP_CON0 0x018 | RMW `(old & 0xfff3b9bc) \| b11 \| 0xc4740` (LP4: 0xc4440) | 0x000c4740 | 0x000c4740 |
| 22 | CAL_CON3 0x010 | RMW bit 11 = b15 | 0xfc7f9000 | 0xfc7f9800 |
| 23 | TESTIRCV_CON0 0x400 | RMW bits 7:0 = `b16 \| b16<<4` | 0x00080000 | 0x00080033 |
| 24 | CAL_CON1 0x008 | LP5: RMW bits 15:14 = b19 | 0x20142001 | 0x2014a001 |

Slot 1 / 2 (`k` = 0 / 4), the DVFS shadow copies:

- DVFSn_SCHD_TIME_CON3 (0xa48 / 0xa58): bits 28:23 = bl (8 for LP4).
- DVFSn_CON1 (0xc4 + k) = `b1<<31 | b0<<30 | 0x30800000`.
- DVFSn_CON0 (0xbc + k) = `freq<<20 | RL<<14 | b10<<13 | b9<<12 | cal29<<11 | cal28<<10 | b15<<8 | (old & 0xff)`,
  then LP5: `(v & 0xffffff9e) | b19<<5 | (tc+0x6c != 0)`.
- DVFSn_CON2 (0xcc + k) = `b7<<31 | b14<<30 | b2<<29 | b11<<24 | 0x60000 | b8<<16 | b6<<12 | b5<<8 | b13<<4 | b12`.
- DVFSn_CON6 (0xa00 + k): bits 7:0 = `b16 | b16<<4`.

The `fsp` argument is only used by the LP4 path (reads INITMR of that set into LP4_MR_OP0/1). No waits.

### 4.4 849c8 `set_drive_odt_vref(di, ch, sp, fsp, slot, use_trained)`

Inputs: info = lp5_info, rec, freq = sp+0xd8. Resistances are in ohm, code = `240 / ohm`.

1. `odt_on = freq > info[6] & 0xfff`. Drive word = odt_on ? info[3] : info[4]: PHY DQ = byte 0, PHY CA = byte 1,
   PHY CK = byte 2. DRAM DQ ODT `dq_odt` = odt_on ? info[5] byte 0 : 0.
2. rec.b2 != 0: DRAM drive = info[4] byte 3, PHY ODT = 0. rec.b2 == 0: DRAM drive = info[3] byte 3, PHY ODT =
   `(info[5] >> 8) & 0x3ff` (40). (So the PHY ODT is on in every band of this build, also at 528 MHz.)
3. CA ODT = `freq > info[9] & 0xfff` ? `(info[5] >> 18) & 0xff` : 0.
4. PHY vref (1/1000): PHY ODT on: `info[11] & 0x3ff` (241), or sp+0x190+16*ch when use_trained and non-zero;
   PHY ODT off: `info[12] & 0x3ff` (500). Clamp to 106..638, store at sp+0x180+4*ch.
5. LP5: `freq > (info[9] >> 12) & 0xfff` -> WCK ODT = info[9] byte 3 (40), doubled when 2 ranks, clamped to
   40..240, code = 240 / value (3 for 2 ranks). NT-ODT = info byte 0x2b when DQ ODT is on (0 here). With 2 ranks
   and NT-ODT != 0 the DQ ODT and PHY ODT values are replaced by `a*nt/(nt - a)` (parallel combination).
6. sp+0xec = `(240/CK drive - 1) & 7`, sp+0xf0 = same for CA, sp+0xf4 = same for DQ (7 for 30 ohm);
   sp+0xf8 = PHY ODT code `(240/odt) & 7` (6 for 40 ohm) or 0.
7. PDDS code = 240 / clamp(DRAM drive, 40..240) (6). DQ ODT code = 240 / max(dq_odt, 40) or 0. CA ODT code same.
8. PHY vref index = first i with `vref <= phy_vref_tab[i]`; stored back at sp+0x180+4*ch.
9. slot 0:
   - ZQ_CON0 (0x3c8) = `(old & 0x08ffffff) | ca<<28 | ca<<24` (LP4 also sets bit 31). Trace 0x7f807404.
   - ZQ_CON3 (0x3d4) = `(old & 0xffc0c0c0) | ck<<19 | ck<<16 | dq<<11 | dq<<8 | dq<<3 | dq`. Trace 0x003f3f3f.
   - ZQ_CON5 (0x3dc) |= 0x073f0000. Trace 0x073f003f.
   - ZQ_CON6 (0x3e0) = `(old & 0xffffc7c7) | odt<<11 | odt<<3`; then PHY ODT on: clear bits 9 and 1 and clear
     CAL_CON2 (0xc) bit 30; PHY ODT off: set bits 9 and 1 and set CAL_CON2 bit 30. Trace 0x3131, CAL_CON2
     0x02001300.
   - ZQ_CON9 (0x3ec) = `(old & 0xffffc0c0) | idx<<8 | idx`. Trace 0x1010 (241 -> index 16).

   slot 1 / 2 (`k` = 0 / 4): DVFSn_CON3 (0xd4 + k) = `idx<<26 | idx<<20 | ca<<15 | ca<<12 | dq<<9 | dq<<6 |
   dq<<3 | dq`; DVFSn_CON4 (0xdc + k) bits 21:16 = `odt<<3 | odt`; DVFSn_CON6 (0xa00 + k) bits 21:16 =
   `ck<<3 | ck`; ZQ_CON6 bits 9, 1 as above; DVFSn_CON2 (0xcc + k) bit 29 = PHY ODT off.
10. DQS vref index = 8df64(idx, sp+0x1b0+8*ch): index of that value in phy_vref_tab, or `idx` when it is 0.
    Stored at sp+0x188+4*ch. TESTILP5_DQS0 (0xb48) and TESTILP5_DQS1 (0xb4c): RMW `(old & 0xffff03f7) |
    idx<<10`. Trace 0x000141e0.
11. DRAM vref (1/1000): CA = bits 29:20 of info[11] (freq > CA ODT freq) or info[12]; DQ = bits 19:10 of
    info[11] (DQ ODT on; or sp+0x194+16*ch when use_trained and non-zero) or of info[12].
    82d44 converts: LP5 code = `(clamp(v, 100, 735) - 100) / 5` (500 -> 0x50, 360 -> 0x34, 250 -> 0x1e).
12. LP5, MR block: byte 0x101 = CA code, 0x103 = 0x104 = DQ code; MR3 (0xfe) = `(old & ~7) | PDDS`;
    MR11 (0x100) = `dq_odt_code | ca_odt_code<<4 | (NT-ODT ? 8 : 0)`;
    MR17 (0x106) = `soc_odt | (info[10] bit16)<<3 | (bit17)<<4 | (bit18)<<5 | (CA ODT off ? 0x10 : 0) |
    (byte mode ? 0x80 : 0)` with soc_odt = 240 / max(PHY ODT ohm, 40) (if the PHY ODT is 0 and DQ ODT is off, the
    DRAM drive value is used instead);
    MR18 (0x107) = `(old & ~7) | wck_odt_code`; MR41 (0x10a) = `(old & 0x1f) | nt_code<<5`; MR25 (0x109) |= 0x30.
    LP4: writes INITMR1..3 under SWCTL instead ("LP4 branch, skipped").

No waits. A null info pointer returns immediately.

### 4.5 883c8 `write_lp5_mrs(ctl, ch, sp)` (LP5 mode register writes from the block)

83974(ctl, rank mask, MR, value) in this order: MR1, MR2, MR3, MR10 (both ranks); MR11 rank 0 = byte 0x100,
rank 1 = byte & 0x8f (CA ODT off on rank 1); MR12 both; if byte mode (dbw == 0) MR12 again with bit 7 set
(upper-byte select); MR13, MR14, MR15 both; MR17 rank 0 = byte 0x106, rank 1 = byte | 0x28; MR18, MR20, MR25,
MR41 both. Matches the traced values (MR17 = 16 / 3e).

### 4.6 882c4 `write_lp4_mrs(ctl, fsp, dramtype)`

LP4 only: MR3, MR1, MR2, MR11, MR12, MR22, MR14 taken from INITMR1/0/2/3 of register set `fsp`.
"LP4 branch, skipped".

### 4.7 848ac `phy_sched_train(di, ch, mode)` -> 0 / -1

CAL_RD_PATTERN_CON0 (0xac) = 0xeeee5555; OP_CODE_RDC (0xa7c) = 0x5555eeee; SCHD_TRAIN_CON0 (0xa24): set bit 4;
bits 11:10 = `1 << mode` (mode 3 -> 3); set bit 0; **wait for bit 1**; clear bit 0; clear bits 11:10; clear bit
4. Returns -1 if `GT_FSM_STATUS_CON1 (0x594) & 0x0c0c0000` is non-zero. No timeout. Called from 859bc.

### 4.8 82704 `sw_wr_deskew(write, *val, rank, idx, ch)` (accessor used by the eye scan)

PHY base from `dram_info`. `unit` = global at 95f64, halved when the DLL bit (MDLL_CON0 bit 0, or bit
30 of the active DVFSn_CON1 when DVFS_CON[31:30] != 0) is clear. Fine register: idx 0..15 ->
SW_WR_DESKEWC_CS0_CON(idx % 8) (0x880 + 4*(idx % 8)), 10-bit field at bit `16*(idx / 8)`; idx 0x28 ->
SW_DM_DESKEWC_CS0_CON0 (0x8a0) bit 0; other idx > 0x1f -> 0x8a0 bit 16; rank 1 adds 0x60. Coarse register:
SW_WR_BYTE0_CYC_CS0_CODE (0xdd0; +4 for byte 1; +8 for rank 1), 3-bit field at `3*(idx % 8)` (bit 24 for the DM
entries). Read: `*val = coarse*unit + fine`. Write: `coarse = val / unit`, `fine = val % unit`.

### 4.9 Helpers used above

- 82d44(&permille, dramtype) -> vref code. LP4: clamp 100..420, `(v-100)/4` or `((v-220)/4) | 0x40` above 300;
  LP4X: clamp 150..629, step 6; LP5: clamp 100..735, `(v-100)/5`. The value is rounded down in place.
- 8df64(flag, permille) -> index into phy_vref_tab (clamp 106..638); returns its third argument unchanged when
  either of the first two is 0.

## 5. Open points

1. `[di+0x78] + 0x48 / +0x4c` (868b0): which register block this is. A watchpoint trace of that call, or reading
   di+0x78 (0x3ff97108) at run time, settles it.
2. Controller register 0x10394 (bits 29:28 cleared, value 0x04040208) is not in the TRM list. Unknown meaning.
3. Rank-gap branches not exercised by the two traced points: WCK always on with DQ ODT on (cannot happen with
   this parameter block: WCK always on only for freq <= 533, ODT only above 800), any NT-ODT case, link ECC, DBI,
   8B mode, BL32. The formulas for those are read from the code only.
4. Frequencies between 534 and 1600 (F1 = 534, F2 = 1320 in lp5_info): CKR 2:1, 16B, WCK not always on,
   ODT on above 800. A trace of "change to F1/F2" would check the 2:1 forms of DFITMG4 and of the "WCK not always
   on" gaps. F3 = 1968 uses 4:1 like point 2.
   The full trace has these changes (from its lines 21343, 22309 and 23239), but the model was compared with
   it at 528 and 2736 MHz only.
5. Latency table columns 9-11, 15, 16 and nWR columns 4, 5 are not read by any function in this group; names
   are guesses.
6. Meaning of the individual per-frequency record bytes b3..b8, b11, b14..b17 inside the PHY (CAL_CON0/2,
   GNR_CON0, LP_CON0, TESTIRCV) is only known as far as the TRM names the target bits.
7. MR13 = 0x50 (bits 6 and 4) and MR25 = 0xb0: the code ORs constants; the reason for each bit was not derived.
8. di+0xac (density mode), di+0xb4 and the global at 95f60 ("tpbr2pbr 120ns") are set outside this group
   (8ac70).
9. tc density is hard-wired to 0xc0000000 per rank for the first calculation, so tRFCab starts at 380 ns and
   839d0 corrects it after detection. Whether 88598 is called again with real densities was not checked.

## Appendix A: Python model of 88598 + 8f120 + 86b14 (LPDDR5)

The model written for this analysis is `tools/lp5model.py`: its `calc(freq, bytemode)` is the calculation
of 88598, 8f120 and 86b14 described in section 3, with the three `SCHD_TIME_CON*` values of section 4.3, for
the settings this project uses: no data bus inversion, no link ECC, burst length 16, per-bank refresh,
temperature derating, CKR 2:1 up to 3200 Mbps and 4:1 above. Of the tables of sections 1.8 and 2.1 to 2.3 and
the board parameters of section 1.7 it carries the values those settings need, so it runs without the
trainer's binary. The first version, which stood here, read the tables out of the binary and reproduced all 30
traced values at both points.

- `python3 tools/lp5model.py [FREQ[x8] ...]` prints the latencies and register values the model computes for
  the given points. It compares nothing.
- `python3 tools/gen_point.py check`, run on every build, does the comparing. The per-frequency controller
  registers are compared with the two full traces in `traces/`, in each of their six passes: 528 MHz with the
  latencies of 16-bit dies, then 2736, 534, 1320, 1968 and 2736 MHz, in byte mode on the 8 GB board and with
  16-bit dies on the ROCK 4D. The PHY, mode register and PLL values, among them the model's `SCHD_TIME_CON*`,
  MR1 and MR2, are compared at 528 and 2736 MHz.

Not modelled: NT-ODT latencies (dt+0xb0/0xb4 are computed but only the common cases were checked).

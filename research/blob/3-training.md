# Group 3: the training functions (ddr-v1.15-b56024d209)

Written 2026-12-26. Read-only analysis of the disassembly, checked against
`traces/blob-v1.15-writes-to-mrr53.txt` (line numbers are lines of that file). Addresses are
`0x3ffXXXXX`, written as the last five hex digits. PHY register names are the TRM names (`tools/trm.py`), offsets
are from the PHY base (`0x2a020000` ch0, `0x2a030000` ch1). "resync" means the helper `82870` (pulse
`OFFSETD_CON0` bit 24). LPDDR4/4X branches are only marked.

## 0. Main findings

1. `859bc` is one routine with a 5-bit step mask. Steps always run in this fixed order:
   bit 0 command bus training, bit 1 gate training, bit 2 write leveling (WCK2CK), bit 4 read training
   (with the `ttot` read-latency sweep in front), bit 3 write training.
2. **No caller ever sets mask bits 0, 1 or 2.** All 15 call sites pass `0x08`, `0x10` or `0x18`. So this
   build never runs command bus training (`84564`), gate training (`848ac`) or write leveling. The code is
   present but dead. Only read training, write training and the PRBS step (`85214`) run.
3. The PHY does each training itself. Software only writes patterns, sets an enable bit plus a rank mask in
   `SCHD_TRAIN_CON0` (0xa24), sets bit 0 (`phy_train_en`), waits for bit 1 (`phy_train_done`), clears the bits and
   reads fail flags.
4. Read and write training can be started on one channel and collected later (mode 0 = start, 1 = collect), so
   `88da0` trains both channels at the same time.
5. Below 800 MHz (value of `*params->0x130`) read training is skipped completely; the sweep then uses a mode
   register read of MR12 as its pass test. At or below 532 write training runs in the PHY's "DVFS" mode and
   software computes centre = edge + half a unit and writes it to the `SW_WR_*` registers for both ranks.
6. `8c294` is the vref and receiver tuning pass. Order per channel: RX vref sweep, RX DQS vref sweep, TX vref
   sweep (MR14/MR15), "DQ roc", "DQ rds", "DQS roc", final read+write training per rank, final PRBS.

## 1. Data used by the group

### 1.1 `dram_info` (0x3ff97090, 184 bytes), filled by `8e664`

| Offset | Value | Meaning |
|---|---|---|
| 0x00 / 0x20 | 0x28000000 / 0x29000000 | controller base, ch0 / ch1 |
| 0x08 / 0x28 | 0x2a020000 / 0x2a030000 | PHY base |
| 0x10 / 0x30 | 0x2a060000 / 0x2a070000 | per-channel block saved by `8dccc` (regs +0, +0xc); not identified |
| 0x18 / 0x38 | 0x27228000 / 0x27230000 | DDR0CRU / DDR1CRU |
| 0x40 | 0x26026000 | PMU1_GRF |
| 0x48 | 0x27200000 | CRU |
| 0x50 | 0x26014000 | not identified |
| 0x58 | 0x26004000 | not identified |
| 0x70 | 0x27360000 | not identified (used by `82e88`) |
| 0x78 | 0x26024000 | PMU0_GRF |
| 0x80 | 0x26012000 | DDR_GRF |
| 0x88, 0x8c | u32 | channel list; 0xf = no channel |
| 0xa0 | u32 | 1 = print training results and mode registers (debug print flag) |
| 0xa8 | u32 | flag tested by `82e88` |

Each channel entry is 0x20 bytes: `entry = dram_info + ch*0x20`.

### 1.2 `sdram_params` (0x3ff97148 `sdram_params_g`, 464 bytes)

| Offset | Width | Meaning |
|---|---|---|
| ch*0x6c + 0x00 | u32 | number of ranks on the channel (1 or 2) |
| 0xd8 | u32 | frequency value ("MHz" as printed, 2736 at the end on this board) |
| 0xdc | u32 | memory type (7, 8, 9) |
| ch*0x14 + 0xfd | u8 | MR2 shadow (printed by `83c9c`) |
| ch*0x14 + 0xff | u8 | MR10 shadow |
| ch*0x14 + 0x101 | u8 | MR12 shadow; expected value in the sweep (0x50 on this board) |
| ch*0x14 + 0x103 | u8 | MR14 shadow (TX vref code) |
| ch*0x14 + 0x104 | u8 | MR15 shadow |
| ch*0x14 + 0x107 | u8 | MR18 shadow |
| 0x128 | ptr | timing/config struct; `[0x2c]` a frequency, `[0x68]` compared with 0x80 (see 1.5) |
| 0x130 | ptr | timing struct; `[0]` frequency used for all thresholds, `[0x44]`, `[0x1f4]` LP4 only |
| ch*0x10 + 0x190 | u32 | RX vref result, rank 0, in 0.1 % |
| ch*0x10 + 0x194 | u32 | TX vref result, rank 0, in 0.1 % |
| ch*0x10 + 0x198 | u32 | RX vref, rank 1 (copy of rank 0) |
| ch*0x10 + 0x19c | u32 | TX vref result, rank 1 (printed, not applied) |
| ch*8 + 0x1b0 | 2 x u32 | RX DQS vref result (same value twice) |
| ch*4 + 0x178 | u32 | DLL initial lock value saved by `8ac70` |
| ch*0x20 + 0x138..0x154 | u32 | low-power state saved by `8dccc` |

The byte shadow at `ch*0x14 + 0xfc..` looks like an ordered list MR1, MR2, MR3, MR10, MR11, MR12, MR13, MR14,
MR15, MR16, MR17, MR18 (guess from the four known positions).

### 1.3 Tables in the binary

- `phy_vref_tab`, 0x3ff93e88, 64 x u16: the vref in 0.1 % for the PHY vref codes 0..63, rising from 106 to 638
  (`2-ctl-phy-config.md` section 2.4).
- Parameter index header at 0x3ff92ff0 (Rockchip "sdram head info": tag 0x12345678, version 6, then
  {offset in words, size in words} pairs from byte 8). Present: global (8 words), lp4, lp4x and lp5 (13 words
  each), lp4_hash and lp5_hash (8 words each).
  - global info: word 3 bit 21 = RX vref training on, bit 22 = TX vref training on (both set here). The other
    fields are in `1-main-detect.md` section 2.2.
  - lp5 info: the frequencies of the set points and the drive, termination and vref settings
    (`2-ctl-phy-config.md` section 1.7).
- Print labels at 0x3ff93ce8: pointers to "min  ", "mid  ", "max  ", "range".
- MR lists at 0x3ff91f18 (used by `83c9c`): the numbers of the mode registers it prints, a long and a short
  list each for LP4 and LP5. Section 10.2 has the two LP5 lists.

### 1.4 Work areas (RAM, zero at start)

| Address | Size | Use |
|---|---|---|
| 0x3ff94b30 | 21 x u32 | CBT: [0..6] phase 0 edge per CA, [7..13] phase 1 edge, [14..20] result |
| 0x3ff95f68 | 18 x 4 bytes | "DQ rds" best setting per line {u8 a, u8 b, u16 width} |
| 0x3ff95fb0 | 0xfc | RX vref scan PRBS result (12 bytes used) |
| 0x3ff960ac | u32 | if non-zero the sweep is replaced by a formula; only ever written with 0 (`8cbf0`) |
| 0x3ff960b0 | 21 x 12 bytes | TX vref scan results {u32 vref, u16 w[4]} |
| 0x3ff961b0 | 10 x u32 | saved `WR_DESKEWC_CS0_CON*` in low-frequency write training |
| 0x3ff961d8 | 18 x 4 bytes | "DQ roc" / "DQS roc" best setting {u8 p, u8 n, u16 width} |

### 1.5 The two frequency values and `[0x68]`

`params[0xd8]` and `*params->0x130` are both compared against thresholds 532, 799, 1065, 1199, 1599. In the
528 MHz pass both are at most 532; in the last pass `params[0xd8]` is above 1599 (CAL_CON1 got step 1) and
`*0x130` is above 1599 too (final PRBS ran), so both are 2736 there. `(params->0x128)[0x68] == 0x80` selects
factor 2 instead of 4 for DFITMG0 and "lock/2" in CBT; on this board the factor was 2 in both traced passes
(DFITMG0 0x14 for rdlat 8 + 2). It is probably the MR18 CKR bit (WCK:CK 2:1), not proven.

## 2. `859bc` train(dram_info, ch, rank, params, set, fsp, mask, sweep, flags)

| Arg | Reg | Meaning |
|---|---|---|
| x0 | | `dram_info` |
| w1 | | channel 0/1 |
| w2 | | rank: 0, 1, or 3 = both |
| x3 | | `sdram_params` |
| w4 | | PHY set: 0 = live registers, n = DVFS set n (`DVFSn_*`). Also forces `cal_vtc_en` on at exit |
| w5 | | controller frequency set index (register block `ctl + (w5<<20)`) |
| w6 | | step mask: 0x01 CBT, 0x02 gate training, 0x04 write leveling, 0x08 write training, 0x10 read training |
| w7 | | 1 = run the `ttot` sweep before read training (only for rank 0 or 3 and mode not 1) |
| [sp] | | low byte = mode: 0xff start and wait; 0 start only; 1 wait/collect only. bit 8 = do the entry part, bit 9 = do the exit part (0xff implies both) |

Returns 0 on success, -1 (0xffffffff) on failure.

Call sites and their arguments:

| Caller | mask | rank | sweep | flags | Purpose |
|---|---|---|---|---|---|
| `8af1c` (8ac70, detection, LP5) | 0x18 | 0 | 1 | 0xff | first training at 528 (trace 1525, 1815) |
| `8af1c` via `8af9c` (LP4) | 0x10 | 0 | 1 | 0xff | LP4 branch |
| `8aff4` (8ac70) | 0x08 | 0 | 1 | 0xff | LP4 branch, after MR14 write |
| `8b334` (8ac70) | 0x10 | 1 | 1 | 0xff | read training of rank 1 |
| `8b564` (8ac70) | 0x18 | 3 if 2 ranks else 0 | 1 | 0xff | training at final frequency (trace 2682, 2979) |
| `89a0c`, `89a6c`, `89acc`, `89b30` (88da0) | 0x10, 0x10, 0x08, 0x08 | 3 or 0 | 1 | 0x100, 1, 0, 0x201 | both channels in parallel: start read, collect read, start write, collect write and exit |
| `8cac8` (8c294) | 0x10 | 0 | 0 | 0xff | inside "DQ rds" search |
| `8cba4` (8c294) | 0x18 | each rank | 0 | 0xff | final retrain |
| `8e0f4`, `8e148`, `8e194` (8dfbc) | 0x10 | each rank | 0 | 0xff | RX DQS vref search |
| `8e2f0` (8e224), `8e538` (8e474) | 0x10 | 0 | 0 | 0xff | roc searches |

Blob quirk: the value saved at entry (old `dis_auto_zq`) lives in the stack frame. With flags 0x100 ... 0x201
the exit runs in another call and passes an uninitialised word to `84050`.

### 2.1 Entry (mode 0xff or flags bit 8)

1. `84010(ctl)`: `ZQCTL0` (ctl+0x10280) bit 31 `dis_auto_zq` = 1 (returns 1 if it was 0), `RFSHCTL0`
   (ctl+0x10208) bit 0 `dis_auto_refresh` = 1, then toggle bit 4 (`refresh_update_level`). Trace: 0x80000000,
   0x1, 0x11.
2. `CAL_CON0` bit 22 `cal_vtc_en` = 0.
3. `OFFSETD_CON0` bit 28 `upd_mode` = 0.
4. `MDLL_CON0` bit 23 `clkm_cg_en_sw` = 1.
5. `CAL_CON1` [26:20] `rdlvl_incr_adj` = 8 if `params[0xd8]` <= 1199, 4 if <= 1599, else 1.
   Trace: 0x20842001 (528), 0x2014a001 (final).

### 2.2 Bit 0: command bus training (never called)

LP5 path (`85aa4`), `n = ceil(5 * f / 1000)` with `f = (params->0x128)[0x2c] >> 1` if `[0x68] == 0x80` else `>> 2`:

1. `SCHD_CMD_CON0` [25:22] `RANK_SEL_APB` = 3.
2. `CBT_CON2`: [23:16] `cbt_dqdm_sel` = 0x80, [15:11] `cbt_tWCK2DQ7` = n, [10:6] `cbt_tDSTRAIN_LP5` = n.
3. `CBT_CON0` bit 31 `cbt_sw_mode` = 1; `LP_CON0` bit 13 = 1.
4. `84564(dram_info, ch, 0, params)` then `84564(..., 1, ...)`: see section 3.
5. For each CA i = 0..6: `res[i] = (edge0[i] + edge1[i]) / 2` (written as an offset from half or one lock value
   to stay unsigned; lock = `MDLL_CON1` [10:0]).
6. `CA_DESKEW_CON0` = res[0] & 0x3ff, `CA_DESKEW_CON1` = res[2], `CA_DESKEW_CON2` = res[4],
   `CA_DESKEW_CON4` = res[6]. Only the low field (even CA lines) is written; CA1, CA3, CA5 and CK code become 0.
   This looks unfinished.
7. `CBT_CON3` bit 0 `cbt_en` = 1, resync, `LP_CON0` bit 13 = 0, `CBT_CON0` bit 31 = 0,
   `8442c(dram_info, ch, &type, 0, params[0xd8]*2)` (frequency change helper).

LP4 branch at `85d98..86060` (uses `CBT_CAL_STAT0` 0xbc4, MR13 writes): skipped.

### 2.3 Bit 1: gate training, `848ac(dram_info, ch, rank)` (never called)

1. `CAL_RD_PATTERN_CON0` (0xac) = 0xeeee5555; `OP_CODE_RDC` (0xa7c) = 0x5555eeee.
2. `SCHD_TRAIN_CON0`: bit 4 `phy_gttrn_en` = 1; [11:10] = 1 << rank (3 for both); bit 0 = 1.
3. Wait bit 1; clear bit 0, [11:10], bit 4.
4. Fail (-1) if `GT_FSM_STATUS_CON1` (0x594) & 0x0c0c0000 (`gate_fail_status_ds0/ds1`).

### 2.4 Bit 2: write leveling (never called)

1. `SCHD_TRAIN_CON0` bit 3 `phy_wrlvl_en` = 1; [9:8] = 1 << rank (3 for both).
2. `WR_LVL_CON1` [25:20] `tWLMRD` = 0x28; [19:14] `tWLO` = max(2, ceil(params[0xd8] * 20 / 1000)) for LP5
   (LP4: no minimum).
3. bit 0 = 1; wait bit 1; clear bit 0, [9:8], bit 3.
4. Fail if `WR_LVL_CON2` [5:4] `wlcal_fail` != 0.

### 2.5 Bit 4: read training, with the `ttot` sweep

If rank is 0 or 3, `sweep` != 0 and mode != 1, the sweep (`86174..86468`) runs first. Then
`82bf0(params->0x130, dram_info, ch, rank, mode)` (section 4). If it fails, or mode is 0, go to exit; else go on
to bit 3.

Sweep, LP5:

- `rdlat` = `GNR_CON0` [5:0] `ctrl_rdlat_rank0` (set != 0: `DVFSn_CON0` [19:14]). 8 on this board in both passes.
- `T` = `SCHD_TIME_CON0` (0xa2c) (set != 0: 0xa2c + 16*set, `DVFSn_SCHD_TIME_CON0`).
- `D` = `DFITMG0` of the frequency set: `ctl + (fsp << 20) + 0x580`.
- `k` = 2 if `[0x68] == 0x80` else 4.
- `i` starts at 2 if rdlat is even, 1 if odd, steps by 2 while `i <= 18` (9 values).

For each `i`:

1. `T` [10:6] `phy_t_rddata_en` = i.
2. If `*params->0x130` > 799: test = `82bf0(.., rank 0, mode 0xff) == 0` (a full read training of rank 0).
   Else: `SWCTL` = 0; `D` [21:16] `dfi_t_rddata_en` = (rdlat + i) * k; `839b8` (sw_done);
   test = `83c40(ctl, 1, 0, 12, type)` (MR12 read, rank 0) == `params[ch*0x14 + 0x101]`.
3. On pass: `min = min(min, i)`, `max = max(max, i)`.

After the loop: fail (-1) if nothing passed. `ttot = min(min + 2, min(max, 18))`; if `rdlat + ttot` is odd,
`ttot -= 1`. Print `"ch%d ttot%d\n"` (ch, ttot). Then:

1. `T` [10:6] = ttot.
2. `PRBS_CON1` (0x688) [8:5] `prbs_trddata_en_adj` = 8.
3. `SWCTL` = 0; `D` [21:16] = (rdlat + ttot) * k; sw_done.

Trace, 528 pass: `SCHD_TIME_CON0` 0x00160084 ... 0x00160484 with `DFITMG0_FREQ0` 0x07140206 ... 0x07340206, result
`ttot6`: 0x00160184, `PRBS_CON1` 0x0542010c, `DFITMG0_FREQ0` 0x071c0206 (lines 1529-1615). Final pass: nine read
trainings, `ttot8`: 0x001d0208, `DFITMG0_FREQ0` 0x0760041e (lines 2686-2781).

LP4 uses `ctl + (fsp<<20) + 0x508` low 16 bits and `rdlat - 3 + i`: skipped.

### 2.6 Bit 3: write training

`f = *params->0x130`. Active PHY set `n = DVFS_CON >> 30`. `per_rank` = `CAL_CON0` bit 29 `wr_per_rank_en`
(n != 0: `DVFS(n-1)_CON0` bit 11). If `f <= 532` or `per_rank == 0`: rank 1 alone returns 0 at once, rank 3
becomes rank 0. (So at high frequency with per-rank on, both ranks are trained.)

Start (mode != 1):

| Condition | Writes |
|---|---|
| f <= 532 | `CAL_CON0` bit 26 `dvfs_wr_train_en` = 1; `CAL_CON4` [5:0] = 0; `CAL_CON5` bit 1 = 0 |
| f > 532 | `CAL_CON0` bit 17 `wrtrn_dbi_cal_en` = 1 |
| 532 < f <= 1065 | `CAL_CON5` [1:0] = 3 (`wrtrn_cyc_en`, `wrtrn_cyc_mode`) |
| f > 1065 | `CAL_CON5` [9:0] = 0x7e; LP5 then: `MDLL_CON0` bit 23 = 1, `CAL_CON5` [9:2] = (`MDLL_CON1` & 0x7fc) placed at bits 10:2 (threshold = lock/4), `MDLL_CON0` bit 23 = 0 |
| f > 532 | `CAL_CON4` [11:6] = 0x2a (`wrtrn_multi_pattern` = 1, `num_repeat` = 10) |
| f > 532 | `CAL_WR_PATTERN_CON5..9` = 0xaa55aa55; `CON10`, `CON11` = 0xaaaa5555; `CON12` = 0x5555aaaa; `CON13` = 0xaa55aa55; `CON14`, `CON15` = 0x55aa55aa; `CON16` = 0xaa55aa55; `CON17` = 0x5555; `CON18` = 0xaaaa; `CON19` = 0x5aa5 |
| always | `CAL_WR_PATTERN_CON0` = 0x00ff55aa; `CON1` = 0xff00aa55; `CON2` = 0x00ff55aa; `CON3` = 0xff00aa55; `CON4` = 0x5aa5 |
| always | `SCHD_TRAIN_CON0`: bit 6 `phy_wrtrn_en` = 1; [15:14] = 1 << rank (3 for both); bit 0 = 1 |

Mode 0 returns 0 here. Collect: wait bit 1; clear bit 0, [15:14], bit 6. Then:

- `f > 1065`: nothing more.
- `532 < f <= 1065`: `8290c(1, ch, 0, rankmask)` copies the hardware results to the `SW_WR_*` registers
  (section 5).
- `f <= 532` (`86668..86808`): `U` = lock (`MDLL_CON1` [10:0]) if `ctrl_half` (`MDLL_CON0` bit 0, or
  `DVFSn_CON1` bit 30) is set, else lock/2.
  1. Save `v[i]` = `WR_DESKEWC_CS0_CON i` for i = 0..8 (0x1f0 + 12*i; i = 8 is DM at 0x250) and v[9] = reg 0x254.
  2. `CAL_CON0` bit 5 `wr_cal_mode` = 1; `CAL_CON3` bit 9 `wr_sw_mode` = 1.
  3. For i = 0..9, for both 16-bit halves x of v[i] (10-bit fields, byte 0 low, byte 1 high):
     `c = (x + U/2) mod U`, `q = (x + U/2) / U`. Write `SW_WR_DESKEWL_CS0/CS1_CON i` (0x8b0+4i, 0x910+4i) = v[i];
     `SW_WR_DESKEWC_CS0/CS1_CON i` (0x880+4i, 0x8e0+4i) = c0 | c1 << 16; 3-bit field i of
     `SW_WR_BYTE0_CYC_CS0/CS1_CODE` (0xdd0, 0xdd8) = q0 and of `SW_WR_BYTE1_CYC_CS0/CS1_CODE` (0xdd4, 0xddc) = q1.
     Rank 1 gets the rank 0 values.
  4. resync; `CAL_CON3` bit 9 = 0; `CAL_CON4` [5:0] = 0x2f; `CAL_CON0` bit 26 = 0.
  5. Zero all those `SW_*` registers and the four cycle registers; resync.
  Trace lines 1616-1762: U = 487, v[0] = 0x01180120 gives c = 0x0024002c, q = 1.

Result for all cases: -1 if `CAL_FAIL_STAT0` (0xe8) & 0xffff or `CAL_FAIL_STAT1` (0xec) & 3, else 0.

### 2.7 Exit (mode 0xff or flags bit 9)

1. `MDLL_CON0` bit 23 = 0; `CAL_CON5` bit 0 = 0.
2. If `params[0xd8]` > 532 or `set` != 0: `CAL_CON0` bit 22 `cal_vtc_en` = 1.
3. resync; `84050(ctl, saved)`: if saved, `ZQCTL0` bit 31 = 0; `RFSHCTL0` bit 0 = 0, toggle bit 4.

## 3. `84564` cbt_phase(dram_info, ch, phase, params): LP5 CA delay scan (never called)

`phase` 0/1 is MR16 OP[7] (CBT phase). Returns 0. Steps:

1. phase 0 only: `8442c(dram_info, ch, &type, 0, 100)` (low frequency).
2. `SCHD_CON0` (0xa20) bit 0 `scheduler_sw_mode` = 1; `CAL_CON0` bit 2 `ca_cal_mode` = 1.
3. `CBT_CON0` [26:25] `cbt_vref_dqs_en` = 1; `WCK2CKSYNC_CON0` [3:2] = 1.
4. `SCHD_CMD_CON2` (0xa78) = 0x00010100 | phase << 19 (MR16, OP = 0x10 | phase << 7);
   `SCHD_DIRECT_CMD3` (0xa68) bit 12 `CMD_MRW_req` = 1, udelay(1), = 0.
5. `CBT_CON0` [22:21] `cbt_vref_dq_en` = 1; `CBT_CON2` bit 29 `cbt_start` = 1.
6. `8442c(.., 0, params[0xd8]*2)` (target frequency).
7. `CBT_CON2` bit 27 `cbt_wck_en` = 1; bit 31 `cbt_vref_set_en` = 1, udelay(1), = 0; bit 30 `cbt_dq_rcv_en` = 1.
8. `CBT_CON3` bit 0 = 1; resync.
9. `L` = lock, halved if `[0x68] == 0x80`. `CA_DESKEW_CON4` [26:16] (CK) = L; `CA_DESKEW_CON5` = L | L << 16 (CS0,
   CS1); resync.
10. For d = 0 .. 0x2fe: `CA_DESKEW_CON0..2` = d | d << 16; `CA_DESKEW_CON4` [10:0] = d; resync;
    `SCHD_DIRECT_CMD1` (0xa60) = 0x10007f00; `SCHD_DIRECT_CMD0` (0xa5c) = 1 then 0; read `DQ_IO_RDATA0` (0x3a0).
    For CA bit b = 0..6 not yet found: phase 0 records d when bit b reads 0, phase 1 when it reads 1, into
    `tab[phase*7 + b]` (0x3ff94b30). Stop when all seven are found.
11. `CA_DESKEW_CON4` = 0, `CON5` = 0, resync; `CBT_CON3` bit 0 = 0, resync; `8442c(.., 0, 100)`.
12. `CBT_CON2` bits 30, 29 = 0; udelay(1); bit 27 = 0. `SCHD_CMD_CON2` = 0x100 (MR16 = 0), MRW request pulse.
13. `CBT_CON0` [22:21] = 0; `WCK2CKSYNC_CON0` [3:2] = 1; `CBT_CON0` [26:25] = 1; `CBT_CON2` bit 28
    `cbt_vref_pre_en` pulse (1 us); `CAL_CON0` bit 2 = 0; `SCHD_CON0` bit 0 = 0.

## 4. `82bf0` read_train(&freq, dram_info, ch, rank, mode)

Returns 0 at once if `*freq` <= 799. Otherwise:

1. `OFFSET_DQ_CON0` (0x3c) [13:0] = 0x810 (`ctrl_offset_dq_ds0` = `ds1` = 0x10).
2. `per_rank` = `CAL_CON0` bit 28 `rd_per_rank_en` (set n: `DVFS(n-1)_CON0` bit 10). If 0: rank 1 returns 0,
   rank 3 becomes 0.
3. Start (mode != 1): `CAL_RD_PATTERN_CON0` (0xac) = 0x000055aa; `OP_CODE_RDC` (0xa7c) = 0xaa550000;
   `SCHD_TRAIN_CON0` bit 5 `phy_rdtrn_en` = 1; [13:12] = 1 << rank (3 for both); bit 0 = 1. Mode 0 returns 0.
4. Collect: wait bit 1; clear bit 0, [13:12], bit 5.
5. -1 if `CAL_FAIL_STAT0` & 0xffff or `CAL_FAIL_STAT1` & 3, else 0.

Trace lines 2687-2695 (rank 0) and 2782-2790 (both ranks, value 0x3021).

Results stay in the PHY: `RD_DESKEW_CENTER_CS0_CON0..7` (0x190 + 12*bit, byte 0 in [9:0], byte 1 in [25:16]),
`RD_DESKEW_CENTER_CS0_CON_DM` (0x18c), `RD_DESKEW_LEFT_CS0_CON*` (0x614 + 12*bit, DM 0x610), `RD_DQS_VWMC_CS0_CON0`
(0x580), `RD_DQS_VWML_CS0_CON0` (0x574); rank 1: 0x770 + 4*bit (DM 0x76c), 0x794 + 4*bit (DM 0x790), 0x768, 0x764.

## 5. `8290c` copy_results(kind, ch, clear, rankmask)

`kind` 2 = read, 1 = write, else -1. For each rank in the mask copy hardware result registers to the software
registers, or write zeros if `clear` != 0. It does not touch `rd_sw_mode`/`wr_sw_mode`. Uses the global
`dram_info` pointer.

| kind | Rank 0: destination = source | Rank 1 |
|---|---|---|
| 2 | 0x7c4 = [0x580]; 0x7c0 = [0x574] | 0x818 = [0x768]; 0x814 = [0x764] |
| 2 | 0x7cc + 4j = [0x190 + 12j], j = 0..7; 0x7c8 = [0x18c] | 0x824 + 4j = [0x770 + 4j]; 0x820 = [0x76c] |
| 2 | 0x7f4 + 4j = [0x614 + 12j]; 0x7f0 = [0x610] | 0x854 + 4j = [0x794 + 4j]; 0x850 = [0x790] |
| 1 | 0xdd0 = [0xdc0]; 0xdd4 = [0xdc4] | 0xdd8 = [0xdc8]; 0xddc = [0xdcc] |
| 1 | 0x880 + 4j = [0x1f0 + 12j], j = 0..8; j = 9: [0x254] | 0x8e0 + 4j = [0x410 + 12j]; j = 9: [0x474] |
| 1 | 0x8b0 + 4j = [0x490 + 12j]; j = 9: [0x4f4] | 0x910 + 4j = [0x500 + 12j]; j = 9: dest 0x90c, src [0x564] |

## 6. `85214` prbs(params, dram_info, ch, nranks, rd_res, wr_res) (not in this group, but `8c294` depends on it)

Always returns 0. Does nothing if `*params->0x130` <= 799, or if it is <= 1599 and both result pointers are NULL.

1. `84010`; remember and clear `CAL_CON0` bit 22; `MDLL_CON0` bit 23 = 1.
2. LP5: `SCHD_TRAIN_CON0` [6:3] = 0; `PRBS_CON0` (0x684) bit 4 `PRBS_MPC_MODE_APB` = 1; bit 7 = 0.
3. Phase 0 = read, phase 1 = write. With a result pointer only that phase runs; with both NULL both run and
   the results are applied.
4. Per rank r: `PRBS_CON1` [25:24] `prbs_cs` = 1 << r; `SCHD_TRAIN_CON0` bit 0 = 1; `PRBS_CON0` bit 1
   (`prbs_read_start`) or bit 2 (`prbs_write_start`) = 1; wait `PRBS_CON0` bit 0 `prbs_done`; clear the start
   bit; status = `PRBS_CON2` (read) or `PRBS_CON3` (write); left = `PRBS_CON6`, right = `PRBS_CON7`;
   `SCHD_TRAIN_CON0` bit 0 = 0; check fail bits (status [13:10] and [29:26], write also bits 14 and 30) and
   margins == 0x3ff; up to 2 retries; resync.
5. Result buffer (12 bytes): u16 at 4 + 4r = left0 + right0 (byte 0 eye width), u16 at 6 + 4r = left1 + right1.
6. Apply, read: copy `RD_DESKEW_CENTER/LEFT`, `RD_DQS_VWML` to the `SW_RD_*` registers like `8290c`;
   `SW_RD_DQS_VWMC` = `RD_DQS_VWMC` + signed `prbs_offsetr` (bit 9 = minus) per byte; `CAL_CON0` bit 3
   `rd_cal_mode` = 1; `CAL_CON3` bit 8 `rd_sw_mode` pulse (1 us).
7. Apply, write: copy cycle codes; `SW_WR_DESKEWC` = `WR_DESKEWC` + signed `prbs_offsetw` per byte for all 10
   entries; `SW_WR_DESKEWL` = `WR_DESKEWL`; `CAL_CON0` bit 5 = 1; `CAL_CON3` bit 9 `wr_sw_mode` pulse.
8. End: `CAL_CON0` bits 0 and 2 = 1, udelay(1), = 0; `MDLL_CON0` bit 23 = 0; restore bit 22; resync;
   `CAL_CON3` bit 6 `prbs_sw_mode` = 1; `PRBS_CON4` = 0; `PRBS_CON5` = 0; bit 6 = 0; resync; `84050`.

Trace lines 2831-2970 show the whole thing on ch0 with values.

## 7. `8c294` vref_and_rx_tune(params, dram_info, global_info)

Flags from `global_info[3]` (word at +0xc): `rx_en` = bit 21, `tx_en` = bit 22; both forced to 0 if
`params[0xd8]` <= 1065. Per channel 0, 1 (skipped if `dram_info[0x88 + 4*ch] == 0xf`):

1. `8dccc(dram_info, ch, params)`: save and switch off low-power settings (other group).
2. `thr` = 25 for LP5 (33 otherwise). Clear both scan buffers.
3. If `rx_en`, RX vref scan:
   - `8ba2c(&lo, &hi, &cur, 0, ch)`: current vref.
   - For code 0..63: `8bb8c(tab[code], 0, 0, ch)`; `85214(params, dram_info, ch, nranks, buf, 0)`.
     Pass if all eye widths (rank 0 byte 0/1, and rank 1 if 2 ranks) >= `thr`. First passing value = `first`,
     highest passing value = `last`. After a pass was seen, the third failure in a row ends the scan.
   - Restore `cur`. `rx = (first + last) / 2`, rounded up to the next table value. Store at `params[0x190 + ch*0x10]`
     and copy to `+0x198`.
   - `8dfbc(dram_info, ch, params, &params[0x1b0 + ch*8])`: RX DQS vref (section 8).
4. If `tx_en`, TX vref scan:
   - `8ba2c(.., 1, ch)`: `cur` = MR14 shadow * 5 + 100, limits 100..735 (0.1 %).
   - Range `cur - 100 .. cur + 100`, clipped to the limits in whole 1.0 % steps from `cur`.
   - From the top down in steps of 10: `8bb8c(v, 3, 1, ch)` (MR14 and MR15 on both ranks);
     `85214(params, dram_info, ch, nranks, 0, entry)`. An entry counts if all its eye widths are non-zero; it is
     kept as {v, widths}.
   - Restore `cur`. Fewer than 7 kept entries: print `"ERROR: write eye too small. %d tx vref pass.\n"` and
     hang.
   - Per rank: slide a window of 7 consecutive kept entries, sum byte 0 + byte 1 width of that rank, take the
     first window with the largest sum, result = `v` of its middle entry. Store rank 0 at `params[0x194 + ch*0x10]`,
     rank 1 at `+0x19c`.
5. If either is on, print `"CH%d "`. If `rx_en`: print `"RX Vref:%d.%d%%, "` (rx/10, rx%10), `8bb8c(rx, 3, 0, ch)`,
   print `"RX DQS Vref:%d.%d%%, "`, `8dee4(phy, dqs_vref)`. If `tx_en`: print `"TX Vref:%d.%d%%,%d.%d%%"` (rank 0,
   rank 1), `8bb8c(tx_rank0, 3, 1, ch)` (both ranks get the rank 0 value), store the MR code in the MR14 and MR15
   shadows.
6. `8e224`: "DQ roc" (section 9).
7. "DQ rds" search. For (a, b) in (0, 0..7) and (1..7, 0), 15 settings:
   all 18 registers `TESTILP5_DQ0..15`, `DM0`, `DM1` (0xb00..0xb44): bit 9 = 1, [13:11] = a, [17:15] = b; resync;
   `859bc(mask 0x10, rank 0, sweep 0, 0xff)`; per line width = 2 * (centre - left) from `RD_DESKEW_CENTER/LEFT_CS0`;
   keep the setting with the largest width per line. Then write each line's best setting and print
   `"\nDQ rds:"` followed per line by `"%s%d "` with "l" if a == 0 else "h", and a + b; `"\b, "` after line 7
   and 15; `"\n"`. resync.
8. `8e474`: "DQS roc" (section 9).
9. For each rank r: `859bc(dram_info, ch, r, params, 0, 0, 0x18, 0, 0xff)`.
10. `85214(params, dram_info, ch, nranks, 0, 0)`: final PRBS with apply.
11. `8ddac(dram_info, ch, params)`: restore low-power settings. Print `"\n"` if anything was printed.

Return values of `859bc` and `85214` are ignored throughout.

### 7.1 `8ba2c` vref_range(min*, max*, cur*, kind, ch)

- kind 0 (PHY RX vref): `cur = phy_vref_tab[ZQ_CON9 [5:0]]` (set n: `DVFSn_CON4` 0xd4 + 4(n-1), [25:20]).
  min = 106. max = 638 (LP4), 600 (LP4X), 500 (LP5).
- kind 1 (memory DQ vref), LP5: `cur = MR14 shadow * 5 + 100`, min = 100, max = 735.

### 7.2 `8bb8c` vref_set(value, rank, kind, ch), returns the value really set

- kind 0: clamp to 106..638; code = first table index with `tab[code] >= value` (0 if none);
  `ZQ_CON9` (0x3ec) [5:0] `zq_ds0_vref` = code and [13:8] `zq_ds1_vref` = code (bits 6, 7, 14, 15 kept);
  set n: `DVFSn_CON4` [25:20] and [31:26]. resync.
- kind 1: `op = 82d44(&value, type)`; mode register write (`83974`) of MR14 = op and MR15 = op to rank mask
  (1 << rank, or 3).

### 7.3 `82d44` vref_to_mr(value*, type), returns the MR code

LP5: clamp to 100..735; code = (value - 100) / 5; value rounded down to a multiple of 5. LP4/LP4X branches use
range bit 6: skipped.

### 7.4 `8dee4` rx_dqs_vref_set(phy, value)

Clamp to 106..638, code from `phy_vref_tab` as above. `TESTILP5_DQS0` (0xb48) and `TESTILP5_DQS1` (0xb4c):
[15:10] = code, bit 3 = 0. Returns the table value.

## 8. `8dfbc` rx_dqs_vref_train(dram_info, ch, params, out*)

`cur` = `TESTILP5_DQS0` [15:10].

1. Upwards from `cur` to 63: set code in 0xb48 and 0xb4c ([15:10], bit 3 cleared); for each rank
   `859bc(mask 0x10, rank, sweep 0, 0xff)`; fail if `CAL_FAIL_STAT0` or `CAL_FAIL_STAT1` is non-zero.
   `hi` = table value of the last good code (tab[63] if none failed).
2. Downwards from `cur` to 0 the same; `lo` = table value of the last good code (tab[0] if none failed).
3. `8dee4(phy, tab[cur])`; read training again for each rank.
4. `out[0] = out[1] = (lo + hi) / 2`. The caller applies it later.

## 9. Receiver offset searches

### 9.1 `8e224` dq_roc(dram_info, ch, params)

1. All 18 `TESTILP5_DQ*/DM*` registers: bit 2 = 1.
2. For p = 0..7, n = 0..7: all 18 registers [5:3] = p, [8:6] = n; `859bc(mask 0x10, rank 0, sweep 0, 0xff)`
   (no resync before it); width per line = centre - left (`RD_DESKEW_CENTER/LEFT_CS0`, byte 0 = line 0..7 and
   DM0 = entry 16, byte 1 = line 8..15 and DM1 = entry 17); keep the best (p, n) per line.
3. Print `"\nDQ roc:\n"`, then per line `"p%d n%d, "` and write that line's best (p, n); `"\n"` after every
   9 lines.

### 9.2 `8e474` dqs_roc(dram_info, ch, params)

1. `TESTIRCV_CON0` (0x400) |= 0x88 (bit 3 of `dqs0_testircv` and of `dqs1_testircv`).
2. For p = 0..3, n = 0..3: `TESTILP5_DQS0` and `DQS1` [5:4] = p, [8:7] = n; read training rank 0; per byte take
   the smallest width over its 8 DQ and DM; keep the (p, n) with the largest such minimum, per byte.
3. Write byte 0's best to `TESTILP5_DQS0`, byte 1's to `TESTILP5_DQS1`; print
   `"DQS roc: p%d, n%d, p%d, n%d\n"`.

64 + 16 + 15 read trainings per channel are run for these searches.

## 10. Printing

### 10.1 `83558` print_train_result(ch, params), only if `dram_info[0xa0] == 1`

It prints a header line with the channel, then one line with the DLL lock value, the step in femtoseconds
(`1e9 / params[0xd8] / lock / (half + 1)`) and whether the DLL runs in half mode ("on" or "off"). Two blocks
follow, "RD Training result:" and "WR Training result:". Each has, per rank:

- a "cs:" line with the rank (in the read block only with 2 ranks);
- read block: one line with the two DQS values, `RD_DQS_VWMC` [8:0] and [24:16] (0x580 rank 0, 0x768 rank 1);
- write block: a "cycle:" line with ten values for each byte. A value is the 3-bit field f of 0xdc0 / 0xdc4
  (rank 1: 0xdc8 / 0xdcc), printed as `f >> 1`, a point and `(f & 1) * 5`;
- four rows labelled "min", "mid", "max" and "range", each with the values of byte 0 and then of byte 1: nine
  per byte in the read block, ten in the write block. "min" is the left edge, "mid" is `(left + right) / 2`,
  "max" is the right edge, `2 * centre - left`, and "range" is `right - left`. In the write block centre and
  left come from `WR_DESKEWC` (0x1f0 / 0x410) and `WR_DESKEWL` (0x490 / 0x500).

Read values: 8 DQ then DM, centre 0x190 + 12*i / DM 0x18c and left 0x614 + 12*i / DM 0x610 (rank 1: 0x770 + 4*i,
0x76c, 0x794 + 4*i, 0x790). Write values: entries 0..8 at +12*i, entry 9 at +0x64. Each value is printed by
`828ac(left, right, row)` as `"0x%x "`, with one extra space in front if the value is below 0x10. `", "` after
each byte, `"\n"` after each row. half = `MDLL_CON0` bit 0 (set n: `DVFSn_CON1` bit 30).

### 10.2 `83c9c` print_mode_registers(dram_info, params, short)

For each channel and rank: `"CH%d CS%d:"`, then `"MR%d=0x%x,"` for each register of the list, read with
`83c40(ctl, 1 << rank, 0, mr, type)`. LP5 lists: `short` = 0: 0, 4, 5, 6, 7, 8, 21, 26, 27, 29, 43, 44, 45, 57;
`short` != 0: 1, 3, 11, 12, 14, 15, 17, 19, 41, and for `short` = 1 also `"MR2=0x%x,"`, `"MR10=0x%x,"`,
`"MR18=0x%x,"` from the shadows. Then `"\n"`. Only if `dram_info[0xa0] == 1`.

### 10.3 Lines that always appear

`"ch%d ttot%d\n"` (859bc), and from `8c294` when vref training is on:
`CH%d RX Vref:..%, RX DQS Vref:..%, TX Vref:..%,..%`, `DQ roc:` (two rows of nine `p%d n%d, `), `DQ rds:`,
`DQS roc: ...`.

## 11. Small functions

| Address | Name | What it does |
|---|---|---|
| `82e1c` | type_info(type) | pointer to the lp4 / lp4x / lp5 info block of the index header (lp5: 0x3ff930b8); prints "unsupported dram type" and returns 0 otherwise |
| `82e88` | release_retention(dram_info) | PMU0_GRF +0x10 = 0x00cc0000, udelay(1), = 0x00330000. If `dram_info[0xa8]`: block 0x27360000: `r = [0x20] & 0xff`, if non-zero `[0x24] = r << 8 | r << 24`; `r = [0x10100] & 0xa`, if non-zero `[0x10110] = r << 1 | r << 17`; same for `[0x10104]` to `[0x10114]` |
| `828ac` | print_edge(left, right, row) | see 10.1 |
| `83510` | wrapper | tail call `8d524(dram_info, sdram_params, lp5_hash or lp4_hash block, byte 0xa of the header)` |
| `8ba14` | get_global_word0 | returns word 0 of the global info (the console settings) |
| `8c26c` | copy_boot_param(src) | copy 0x20 bytes to `boot1_parm` (0x3ff97070), return 0 |
| `8e664` | init_bases(dram_info) | fills the base addresses of 1.1 |

## 12. Sequence seen on this board (trace)

1. Lines 449-534 and 950-1035: LP4X and LP4 tries, `859bc` mask 0x10: nine MR12 reads fail, returns -1.
2. Lines 1525-1763 (ch0), 1815-2053 (ch1), 528 MHz, mask 0x18, rank 0: entry, sweep by MR12 read (`ttot6`),
   read training skipped (<= 799), write training in DVFS mode with software centring, exit.
3. Lines 2682-2830 (ch0), 2979-3127 (ch1), final frequency, mask 0x18, rank 3: entry, sweep with nine read
   trainings of rank 0 (`ttot8`), read training of both ranks, write training of both ranks (`CAL_CON5` = 0xba,
   long patterns), exit with `cal_vtc_en` = 1. Then `85214` with apply (lines 2831-2970).

## Open points

- Whether write leveling / WCK2CK leveling, gate training and command bus training are really never done: all
  callers of `859bc` pass masks 0x08/0x10/0x18. A register dump of `CA_DESKEW_CON*`, `WR_LVL_CON*`,
  `CAL_WRLVL_STAT`, `CAL_GT_CS0_VWMC0/CYC` after a full blob run would confirm it (expect reset or init values).
  Confirmed for command bus training and gate training: the full traces of both boards
  (`traces/blob-v1.15-writes-full.txt`, `traces/blob-v1.15-writes-rock4d.txt`) contain no write made by
  `84564` or `848ac`.
- Bit layout of `TESTILP5_DQx` / `TESTILP5_DQSx` (TRM gives one 20-bit field). Used here: DQ [5:3] "p", [8:6] "n",
  bit 2 enable (roc); bit 9 enable, [13:11] and [17:15] (rds); DQS [15:10] vref code, bit 3, [5:4] "p", [8:7] "n".
  A UART capture of the `DQ roc`, `DQ rds`, `DQS roc` lines plus a dump of 0xb00..0xb4c would give real values.
- Meaning of `(params->0x128)[0x68] == 0x80` and of `[0x2c]`; which exact number is in `params[0xd8]` and
  `*params->0x130` in each pass (dump `sdram_params_g` at 0x3ff97148 and the two pointed structs).
- Why `ctrl_rdlat_rank0` is 8 in both passes and how it relates to RL (set by the init group).
- Register 0x254 / 0x474 / 0x4f4 / 0x564 (tenth write entry) is not in the TRM list; it read 0 in the trace.
- `85214` fail-bit test and retry logic was read only roughly; it belongs to another group.
- The trace stops before `8c294`; its register writes and the vref values chosen are not confirmed on hardware.
  The full trace records this pass (its console output starts at line 8090 there). The open trainer's version
  of the pass chooses the values the blob prints, within one code (`docs/status.md`).
- What `8442c`'s last argument unit is (it is called with 100 and `params[0xd8] * 2`).

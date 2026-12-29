# Group 4: clocks, PLL and frequency change (ddr-v1.15-b56024d209)

Written 2026-12-26. Read-only analysis of the disassembly and the binary. Addresses are `0x3ffXXXXX`, written
as the last five hex digits. "Trace" is `traces/blob-v1.15-writes-to-mrr53.txt` (line numbers are lines of that
file). The trace ends before `88da0` runs (it has 0 traced writes), so everything about `88da0`, `88948`,
`8dccc`, `8ddac` comes from the disassembly only. `84080`, `8442c` and `85214` are confirmed by the trace.
The full trace `traces/blob-v1.15-writes-full.txt` records the four set point changes; this note was not
checked against it.

## Summary of the answers

- **"MHz" in the blob is the WCK frequency = data rate / 2.** 2736 MHz means 5472 Mbit/s. CK is MHz/2 with
  CKR 2:1 and MHz/4 with CKR 4:1 (`88598` computes exactly that).
- **Set points** come from the loader parameter block (LPDDR5 entry at `0x3ff930b8`): F0 = 2736, F1 = 534,
  F2 = 1320, F3 = 1968. "Fn" is the controller frequency set: Fn uses the registers at `+n*0x100000` and
  `MSTR2.target_frequency = n`.
- **Order** (`8a120`): F1 (534), F2 (1320), F3 (1968), then F0 (2736), which is the one the system keeps. Each
  call of `88da0` switches both channels to that set point and trains it immediately. The results of each are
  saved in a table at `0x3ff94c40` (4 entries of `0x4c8` bytes, flag `0xfead0004`).
- **Three things alternate independently of n:**
  - the PLL: each DDR CRU has two (`DnAPLL` at `+0x00`, `DnBPLL` at `+0x20`). The one not in use is programmed
    while the memory still runs from the other, then `DDRnCRU_CLKSEL_CON00` bit 0 switches over;
  - the memory's FSP: **FSP index = index of the new PLL** (0 for A, 1 for B);
  - the PHY register set: F0 always uses the normal set (`DVFS_CON.dvfs_mode` = 0); other set points use
    DVFS0 if the current mode is 0 or 2, DVFS1 if it is 1.
  - With the detection pass on APLL / FSP0 / normal set, the sequence is: F1 = BPLL, FSP1, DVFS0; F2 = APLL,
    FSP0, DVFS1; F3 = BPLL, FSP1, DVFS0 (overwrites F1's PHY set); F0 = APLL, FSP0, normal.
- **PLL formula:** `out_MHz = 24 * M / (P * 2^S)`, K always 0. For 24 MHz the code always picks P = 1, the
  smallest S with `1650 <= out * 2^S <= 3300`, and `M = out * 2^S / 24` rounded down. 534: M=89 S=2; 1320:
  M=110 S=1; 1968: M=82 S=0; 2736: M=114 S=0 (trace line 2566); 528: M=88 S=2 (trace line 1412).
- **Clock mode:** up to 1600 MHz: CKR 2:1, `CLKMODE_CON` = `0x1a` (mode 2, `clk_2x`, `dll_2x`). Above: CKR 4:1,
  `CLKMODE_CON` = `0x0c` (mode 4, `clk_2x`). So 534 and 1320 use `0x1a`, 1968 and 2736 use `0x0c`.
- **`85214` is PRBS read and write training.** It only runs at 1600 MHz and above when called from the
  frequency change (so for F3 and F0).
- No ZQ calibration command is issued by `88da0` itself.

## Data used by this group

### `dram_info` (`0x3ff97090`, filled at `8e664`)

| Offset | Content |
|---|---|
| `+0x00` / `+0x20` | controller base, ch0 `0x28000000` / ch1 `0x29000000` |
| `+0x08` / `+0x28` | PHY base, `0x2a020000` / `0x2a030000` |
| `+0x10` / `+0x30` | `0x2a060000` / `0x2a070000`, unidentified block (low power related, see `8dbb8`) |
| `+0x18` / `+0x38` | DDR CRU, `0x27228000` / `0x27230000` |
| `+0x40` | `0x26026000` (PMU1_GRF) |
| `+0x48` | `0x27200000` (CRU) |
| `+0x50` | `0x26014000` |
| `+0x58` | `0x26004000` (bit 0 and bits 7:4 describe how the two channels share the address space) |
| `+0x70` | `0x27360000` |
| `+0x78` | `0x26024000` (PMU0_GRF) |
| `+0x80` | `0x26012000` (DDR_GRF) |
| `+0x88`, `+0x8c` | channel list: channel number, or `0xf` for "not present" |
| `+0x90`, `+0x94` | self-refresh idle and power-down idle settings (0 = off) |
| `+0xa0` | 1 = print mode registers and training results |
| `+0xa4` | PLL index used at init |
| `+0xa8` | 0 = clear the saved set point table in `8a120` |
| `+0xac` | passed to `839d0` |

Per-channel bases are read as `[info + ch*0x20 + n]`.

### `sdram_params` (`sdram_params_g` `0x3ff97148`, `sdram_params_fsp_g` `0x3ff96b40`, `0x1d0` bytes)

| Offset | Content |
|---|---|
| `+ch*0x6c + 0x00` | rank count of the channel |
| `+ch*0x6c + 0x10` | 0 = also write MR12 with bit 7 set (second byte, byte mode) |
| `+ch*0x6c + 0x3c..0x64` | 11 words copied into the saved table |
| `+0xd8` | frequency in MHz |
| `+0xdc` | DRAM type (9 = LPDDR5) |
| `+0xe0` | 4 |
| `+0xec..0xf8` | 4 words copied into the saved table |
| `+0xfc + ch*0x14` | mode register bytes: MR1, MR2, MR3, MR10, MR11, MR12, MR13, MR14, MR15, MR16, MR17, MR18, MR20, MR25, MR41 |
| `+0x128` | pointer to `timing_config` (`0x98` bytes) |
| `+0x130` | pointer to `dram_timing` (`0x2bc` bytes); word 0 is the frequency |
| `+0x138 + ch*0x20` | low power state saved by `8dccc`: PWRCTL, `+0x13c` GRF CON0, `+0x140` GRF CON1, `+0x144` GRF CON6, `+0x14c` GRF PHY_CON0, `+0x150`/`+0x154` words 0 and 0xc of the `0x2a060000` block |
| `+0x180 + 4*ch`, `+0x188 + 4*ch` | one byte each, copied into the saved table |
| `+0x190` (0x20 bytes), `+0x1b0` (0x10 bytes) | copied from the current params into the new ones |

`timing_config`: `+0x28` type, `+0x2c` frequency, `+0x68` = `0x80` for CKR 2:1 and 0 for 4:1, `+0x6c` = `0x10`
for 2:1 and 0 for 4:1 (these two look like MR18 bits 7 and 4; trace MR18 = `0x90` at 528 MHz), `+0x78` = 1 if
the data rate table entry has a zero second column.

### Loader parameter block (`0x3ff92ff0`, magic `0x12345678`)

- byte `+0x0a`: word offset of the global info (`0x3ff93030`). Word 3: bits 8:1 PLL spread (0 here = no spread
  spectrum), bits 16:9 modulation divider, bits 18:17 spread direction, bit 23 = disable periodic training.
  Word 5: bits 2:0 = final set point (0), bits 17:11 = periodic training interval (10).
- byte `+0x1a`: word offset of the LPDDR5 entry (`0x3ff930b8`). Word 0: bits 11:0 F0 = 2736, bits 23:12 F1 =
  534. Word 1: bits 11:0 F2 = 1320, bits 23:12 F3 = 1968.

### Frequency range table (`0x3ff93bf8`, 5 entries of 0x15 bytes, LPDDR5; `84950(type, MHz)`)

Ranges: up to 533, up to 800, up to 1600, up to 2133, above. Bytes used by this group:

| Byte | 533 | 800 | 1600 | 2133 | above | Use |
|---|---|---|---|---|---|---|
| `[0x01]` | 1 | 1 | 1 | 1 | 1 | `MDLL_CON0.ctrl_dll_on` after the change |
| `[0x12]` | 1 | 1 | 1 | 0 | 0 | `CLKMODE_CON.ctrl_phy_dll_2x` |
| `[0x09]` | 0 | 0 | 0 | 1 | 1 | `timing_config+0x58` |
| `[0x13]` | 0 | 0 | 0 | 2 | 2 | `timing_config+0x84` |
| `[0x14]` | 0 | 0 | 0 | 1 | 1 | `timing_config+0x88` |

### Data rate tables (6 words per entry, first word = maximum Mbit/s)

- `0x3ff93d08`, CKR 2:1, 6 entries: 533, 1067, 1600, 2133, 2667, 3200.
- `0x3ff93d98`, CKR 4:1, 10 entries: 1600, 2133, 2750, 3200, 3733, 4267, 4800, 5500, 6000, 6400.
- Columns 1..5, for example 4:1 5500: `6, 76, 2, 48, 4`; 2:1 1600: `16, 38, 8, 30, 2`. Meaning not determined
  here (also used by `86b14`, `879a8`).

### Saved set point table (`0x3ff94c40`, 4 entries of `0x4c8` bytes)

| Offset | Content |
|---|---|
| `+0x000` | `0xfead0004` |
| `+0x004` | frequency in MHz, computed back from the PLL registers |
| `+0x008` | 11 records of 4 words: `{DVFS0 offset, DVFS1 offset, normal offset, value read from the active one}` |
| `+0x0b8` | `0xffffffff` |
| `+0x0f8` | PLL CON0..CON6 of the active PLL (7 words) |
| `+0x114 + 4*ch` | two bytes from `params+0x180/0x188` |
| `+0x11c` | `CAL_CON0 & 0x400000` (`cal_vtc_en`) |
| `+0x120` | `params+0x144` |
| `+0x138` | `params+0xec..0xf8` |
| `+0x148` | `params+0xfc`, 0x28 bytes (mode register bytes of both channels) |
| `+0x170 + ch*0x17c` | per channel block, see `88948` |
| `+0x468 + ch*0x30` | `params + ch*0x6c + 0x3c..0x64` |

The trainer has a table of the eleven PHY registers that exist once per set, with the offsets of the DVFS0,
DVFS1 and normal copies: `CLKMODE_CON`, `SCHD_TIME_CON0..3`, `WCK2CKSYNC_CON0` and `WCK2CKSYNC_CON1`, and
`DVFSn_CON0..2` and `DVFSn_CON6`, which have no normal copy. The offsets are in `2-ctl-phy-config.md`,
sections 4.1 and 4.3.

## 81620: `osc_hz()`

Reads `CRU + 0x3a0` (`0x272003a0`). Bit 12 set: returns 26000000, else 24000000.

## 84080: `pll_set(info, ch, pll, mhz2, apply)` → achieved value

`pll` = 0 (registers at CRU `+0x00`) or 1 (`+0x20`). `mhz2` is **twice** the wanted frequency when the caller
wants a real setting (`8442c` and `88da0` pass `2 * params.freq`); `8a120` and `8b48c` pass the plain
frequency with `apply` = 0 only to learn the rounded value, which gives the same result. In real terms the
output is `24 MHz * M / P / 2^S`.

1. `osc = osc_hz() / 1000000`. If `mhz2 == osc`: when `apply`, write `CON0 = 0x80008000` (bypass on). Return.
2. If `mhz2 < 52` or `mhz2 > 6600`: print `fout_mhz invalid!!!`, return 0.
3. For `S` = 0..6: `vco = mhz2 << S`; skip unless `3300 <= vco <= 6600`. For `P` = 1..4: `M = P*6600 / (2*osc)`;
   if `M <= 63` try the next `P`; otherwise lower `M` until `2*osc*M/P <= vco` and stop. With 24 MHz, `P` = 1 is
   always taken and `M = vco / 48`. If nothing fits: `cannot find fout_mhz!!!`, return 0.
4. Return value: `2*osc*M / (P << S)`. If `apply` = 0 stop here.
5. Spread spectrum, only if the spread field (global word 3 bits 8:1) is not 0. Not used on this board.
   `MFR` = about `osc_hz / (div*1000) / P / 25` (the nearer of two neighbours, at most 255); `MRR` = about
   `spread*10*26*M / MFR / 10000` (1..63, and `MFR*MRR <= 512`); direction field 0 gives `SEL_PF` = 3, 1 gives
   0, other gives 1. Written as `CON3 = 0xffff0000 | MFR | MRR << 8 | SEL_PF << 14` and `CON4 = 0x00010001`.
6. Register writes (offsets relative to the chosen PLL):
   1. `CON0 = 0x80008000` (bypass)
   2. `CON1 = 0x20002000` (`resetb` = 1: power down)
   3. `CON0 = 0x03ff0000 | M`
   4. `CON1 = 0x01ff0000 | P | S << 6`
   5. `CON2 = 0xffff0000` (K = 0)
   6. `CON3`, `CON4` only with spread spectrum
   7. `CON1 = 0x20000000` (power up)
   8. up to 1000 times: `udelay(1)`, read `CON6`, stop when bit 15 (lock) is set. No error on timeout.
   9. `CON0 = 0x80000000` (bypass off)

Trace lines 1410-1416 and 2564-2570 show exactly this.

## 8442c: `pll_switch(info, ch, params, pll, mhz2)`

Used during init (`8a404`) and by the training code (`859bc`, `84564`). It changes the frequency of the PLL
that is in use, with the PHY clock stopped. Trace lines 1403-1425 and 2557-2579.

1. `SWCTL = 0`; `DFIMISC` bit 0 (`dfi_init_complete_en`) = 0; `DFIMISC` bit 5 (`dfi_init_start`) = 1;
   `sw_done` (`839b8`); wait until `DFISTAT` bit 0 is 0.
2. `DDR_GRF_CHx_PHY_CON0` (`0x530 + 4*ch`) = `0x00080000` (gate `clk_phy2x`); `udelay(1)`.
3. LPDDR5 only: `DDRnCRU_SOFTRST_CON00` = `0x00020002` (reset the PHY clock divider).
4. `PHY_CON0 = 0x00030000` (`dvfs_clk_mode` = 0).
5. `pll_set(info, ch, pll, mhz2, 1)`.
6. `DDRnCRU_CLKSEL_CON00 = 0x00010000 | pll`.
7. `SOFTRST_CON00 = 0x00020000`; `PHY_CON0 = 0x00080008` (clock on).
8. `SWCTL = 0`; `dfi_init_start` = 0; `sw_done`; wait until `DFISTAT` bit 0 is 1.
9. `SWCTL = 0`; `dfi_init_complete_en` = 1; `sw_done`.

## 8a120: `change_all_set_points(info, params)`

1. `final` = global word 5 bits 2:0 (0 here). `82e1c(type)` gives the LPDDR5 parameter entry; return if none.
2. If `info+0xa8` is 0: clear the saved table (`0x3ff94c40`, `0x1320` bytes).
3. Round the four frequencies with `pll_set(info, 0, 0, f, 0)`.
4. Calls, each preceded by the UART line `change to Fn: <f>MHz`:
   - unless `final` is 1: `88da0(info, params, F1, 1, 1)`
   - unless `final` is 2: `88da0(.., F2, 2, 1)`
   - unless `final` is 3: `88da0(.., F3, 3, 1)`
   - `88da0(.., F0, 0, 1)`
   - if `final` is not 0: `88da0(.., F[final], final, 1)`
5. If F0 is above 1065 MHz, per channel, with `m` = 1 for one rank and 3 for two:
   `SCHD_TRAIN_CON0 |= m << 18` (`dvfs_wrtrn_en`), `DVFS0_SCHD_TIME_CON3 |= m << 10`,
   `DVFS1_SCHD_TIME_CON3 |= m << 10` (`dvfsN_dvfs_wrtrn_en`), `CAL_CON0 |= 1 << 26` (`dvfs_wr_train_en`).

## 88598: `prepare_timing(params, timing_config, dram_timing, mhz, type, keep)` → 0 or -1

Types 7 and 8 use the defaults table `0x3ff93c68`, type 9 uses `0x3ff93ca8`; any other type prints
`unsupported dram type` and returns -1. LP4 branches skipped.

1. Store `type` and `mhz` into the defaults table (`+0x2c`, `+0x38`).
2. `keep` = 0 (as called from `88da0`): fill both channel records of `params` from the defaults table, set
   `+0xd8 = mhz`, `+0xdc = type`, `+0xe0 = 4`. `keep` != 0: only `+0xd8 = mhz`.
3. `params+0x128 = timing_config`, `params+0x130 = dram_timing`; clear `timing_config`; `82410` fills it.
4. From the parameter entry and the range table: `+0x40` = 1 if `mhz` is above the entry's word 6 bits 11:0
   (800 here), with `+0x50`, `+0x5c`; `+0x54` if above word 9 bits 11:0 (800); `+0x58` = range byte 9.
5. LPDDR5: `+0x7c = 2`, `+0x90 = 2`, `+0x84`, `+0x88` from range bytes `0x13`, `0x14`.
   - `mhz <= 1600`: `+0x68 = 0x80`, `+0x6c = 0x10`, look up `2*mhz` in the 2:1 table;
   - else `+0x68 = 0`, `+0x6c = 0`, look up `2*mhz` in the 4:1 table.
   - `+0x78 = 1` if the entry's second word is 0.
6. Clear `dram_timing`, `8f114(0)`, `8f120(timing_config, dram_timing)` computes the timings (not this group).
7. LPDDR5 fix-ups, `ck = mhz/2` (2:1) or `mhz/4` (4:1): `dt[0x84] = dt[0x250]`, `dt[0x88] = dt[0x17c]`,
   `dt[0x8c] = dt[0x258]`, `dt[0x90] = dt[0x25c]`, `dt[0x180] = max(dt[0x254], dt[0x240])`,
   `dt[0x98] = dt[0x1e4] = dt[0x1e8] = 0`, `dt[0x6c] = (3.5*ck + 999) / 1000`,
   `dt[0x194] = max(10, (14*ck + 999) / 1000)`.

## 88da0: `change_set_point(info, params, mhz, n, unused)`

`n` = controller frequency set (0..3). No return value.

### Setup

1. `newpll = (DDR0CRU_CLKSEL_CON00 & 1) ^ 1`. This is also the memory's new FSP.
2. `set` (PHY register set): `n == 0` gives 0. Otherwise from ch0 `DVFS_CON[31:30]`: 0 or 2 gives 1 (DVFS0),
   1 gives 2 (DVFS1), 3 prints `phy dvfs mode unknown!!!` and returns.
3. Clear `sdram_params_fsp_g`; `prepare_timing(sdram_params_fsp_g, timing_config_fsp_g, dram_timing_fsp_g,
   mhz, type, 0)`. Below, `fsp` means `sdram_params_fsp_g`.
4. LPDDR5 only, when the running set has `TMGCFG.frequency_ratio` = 1 (4:1) and the new one is 2:1: for each
   channel, if `DERATECTL0` bit 0 is set, set bit 2 (`derate_mr4_pause_fc`); then read one word of that
   channel's memory (`0x40000000` for ch0, `0x440000000` for ch1 when `0x26004000` bit 0 is clear), `isb`,
   `dsb`. Purpose not determined.
5. Copy `params+0x190` (0x20 bytes) and `+0x1b0` (0x10 bytes) into `fsp`. Look up the range table entry.

### Per channel (first loop, both channels one after the other)

Preparation, memory still running at the old frequency:

1. `CAL_CON0` bit 3 (`rd_cal_mode`) = 0.
2. `8290c(1, ch, 1, 3)` and `8290c(2, ch, 1, 3)`: zero the `SW_WR_*` and `SW_RD_*` registers of both ranks.
3. `DVFS_CON` bit 13 (`per_dvfs_train_disable`) = 0.
4. `pll_set(info, ch, newpll, 2 * fsp.freq, 1)`: the unused PLL is brought up now.
5. Copy the rank count and `+0xc` of the channel record from `params` to `fsp`.
6. `SWCTL = 0`; `86b14(info, ch, fsp, n)` writes the controller timing registers of set `n`
   (`+n*0x100000`).
7. `PWRTMG_FREQn` (`n*0x100000 + 0xd0c`): bits 4:0 = `info+0x94`; bits 23:16 = `info+0x90`, or `0x60` when
   `n == 1` and `info+0x90` is 0. `sw_done`.
8. `87914(info, ch, fsp, set)`: clock mode = (`0x0a` for 2:1, `0x0c` for 4:1) | range byte `0x12` << 4,
   written to `CLKMODE_CON` (set 0), `DVFS0_CLKMODE_CON` `0xbf0` (set 1) or `DVFS1_CLKMODE_CON` `0xbf4` (set 2).
9. `879a8(info, ch, fsp, set, n, 1)`: the other PHY registers of that set (not this group).
10. LPDDR5: `v = (fsp MR16 byte & 0xf0) | newpll | (newpll == 0 ? 4 : 0)`, that is FSP-WR = new, FSP-OP = old.
    Write MR16 = `v` to both ranks. `LP5_MR_OP0[31:24] = (v & ~0x0c) | newpll << 2` (FSP-OP = new).
    (LP4 branch: MR13, skipped.)
11. `849c8(info, ch, fsp, n, set, 1)` (drive strength, ODT, Vref; not this group).
12. LPDDR5: `883c8(ctl, ch, fsp)` writes the new FSP's mode registers, in this order: MR1, MR2, MR3, MR10
    (both ranks), MR11 (rank 0: the byte, rank 1: the byte with bits 6:4 cleared), MR12 (both; again with bit
    7 set if `fsp+ch*0x6c+0x10` is 0), MR13, MR14, MR15, MR17 (rank 0: the byte, rank 1: byte | `0x28`), MR18,
    MR20, MR25, MR41. At 2736 MHz the trace (lines 2498-2548) shows 90, 99, 06, 99, 36/06, 34 then b4, 50,
    1e, 1e, 86/ae, 0b, 02, b0, 00.
13. `839d0(ctl, n, params channel record, type, mhz, info+0xac)` (not this group).
14. `8dccc(info, ch, fsp)`: save and switch off low power features.

The switch:

15. Read `WCK2CKSYNC_CON0` of the target set (`0xadc`, `0xaf4` or `0xaf8`), keep bit 0.
16. `PCTRL_PORT0..4` bit 0 = 0; wait until `PSTAT_PORT0..4 & 0x10001` are 0.
17. `OPCTRL1` bit 1 (`dis_hif`) = 1; wait until `OPCTRLCAM & 0x36000000` are all set.
18. Derating: if `DERATECTL0` bit 0 is set: when `RFSHMOD0` bit 8 is set clear bit 0 (remember 1), otherwise
    set bit 2 (remember 2).
19. `SWCTL = 0`; `DFIUPD0` bit 31 (`dis_auto_ctrlupd`) = 1 (remember if it was already); `sw_done`.
20. `OPCTRLCMD` bit 17 (`ctrlupd`) = 1; wait until `OPCTRLSTAT` bit 17 is 0.
21. `SWCTL = 0`; `DFIPHYMSTR` bit 0 = 0 (remember); `sw_done`.
22. `DQSOSCCTL0_FREQn` bit 0 = 0 (remember).
23. `SWCTL = 0`; save `HWLPCTL`, clear bit 0; `sw_done`. Wait `STAT.operating_mode` = 1.
24. Save `DFILPCFG0`, write 0. Wait until `DFISTAT & 6` is 0.
25. `PWRCTL` bit 9 = 0, bit 11 (`selfref_sw`) = 1. Wait `STAT.operating_mode` = 3, then `STAT.selfref_type`
    (bits 5:4) = 2.
26. `OPCTRL1` bit 0 (`dis_dq`) = 1; wait until `OPCTRLCAM & 0x30000000` are both set.
27. `SWCTL = 0`; `DFIMISC` bit 0 = 0; `sw_done`.
28. If `DFIUPD0` bit 15 (`dfi_phyupd_en`) is set: clear it with `SWCTL` 0/1 (remember).
29. `DVFS_CON[31:30] = set`. `DFI_LP_CON0` (`0xe04`) bit 31 = 0.
30. `SWCTL = 0`; `DFIMISC` bit 5 (`dfi_init_start`) = 1; `sw_done`; wait until `DFISTAT` bit 0 is 0.
31. Clock switch, no delays in between:
    - `DDR_GRF_CHx_PHY_CON0 = 0x00080000` (clock gated)
    - `DDRnCRU_SOFTRST_CON00 = 0x00020002`
    - `PHY_CON0 = 0x00030000 | set` (`dvfs_clk_mode`)
    - `DDRnCRU_CLKSEL_CON00 = 0x00010000 | newpll`
    - `SOFTRST_CON00 = 0x00020000`
    - `PHY_CON0 = 0x00080008`
32. `SWCTL = 0`; `MSTR2[1:0] = n`; LPDDR5: `MSTR4` bit 0 (`wck_on`) = the bit kept in step 15; `sw_done`.
33. `RFSHCTL0` bit 4 set, then cleared.
34. `SWCTL = 0`; `dfi_init_start` = 0; `sw_done`. Restore `dfi_phyupd_en` if it was cleared.
35. Wait until `DFISTAT` bit 0 is 1. `DFI_LP_CON0` bit 31 = 1.
36. `SWCTL = 0`; `DFIMISC` bit 0 = 1; `sw_done`.
37. `PWRCTL` bit 11 = 0; wait until `operating_mode` is not 3. Restore `DFILPCFG0`. `OPCTRL1` bit 0 = 0.
38. LPDDR5: `w = (MR16 byte & 0xf0) | newpll | newpll << 2`. Write MR16 = `w | 0x40` (VRCG on) to both ranks,
    `udelay(1)`, write MR16 = `w`. (LP4 branch: MR13 twice, skipped.)
39. `OPCTRL1` bit 1 = 0. Undo step 18 (1: set bit 0, then pulse bit 2; 2: clear bit 2). Undo steps 19, 21,
    22, 23. `PCTRL_PORT0..4` bit 0 = 1.
40. DLL relock with `dfi_init_complete` held by the GRF: `PHY_CON0 = 0x00200020`, `= 0x00100010`;
    `MDLL_CON0` bit 5 = range byte 1, bit 6 = 0, bit 6 = 1; wait `MDLL_CON1` bit 18 (no timeout);
    `PHY_CON0 = 0x00100000`, `= 0x00200000`.

### After both channels

41. Training, four passes over the channels with `859bc(info, ch, ranks == 2 ? 3 : 0, fsp, set, n, a, 1, b)`:
    `(a, b)` = `(0x10, 0x100)`, `(0x10, 1)`, `(8, 0)`, `(8, 0x201)`. `859bc` is the training dispatcher (not
    this group).
42. If `info+0xa0` is 1: `83c9c` prints the mode registers.
43. Per channel:
    - if `533 <= mhz <= 1065`: `CAL_CON0` bit 5 (`wr_cal_mode`) = 1, `CAL_CON3` bit 9 (`wr_sw_mode`) = 1,
      resync pulse (`82870`), bit 9 = 0;
    - if `info+0xa0` is 1: `83558` prints the training result;
    - `85214(fsp, info, ch, ranks, 0, 0)`;
    - periodic training, unless global word 3 bit 23 is set or the interval is 0: enabled only above 1065 MHz,
      with `m` = rank mask and `t = interval * 2400000` (24000000 here). Set 0: `SCHD_TRAIN_CON0[23:22] = m`,
      `SCHD_TRAIN_CON1 = t`, bit 31 = enable. Set 1 or 2: `DVFSn_SCHD_TIME_CON3[15:14] = m`,
      `SCHD_TRAIN_CON1[30:0] = t`, `DVFSn_SCHD_TIME_CON3` bit 17 = enable. Below 1066 MHz the fields are
      written as 0;
    - `8ddac(info, ch, fsp)`: restore low power features.
44. LPDDR5: `826a8(info)`: `PMU1_GRF + 0x218` = `frequency_ratio` of the running set | `CAL_CON0` bit 15 << 1.
45. Fill the saved table entry `n` (layout above). The frequency is recomputed from the active PLL as
   `(M + K/65525) * 2*osc / (P << S) / 2`. For `0xa48`/`0xa58` above 1065 MHz the saved value gets `0x400`
   (one rank) or `0xc00` or-ed in. When `n == 0`, `MDLL_CON1 >> 21` (lock value) is stored into all four
   entries. `88948` stores the training results. Last, `final_sdram_params` (`0x3ff96d10`) = `fsp`.

## 88948: `save_training(info, ch, entry, params)`

Copies PHY results of channel `ch` into `entry + 0x170 + ch*0x17c` (block `B`); rank count from
`params[ch*0x6c]`.

| Offset in B | Source |
|---|---|
| `0x00` | `MDLL_CON1 >> 21` (written by `88da0`, only when n = 0) |
| `0x04..0x14` | `CMD_DESKEWC_CODE0..4` (`0xbb0..0xbc0`) |
| `0x18 + 8r`, `0x1c + 8r` | `CAL_GT_CSr_VWMC0` (`0xf0` / `0x5e4`), `CAL_GT_CSr_CYC` (`0xfc` / `0x5f0`) |
| `0x28` | `WR_LVL_CON0` (`0x6c`), read with `CAL_CON3[2:0]` = 4, then set back to 0 |
| `0x2c + 0x24r` | `RD_DESKEW_CENTER_CSr` DM and CON0..7 (rank 0: `0x18c, 0x190 + 12i`; rank 1: `0x76c..0x78c`) |
| `0x74 + 0x24r` | `RD_DESKEW_LEFT_CSr` DM and CON0..7 (rank 0: `0x610, 0x614 + 12i`; rank 1: `0x790..0x7b0`) |
| `0xbc + 8r`, `0xc0 + 8r` | `RD_DQS_VWML_CSr` (`0x574` / `0x764`), `RD_DQS_VWMC_CSr` (`0x580` / `0x768`) |
| `0xcc + 0x28r` | 10 words `WR_DESKEWC_CSr` (rank 0: `0x1f0 + 12i`, last `0x254`; rank 1: `0x410 + 12i`, last `0x474`) |
| `0x11c + 0x28r` | 10 words `WR_DESKEWL_CSr` (rank 0: `0x490 + 12i`, last `0x4f4`; rank 1: `0x500 + 12i`, last `0x564`) |
| `0x16c + 8r`, `0x170 + 8r` | `WR_BYTE0_CYC_CSr`, `WR_BYTE1_CYC_CSr` (`0xdc0`, `0xdc4` / `0xdc8`, `0xdcc`) |

## 85214: `prbs_train(params, info, ch, ranks, out_rd, out_wr)` → 0

Returns at once if the frequency is below 800 MHz, or below 1600 MHz with both pointers 0. With pointers
(eye scan in `8c294`) it only measures; with both 0 it trains and applies. Trace lines 2834-2967.

1. `84010(ctl)`: `ZQCTL0` bit 31 = 1, `RFSHCTL0` bit 0 = 1, toggle bit 4 (automatic ZQ and refresh off).
2. Save `CAL_CON0` bit 22 (`cal_vtc_en`) and clear it. `MDLL_CON0` bit 23 = 1.
3. LPDDR5: `SCHD_TRAIN_CON0 &= ~0x78`; `PRBS_CON0` bit 4 (`PRBS_MPC_MODE`) = 1, bit 7 = 0. (LP4 branch skipped.)
4. Phase 0 = read, phase 1 = write. For each rank `r`, up to 3 attempts:
   - `PRBS_CON1[25:24] = 1 << r`; `SCHD_TRAIN_CON0` bit 0 = 1;
   - `PRBS_CON0` bit 1 (read) or bit 2 (write) = 1; wait `PRBS_CON0` bit 0; clear the start bit;
   - read the offsets (`PRBS_CON2` for read, `PRBS_CON3` for write), left margins `PRBS_CON6`, right margins
     `PRBS_CON7`; `SCHD_TRAIN_CON0` bit 0 = 0;
   - failure if a fail bit of this rank is set (bits 11:10 and 27:26, bits 13:12 and 29:28; mask 2 for rank
     0, 1 for rank 1), for write also bit 14 or 30, or a margin field reads `0x3ff`. A left-edge failure in
     the read phase is tolerated on the last attempt and only flags that byte;
   - on success: resync pulse. With `out_rd` / `out_wr`: store left + right margin of each byte as two
     16-bit values at `out + 4 + 4r` (a flagged byte stores 2 * right).
   - If all attempts fail, the phase is not applied. The function still returns 0.
5. Apply read phase (both pointers 0), per rank: copy `RD_DESKEW_CENTER`, `RD_DESKEW_LEFT`, `RD_DQS_VWML` into
   their `SW_` registers (`0x7c8..0x7e8`, `0x7f0..0x810`, `0x7c0`; rank 1 `0x820..0x840`, `0x850..0x870`,
   `0x814`). `SW_RD_DQS_VWMC_CSr` (`0x7c4` / `0x818`) = `RD_DQS_VWMC_CSr` with the PRBS offset of each byte
   added, or subtracted when its bit 9 is set (flagged bytes unchanged). Then `CAL_CON0` bit 3 = 1,
   `CAL_CON3` bit 8 (`rd_sw_mode`) = 1, `udelay(1)`, bit 8 = 0.
6. Apply write phase, per rank: `SW_WR_BYTEn_CYC_CSr = WR_BYTEn_CYC_CSr`; the 10 `SW_WR_DESKEWC` words =
   `WR_DESKEWC` with the byte's PRBS offset applied to both 10-bit halves; `SW_WR_DESKEWL = WR_DESKEWL`. Then
   `CAL_CON0` bit 5 = 1, `CAL_CON3` bit 9 = 1, `udelay(1)`, bit 9 = 0.
7. `CAL_CON0 |= 5`, `udelay(1)`, `&= ~5`. `MDLL_CON0` bit 23 = 0. Restore `cal_vtc_en`. Resync pulse.
   `CAL_CON3` bit 6 = 1, `PRBS_CON4 = 0`, `PRBS_CON5 = 0`, bit 6 = 0. Resync pulse. `84050` restores ZQ and
   refresh.

## Low power helpers

- **8d1ac** `lp_rd_delay(info, ch, params)` → value for `DDR_GRF_CHx_CON6.rd_lat_delay`. Reads the running
  set's `DRAMSET1TMG2` (read latency bits 22:16, write latency bits 30:24), `DFITMG0` bits 21:16, for LPDDR5
  also `DFITMG4` bits 31:24 and 23:16, `DFILPCFG0` bit 16, and the gate adjust of the active PHY set
  (`CAL_CON2[15:12]` or `DVFSn_CON2[3:0]`, values above 7 are negative). Scales by the clock ratio (2 or 4).
  Result: `d = rddata_en' + max(a, b)`, `g = (RL - 5 + adj) / 2`; returns 0 if `g + 5 > d + 1`, else
  `d - 4 - g`. `a` and `b` are `3 - x` terms clamped at 0. The exact meaning was not worked out further.
- **8dbb8** `lp_setup(info, ch, params)`: `CON6 = 0xff7f8000 | lp_rd_delay()`; `PWRCTL` bit 9 = 1 if either
  idle setting is used; `PWRCTL[7:4]` = rank mask if `info+0x94` else 0; `PWRCTL[3:0]` = rank mask if
  `info+0x90` else 0; `CON0 = 0x1f001f00`; `CON1 = 0x90c60046`; block `0x2a060000`: word 0 = 2, word `0xc` =
  `0x1f01`.
- **8dccc** `lp_save_disable(info, ch, params)`: saves into `params + 0x138 + ch*0x20` and then writes
  `PWRCTL &= 0xfffbfd00` (wait `operating_mode` = 1), `CON6 = 0x80000000`, `CON0 = 0x1f000000`,
  `CON1 = 0x90c60000`, `PHY_CON0 = 0x40000000`, block words 0 and `0xc` = 0.
- **8ddac** `lp_restore(info, ch, params)`: recomputes `rd_lat_delay`, writes the saved values back with
  their write masks, `PWRCTL` last but one, then the block words.
- **8de78** `lp_clock_gates(info)`: per channel `PHY_CON0 = 0x40004000`, `CLKGATECTL &= ~0x3f`,
  `CON1 = 0x00200020`.
- **8dbac**, **8dbb4**, **8dedc**, **8dee0**: empty (`8dbac` returns 0).

## Other small functions

- **8db6c** `(info, ch, a, b, c)`: if `ADDRMAP1[5:0] + 6 > a + b + c`, set the field to `a + b + c - 6`.
- **8d82c** `(info, params, out)`: builds the memory region list for the next stage (`0xb8` bytes: count,
  base `0x40000000`, then address/size pairs; `+0xa8 |= 2`). Sizes come from `81df8`; a channel with
  `+0x14` set counts 3/4. Not related to frequency.
- **8dee4** `(phy, v)` → actual value: clamp `v` to 106..638, find the first of 64 entries in `phy_vref_tab`
  (`0x3ff93e88`, 16-bit, 106..638 in steps of about 8.3) that is not below `v`, write the index to
  `TESTILP5_DQS0` and `TESTILP5_DQS1` bits 15:10. Used for "RX DQS Vref" (per mille).
- **8df64** `(flag, v)` → the same index without writing; 0 if either argument is 0.
- **91e3c** `udelay(us)`: busy wait on `CNTPCT_EL0`, ticks = `us * CNTFRQ_EL0 / 1000000`.
- **91e64** `timer_init(base, hz, mode)`: returns if `[base+4]` bit 0 is set; else `[4] = 0xffff0000`,
  `[8] = 0`, `[0x4c] = 0x1d`, `[0x44] = 3`, `[0x14] = [0x18] = 0xffffffff`; mode 1: `g = gcd(hz, 0x8000)`,
  `[0xc] = hz/g`, `[0x10] = 0x8000/g`; `[8] = 5`; `[4] = 0x60000 | mode << 1`; `[4] = 0x10001`. Trace lines
  9-19 (base `0x27400000`).
- **91f04** `(hz, mode)`: `CNTFRQ_EL0 = hz`, then `timer_init(0x27400000, hz, mode)`.
- **916f0** `putc`: waits for bit 1 of UART `+0x7c`, writes the byte, and also stores it in a ring buffer at
  `0x3fe70000` (8192 bytes).
- **9174c** number to string (base in `w2`). **917d8** wait for UART idle (`+0x14` bit 6).
- **917f0** UART init: `81648` selects the UART and returns base and baud; divisor 13 for 115200, 2 for
  750000, else 1 (1500000).
- **91894** `puts` (adds CR before LF). **918d4** print unsigned decimal.

## Open points

- `88da0` was never traced. A write trace past the 53rd mode register read would confirm the PLL values, the
  MR16 values (the upper nibble of the stored MR16 byte is unknown), `DVFS_CON`, and the order of the four
  changes.
  The full trace has them: the console lines `change to F1: 534MHz`, `F2: 1320MHz`, `F3: 1968MHz` and
  `F0: 2736MHz` are at its lines 21343, 22309, 23239 and 24454, which confirms the order. The register values
  after each line were not compared with this note; the open trainer trains one set point only
  (`docs/status.md`, "Not done").
- The four `859bc` passes (`0x100`, `1`, `0`, `0x201` with `0x10` / `8`): which trainings they select.
- F1's PHY set (DVFS0) is overwritten by F3. Whether anything later needs F1 in the PHY, or only the saved
  table, is not visible here.
- `info+0x90` / `+0x94` values on this board (they decide `PWRTMG` and `PWRCTL`). They are 0 and 13:
  `1-main-detect.md`, sections 1 and 2.2.
- Purpose of the dummy memory read before a 4:1 to 2:1 change (step 4 of the setup).
- Columns 1..5 of the data rate tables, and `timing_config+0x78`.
- The block at `0x2a060000` / `0x2a070000`, the register `0x26004000`, and `PMU1_GRF + 0x218`.
- The switch has no delay between gating the PHY clock, the divider reset and the mux change, and the DLL
  lock wait has no timeout. A register dump after each `change to Fn` line would show whether another
  implementation of the sequence reaches the same state.

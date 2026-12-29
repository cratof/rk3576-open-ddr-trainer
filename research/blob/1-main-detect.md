# Group 1: entry, main flow and memory detection (ddr-v1.15-b56024d209)

Written 2026-12-26. Addresses are `0x3ffXXXXX`, written as the last five hex digits. "Trace" is
`traces/blob-v1.15-writes-to-mrr53.txt` (line numbers of that file, as `tools/annot.py` prints them) unless
the full trace `traces/blob-v1.15-writes-full.txt` is named. Everything here is from the disassembly; where the
trace confirms a value it says so. Guesses are marked "guess".

Contents: 1 image and globals, 2 config data in the binary, 3 entry and C entry, 4 one-time SoC setup,
5 main (phase order), 6 detection (8ac70), 7 per-channel reset and init (8a404), 8 the read sweep and "ttot",
9 what is left for the next stage, 10 small functions, 11 open points.

## 1. Image layout and globals

- File is 0x14000 bytes, loaded at `0x3ff81000`. Code ends near `91f04`, read-only data follows, `.data` runs to
  `0x3ff95000`, and `.bss` continues past the file to about `0x3ff97398`. Nothing zeroes `.bss` as a whole; the code
  clears the pieces it needs. No stack is set up: the trainer runs on the boot ROM's stack.
- The image is linked for one address: the entry code hangs if the load address is not `0x3ff81000`.
- The binary has names for a few globals only, and the code reaches each of them through a table of pointers.
  These notes use the names:

| Global | Contents |
|---|---|
| `dram_timing_g` | timings computed by `8f120` for the current frequency (u32 fields) |
| `timing_config_g` | input to the timing calculation (section 2.4) |
| `sdram_params_g` | detected geometry and run state (below) |
| `dram_timing_fsp_g`, `timing_config_fsp_g`, `sdram_params_fsp_g` | the same three for the frequency-switch code (`88da0`), used while changing frequency set points |
| `final_sdram_params` | pointer; main stores `&sdram_params_g` in it |
| `dram_info` | register bases and board flags (below) |
| `boot1_parm` | copy of the 32 bytes the boot ROM passes in x0 |
| `phy_vref_tab` | 64 x u16, constant (section 2.6) |
| `eye_scan_params` | eye scan only |
| `printf_buffer` | printf scratch |

Unnamed globals seen in this group: `0x3ff960ac` (u32, forces the read-enable value instead of sweeping; main
clears it), `0x3ff95f60` (u32, "tpbr2pbr 120ns" flag), `0x3ff96768`/`0x3ff9676c` (console log indexes),
`0x3ff96770` (UART base pointer), `0x3ff94c40` (0x1320 bytes, frequency set point data that main copies to DRAM
`0x40100000`).

### `dram_info` (0xb8 bytes), filled by `8e664` and main

| Offset | Value / meaning |
|---|---|
| 0x00, 0x20 | DDRCTL base ch0 `0x28000000`, ch1 `0x29000000` |
| 0x08, 0x28 | DDRPHY base ch0 `0x2a020000`, ch1 `0x2a030000` |
| 0x10, 0x30 | `0x2a060000`, `0x2a070000` (HWLP0/1 in TF-A; not used in this group) |
| 0x18, 0x38 | DDR0_CRU `0x27228000`, DDR1_CRU `0x27230000` |
| 0x40 | PMU1_GRF `0x26026000` |
| 0x48 | CRU `0x27200000` |
| 0x50 | `0x26014000` (CENTER_GRF in TF-A) |
| 0x58 | `0x26004000` (SYS_SGRF in TF-A) |
| 0x70 | `0x27360000` (PMU0 in TF-A) |
| 0x78 | PMU0_GRF `0x26024000` |
| 0x80 | DDR_GRF `0x26012000` |
| 0x88, 0x8c | channel slot 0 and 1: channel number (0, 1) or 0xf = not present. Channel n uses the bases at `n*0x20` |
| 0x90, 0x94 | `sr_idle`, `pd_idle` from the config (0, 0xd) |
| 0x98 | config `info_2t` bit 26: derating enable (sets `DERATECTL0` bit 0 in `868b0`). 1 here |
| 0x9c | `info_2t` bit 27 (1 here; not read in this group) |
| 0xa0 | NOT `info_2t` bit 19: 1 = print training results and mode registers. 0 here |
| 0xa4 | resume only: PLL select (bit 26 of PMU0_GRF+0x48). 0 on cold boot: use the PLL at DDRn_CRU+0x00 |
| 0xa8 | 1 = resume from sleep (PMU0_GRF+0x44 held `0x02468ace`), 0 = cold boot |
| 0xac | config word 5 bits 10:9 (0; passed to `839d0`) |
| 0xb0 | config word 5 bit 18: 1 = skip the ZQ checks. 0 here |
| 0xb4 | config word 5 bit 19: prints "Suitable for Single 1.05V VDD2 rail". 0 here |

### `sdram_params_g` (0x1d0 bytes)

| Offset | Meaning |
|---|---|
| 0x000 | channel 0 geometry, 0x6c bytes (table below) |
| 0x06c | channel 1 geometry |
| 0x0d8 | current frequency in MHz (528 during detection, 2736 after) |
| 0x0dc | DRAM type (7, 8, 9) |
| 0x0e0 | 4 (set by `88598`, not read here) |
| 0x0e4 | return value of the stride function `8d524`, always 0 |
| 0x0fc + 0x14*ch | per-channel mode register shadow, 20 bytes: byte 0 = MR1, 1 = MR2, 2 = MR3, ..., byte 5 = MR12 (the value the sweep expects to read back). Filled by `849c8`, written to the DRAM by `883c8` |
| 0x128 | pointer to the active `timing_config` (`[+0x2c]` = MHz, `[+0x68]` = 0x80 when WCK:CK is 2:1) |
| 0x130 | pointer to the active `dram_timing` (`[0]` = MHz) |
| 0x178 + 4*ch | PHY DLL lock value (`MDLL_CON1[31:21]`) saved by `8ac70` |
| 0x1c8 | saved `CRU_CLKSEL_CON76` (`8d484`) |

Per-channel geometry (0x6c bytes; the fields match Rockchip's `sdram_cap_info`):

| Offset | Field | This board |
|---|---|---|
| 0x00 | rank count | 2 |
| 0x04 | column bits | 10 |
| 0x08 | bank bits (LP5: 4 = BA+BG, LP4: 3) | 4 |
| 0x0c | channel width code: 8 << n bits | 1 (16 bit) |
| 0x10 | die width code: 8 << n bits; 0 = byte mode | 0 (x8) |
| 0x14 | `row_3_4`: 1 for 3/6/12/24 Gb densities | 0 |
| 0x18, 0x1c | row bits of CS0, CS1 | 16, 16 |
| 0x28, 0x2c | copies of the two row counts | 16, 16 |
| 0x38 | `ddrconfig`: index into the address map table `0x3ff92eb0` | 6 |

## 2. Configuration data in the binary

### 2.1 Common info header, `0x3ff92ff0`, 0xb8c bytes

This is Rockchip's `sdram_head_info_index_v2`: the block `ddrbin_tool` edits. Main copies all 0xb8c bytes to DRAM
at the end (section 9). It starts with the tag `0x12345678` and a version (main requires 6). An index follows,
with one entry `{u8 offset_in_words, u8 size_in_words}` per memory type, relative to the header. The entries
that are present:

| Index entry | Size | Block |
|---|---|---|
| global | 8 words | `0x3ff93030`, section 2.2 |
| LPDDR4, LPDDR4X | 13 words each | `0x3ff93050`, `0x3ff93084` |
| LPDDR5 | 13 words | `0x3ff930b8`, section 2.3 |
| LPDDR4 hash, LPDDR5 hash | 8 words each | `0x3ff930ec`, `0x3ff9310c` (section 9) |
| per-channel register list ("ch_perf"), with u16 offset and size | 54 records | `0x3ff9312c`, section 2.7 |
| common register list ("com_perf"), with u16 offset and size | 166 records | `0x3ff933b4`, section 2.7 |

All other index entries (DDR2/3/4/5, LPDDR2/3, skew, dq map) are zero.

### 2.2 Global words, `0x3ff93030`

| Word | Decoded (bits read by the code) |
|---|---|
| 0 `uart_info` | [31:28] UART id 0, [27:24] iomux 0, [23:0] baud 1500000 |
| 1 `sr_pd_info` | [31:16] `sr_idle` 0, [15:0] `pd_idle` 13 -> `PWRTMG` |
| 2 `ch_info` | [27:24] channel mask 3, [23:16] stride type 3 |
| 3 `info_2t` | [8:1] PLL spread 0 = no spread spectrum, [16:9] and [18:17] spread divider and mode, [19] = 1 quiet (no result printing), [23] = 0 no eye scan, [24] = 0, [26] = 1 derating, [27] = 1 |
| 4 | log buffer in DRAM: [31:16] address, [15:12] and [11:8] size, [7:0] area mask 0, [0] = 0 so the final log copy (`91b88`) does nothing |
| 5 | [2:0] = 0 final frequency set point is F0, [4] = 0 train all set points, [8:5] = 8 first DRAM type to try, [10:9] = 0, [18] = 0, [19] = 0. Bits 12 and 14 are set and not read in this group |

Setting word 5 bits [8:5] to 9 would make the trainer try LPDDR5 first (order 9, 7, 8). With 8 the order is
8, 7, 9; any other value gives 7, 8, 9.

### 2.3 LPDDR5 words, `0x3ff930b8` (13 words)

Field positions in words 0, 1, 3, 4, 5, 6, 9 are read from `8a120` and `88598`; the rest is a guess from Rockchip's
`lp4_info` layout and needs the group that owns `82410`/`8f120`/`849c8`.

| Word | Decoded |
|---|---|
| 0 | F0 = 2736 MHz (boot and final), F1 = 534 MHz |
| 1 | F2 = 1320 MHz, F3 = 1968 MHz |
| 2 | F4, F5 unused |
| 3 | drive when ODT is on: PHY DQ 30, PHY CA 30, PHY CK 30, DRAM DQ 40 ohm (byte 3 -> `timing_config+0x4c`) |
| 4 | drive when ODT is off, same order and the same values (byte 3 -> `timing_config+0x4c`) |
| 5 | [7:0] = 40 -> `timing_config+0x50` (DRAM DQ ODT, used above word 6's limit), [15:8] = 40 (PHY ODT, guess), [25:18] = 80 -> `timing_config+0x54` (DRAM CA ODT, used above word 9's limit) |
| 6 | [11:0] = 800: DRAM ODT enabled above 800 MHz; [23:12] = 800 (PHY ODT limit, guess) |
| 7, 8 | slew rate words (guess), both zero |
| 9 | [11:0] = 800: CA ODT enabled above 800 MHz; rest not decoded |
| 10 | byte 3 (0) -> `timing_config+0x5c` for two-rank parts; bytes 0 and 1 not decoded |
| 11 | vref settings when ODT on (guess) |
| 12 | vref settings when ODT off (guess) |

The LPDDR4 block (`0x3ff93050`) and the LPDDR4X block (`0x3ff93084`) have the same layout of 13 words. They
are not decoded here.

### 2.4 Detection preset and band tables

- `0x3ff93ca8` (LPDDR5) and `0x3ff93c68` (LPDDR4/4X): 0x40-byte geometry record. u32 fields:
  `[0]` channel width bits, `[4]` ranks, `[8]`/`[0xc]` CS0/CS1 rows, `[0x10]`/`[0x14]` row copies, `[0x18]` banks,
  `[0x1c]` columns, `[0x20]` die width bits, `[0x24]` row_3_4, `[0x28]` 0x15, `[0x2c]` type, `[0x30]` pointer
  (`0x3ff93be8` for LP5, `0x3ff93b80` for LP4), `[0x38]` MHz.
  The LPDDR5 preset in the file is a 16-bit channel with two ranks, 17 rows in each, 16 banks, 10 columns and
  16-bit dies: that is what detection starts from. `8ac70` overwrites fields 0..0x24 with what it detected
  (channel 0 only) before the final init. `88598` reads the record: with its last argument 0 it copies the
  geometry into both channel records of `sdram_params`; `82410` turns it into `timing_config`.
- `0x3ff93bf8`: LPDDR5 per-frequency band table, 5 entries of 21 bytes, chosen by `84950(type, MHz)`: <= 533,
  <= 800, <= 1600, <= 2133, above. LPDDR4 table at `0x3ff93b90`, 4 entries (<= 400, <= 613, <= 1066, above).
  Bytes used in this group: `[1]` -> `MDLL_CON0` bits 6:5 before DLL start (1 in both passes), `[2]` selects
  drive word 4 instead of word 3, `[9]` -> `timing_config+0x58`, `[0x13]`, `[0x14]` -> `timing_config+0x84`,
  `+0x88`.
- `timing_config` fields set directly by `88598` for LPDDR5: `+0x68` = 0x80 and `+0x6c` = 0x10 when MHz <= 1600
  (WCK:CK 2:1), both 0 above (4:1); `+0x7c` = 2; `+0x90` = 2; `+0x78` = 1 when the latency table entry has no
  second value (tables `0x3ff93d08`, 6 x 24 bytes for 2:1, and `0x3ff93d98`, 10 x 24 bytes for 4:1, keyed by 2 x MHz).

### 2.5 Address map table, `0x3ff92eb0`, 8 entries of 0x28 bytes

Word 0 goes to `ADDRMAP1` (ctl+0x30004), words 1..9 to `ADDRMAP3..ADDRMAP11` (ctl+0x3000c..0x3002c).
LPDDR5 uses entry 6 (two ranks with equal rows) or 2; LPDDR4 uses 4 or 0.
Entry 6: `3f3f3f08 003f0909 00000701 1f010101 01010100 1f090909 09090909 09090909 09090909 00000909`
(trace 1133-1142 confirms). Entry 2: `3f3f3f19 003f0909 00000701 1f010101 01010100 1f080808 08080808 08080808
08080808 00000808`.

### 2.6 `phy_vref_tab`, `0x3ff93e88`

64 x u16: one value per PHY vref code, rising from 106 for code 0 to 638 for code 63 in steps of about 8.
Units are 0.1 % (10.6 % to 63.8 %), a guess from the "Vref:%d.%d%%" prints. Not read in this group. The open
trainer has the same table as `phy_vref_tab` in `src/train.c`.

### 2.7 Register lists

- "com_perf", `0x3ff933b4`: 166 records `{address, clear mask, set bits}`; `8d3e0` applies
  `reg = (reg & ~mask) | set` to each address inside `0x27f00000..0x27ffffff`, `0x26010000..0x26013fff` or
  `0x26018000..0x26019fff`. 23 records are valid (trace 2455-2477): `0x2601000c` = `003f0724` after the write,
  `0x2601806c..78` set `01ff0101`, `DDR_GRF_COMMON_CON5` = `40104010`, `DDR_GRF_CHx_CON13` = `1f1f0001`,
  `CON14` = `000020c2`, `CON16` = `1f7f1f02`, `CON19` = `711f001f`, `CON15` = `1f1f0001`, `0x27f00208` = `0404`,
  `0x27f03008` = `0101`, `0x27f13008` = `0303`, `0x27f08098`, `0x27f08118`, `0x27f18898`, `0x27f18918` = 1.
  Applied once, in the final pass of `8a404`.
- "ch_perf", `0x3ff9312c`, 54 records: applied by `8d1ac` (other group).

## 3. Entry and C entry

### `81000` entry (`81000`..`81038`)

1. Push x0, x4, x29, x30 on the caller's stack.
2. Call `8102c` (returns its own return address in x0); compare `x0 & ~0xff` with the literal at `81038`
   (`0x3ff81000`). Not equal: loop forever at `8101c`.
3. Pop the four registers and branch (not call) to `91d64`. x0 (boot ROM parameter pointer) and x30 are those of
   the boot ROM, so the `ret` of `91d64` returns to the boot ROM.

`8102c` returns the link register, that is the address of the instruction after the call.

### `91d64` C entry (map.txt lists it under `91d5c`); argument x0 = boot ROM parameter block; returns w0

`91d54` and `91d5c` are stubs returning 0; `819b4` is a stub returning 0.

1. Read `0x26024040` (PMU0_GRF OS_REG16, the boot mode register) and `0x3ff80010` (boot ROM's boot source id,
   10 = USB). If the register holds `0xef08a53c` (Rockchip's "enter boot ROM download" value) and the boot source is
   a storage device (not 10 and <= 0x80): return -1 at once, so the boot ROM falls back to download mode.
2. `8c26c(x0)`: copy 32 bytes from x0 to `boot1_parm`.
3. `818e0()`: SoC setup (section 4).
4. `8196c(x0)`: write `0x26024000` = `0x00060000`. If `x0 != 0` and `[x0+8] & 0xf00` is nonzero: write
   `0x2722032c` = `0x00400000` and return 1000000000, else return 24000000.
5. `91f04(freq, 1)`: `CNTFRQ_EL0 = freq`, then `91e64(0x27400000, freq, 1)` starts the timer at `0x27400000` if
   its enable bit is clear (trace 9-19: `+4` = `ffff0000`, `+8` = 0, `+0x4c` = 0x1d, `+0x44` = 3, `+0x14`/`+0x18` =
   `ffffffff`, `+0xc` = 0xb71b and `+0x10` = 0x40 (24 MHz / 32768 as a reduced fraction), `+8` = 5,
   `+4` = `00060002`, `+4` = `00010001`). `udelay` (`91e3c`) uses `CNTPCT_EL0` and `CNTFRQ_EL0`.
6. `917f0()`: console. `81648` returns the UART base and baud rate: only UART id 0 gets a base (`0x2ad40000`);
   with the 24 MHz crystal (`CRU+0x3a0` bit 12 clear) it writes `CRU+0x3f0` = `0x07ff0300`, waits 11 us, then
   sets the pins: iomux 0 -> `0x26042010` = `0x000f0009`, `0x00f00090`, `0x26042030` = `0x0c000c00`; iomux 1 ->
   `0x26044040` = `0x00f00090`, `0x000f0009`. (With bit 12 set it first programs a PLL at `CRU+0x1c0`; not our
   board.) `917f0` then resets the UART (`+0x88` = 7, 1 us, 0), `+0xc` = 0x83, divisor (`+0`) 1 for 1500000
   (13 for 115200, 2 for 750000), `+0xc` = 3, `+0x98` = 1.
7. Print the banner at `0x3ff94ab8`.
8. `819bc()`: `81768()` (chip check, prints "In"); if that returns 0 call main `8cbac()`. Returns 0 on success.
9. On failure print "ERR". Always `ic ialluis; isb`, return to the boot ROM (0 = success, -1 = failure).

### `81768` chip check ("In")

1. OTP controller at `0x2a580000`: `+0x84` = 0xf, `+0x04` = `0x04c01000`, `+0x08` = 1; poll `+0x84` bits 1:0 = 3,
   1 us apart, at most 10001 times ("!!!otp err", return -1); write 3 to `+0x84`; read `+0x20` (id) and
   `+0x28` (variant, low 16 bits).
2. Accept: id = 0 and variant = 0 (blank), or id = `0x76354b52` ("RK" 35 76) with variant 0x101, 0x10a or 0x10d.
   Print "In\n", write `0x26004300` = `0x80078007` (trace 26), return 0.
3. id = `0x76354b52` and variant 0x113: print "In"; if booted from storage also start the watchdog at
   `0x2a4c0000` (`+4` = 0xc, `+0` = 9, `+0xc` = 0x76); write `0x26004300` = `0x800f800f`; return 0.
4. Anything else: print "ln\n" (lower-case L) and return -1.

## 4. One-time SoC setup (trace lines 1-40)

Block names for `0x2600xxxx` come from TF-A's address list in `research/prior-art.md`; the TRM we have has no
chapter for them, so register names are unknown.

| Trace | Code | Address | Value | What |
|---|---|---|---|---|
| 1 | `818f8` | `0x26005004` | `\|= 0x7000` (read back 0x7007) | SYS_SGRF firewall block. Guess: lets one more bus master reach DRAM |
| 2 | `81908` | `0x26005140` | `0xffff3fff` | same block |
| 3-4 | `81914`..`8192c` | `0x26005a80` | `0x00380038`, wait `0x26005ab0` bits 5:3 = 7, then `0x00380000` | same block; a request with an acknowledge |
| 5 | `8193c` | `0x2601000c` | `0x07000700` | CCI_GRF+0xc bits 10:8 |
| 6 | `8194c` | `0x26000004` | `0x00040000` | PMU0_SGRF+4, clear bit 2 |
| 7 | `81960` | `0x2602601c` | `0x016e3600` | PMU1_GRF+0x1c = 24000000 (a plain number, not a masked write) |
| 8 | `81978` | `0x26024000` | `0x00060000` | PMU0_GRF+0, clear bits 2:1 |
| 9-19 | `91e64` | `0x27400000..` | see section 3 | timer |
| 20-23 | `81648` | `0x272003f0`, `0x26042010`, `0x26042030` | see section 3 | UART clock and pins (PMU1_IOC) |
| 26 | `81804` | `0x26004300` | `0x80078007` | SYS_SGRF+0x300 after the chip check |
| 27-37 | `8d4b4` | `0x26004000..`, `0x27500000` | below | default memory map: no stride |
| 38-39 | `82e88` | `0x26024010` | `0x00cc0000`, 1 us, `0x00330000` | release DDR pad retention (PMU0_GRF_SOC_CON4) |
| 40 | `8d484` | `0x27200430` | `0x007f0047` | `CRU_CLKSEL_CON76`, start of the first `8a404` |

### `8d4b4(dram_info)` default map

SYS_SGRF = `[dram_info+0x58]` = `0x26004000`.

1. `+0x38` = `0x0fff0088`; `+0x6c` = `0x00070000`.
2. `+0x00` = 2; `+0x04`, `+0x08`, `+0x0c`, `+0x10`, `+0x14` = 0.
3. `+0x6c` = `0x00070007`; wait until `0x26004240` bits 13:12 = 3.
4. `0x27500000 |= 0x20000000` (read, or, write).
5. `+0x6c` = `0x00700070`.

With this map channel 0 is at `0x40000000` and channel 1 at `0x4_4000_0000` (main's memory test relies on it).
Steps 3-5 look like "request an update of the address decoder, wait for both channels to acknowledge, commit";
`0x27500000` is not in any list we have.

## 5. `8cbac` main; no arguments; returns 0 or -1

Phase order with the function for each phase. "cfg" is the header at `0x3ff92ff0`, "g" its global words.

1. `8e664(dram_info)`: store the register bases. Clear `0x3ff960ac` and `0x3ff95f60`.
   `final_sdram_params = &sdram_params_g`.
2. Validate cfg: version 6; global size 8; LPDDR4, LPDDR4X, LPDDR5 sizes 13; offsets of global, LPDDR4, LPDDR4X,
   LPDDR5 and both hash blocks nonzero. Else print "common info error", "error", return -1.
3. If `STAT` of channel 0 (`0x28010014`) bits 2:0 are not 0, print "pd/pu vd_ddr" (the controller was not reset;
   it carries on).
4. Copy board flags from g into `dram_info` 0x90..0xb4 (section 1). Build the type order (section 2.2).
5. `8d4b4(dram_info)`: default memory map (section 4).
6. Resume check: if PMU0_GRF+0x44 = `0x02468ace`: `dram_info.a8` = 1, `a4` = bit 26 of PMU0_GRF+0x48, write
   `0x13579bdf` to +0x44. Otherwise `a4` = `a8` = 0 and `82e88(dram_info)` releases the pad retention.
7. Detection loop, up to three types (on resume the type is PMU0_GRF+0x48 bits 31:27 every time):
   - `memset(sdram_params_g, 0, 0x1d0)`.
   - `dram_info.88` = 0 if channel mask bit 0 else 0xf; `.8c` = 1 if mask bit 1 else 0xf. Slot 0 absent:
     "channel 0 unavailable", "error", return -1.
   - `82e1c(type)`: pointer to that type's config words; null means try the next type.
   - `88598(sdram_params_g, timing_config_g, dram_timing_g, 0x210, type, 0)`: load the preset geometry and compute
     timings for 528 MHz. Nonzero: "spec timing unsupported", "error", return -1.
   - `8ac70(dram_info, sdram_params_g)` (section 6). 0 ends the loop.
   - After three failures: "unknown device ...", "error", return -1.
8. Cold boot only, simple data-line test for each present channel: base = `0x40000000 + (channel << 34)`; two
   passes; write `1 << i` (pass 0) or its complement (pass 1) to word i for i = 0..15, then read all 16 back and
   check only bit i of word i. A mismatch prints a line with the channel, the data line and the two values; any mismatch ends with
   "error", return -1.
9. LPDDR4/4X only (and `dram_info.b0` = 0): `83f88` ZQ check. LP4 branch, skipped.
10. `8c294(sdram_params_g, dram_info, g)`: full training at the boot frequency (prints the Vref lines). Other group.
11. If g word 5 bit 4 is clear (our case): `8a120(dram_info, sdram_params_g)` trains the other set points
    (section 10). If set: no other set points, and `DDRn_CRU+0x24` = `0x20002000` on both channels (power down
    the second PLL).
12. If `info_2t` bit 23: `82f24()` eye scan; it never returns (section 10). Not our case.
13. `83510()` -> `8d524(dram_info, sdram_params_g, hash words, stride type)`: final memory map (section 9).
    Result (0) to `sdram_params+0xe4`.
14. Cold boot and step 11 ran: `memcpy(0x40100000, 0x3ff94c40, 0x1320)`.
15. Resume: print "jump to 0x40060000", call `0x40060000`, never return.
16. Cold boot: `8333c()` writes the ATAGS (section 9); `8de78(dram_info)` enables clock gating;
    `82618(0x40104000, cfg, 0xb8c, type)` copies the config to DRAM; print "out";
    `91b88(g word 4)` (no-op here); return 0.

## 6. `8ac70(dram_info, sdram_params)` detection and first init; returns 0 or nonzero

x20 = `dram_info`, x19 = `sdram_params`, w22 = type, w21 = MHz (528).

### 6.1 Resume branch (`dram_info.a8` = 1), `8acbc`..`8ae74`

No probing. For each channel n: MR8 byte = `(PMU0_GRF+0x4c >> 8n) & 0xff`; zero means absent (slot = 0xf).
Otherwise rank = 1 + bit n of PMU0_GRF+0x48, die width code = bit 12+n, width code = 1, LP5: bank 4 and
CS0 rows = `(((mr8 >> 2) & 0xf) + 1) / 2 + 13` (+1 if `mr8 >> 6` = 1), columns 10, `row_3_4` = bit 2 of MR8.
CS1 rows: CS0 rows - 1 if bit 4+n, + 1 if bit 8+n, else equal; 0 with one rank. Then continue at 6.3.

### 6.2 Cold boot, per type

1. `8a404(dram_info, sdram_params, 0)` (section 7): reset and init both channels, switch to the PLL at 528 MHz.
   Nonzero: return it.
2. For slot i = 0, 1 with channel ch (skip 0xf):
   a. `859bc(dram_info, ch, 0, sdram_params, 0, 0, mask, 1, 0xff)` with mask 0x18 for LPDDR5 (0x10 for LP4).
      Bit 4 is the read sweep of section 8 (prints "chN ttotM"); bit 3 is a further PHY step (other group).
      - Fails on channel 0: return the error with no message. This is how a wrong type is rejected.
      - Fails on another channel: mark this slot and the next 0xf, print the type name and
        ": may be ch%d soldering abnormality", return the error (for channel number 2 the error is dropped).
   b. LP4 branch (`8afb0`..`8b070`, MR14 checks), skipped.
   c. If 533 <= MHz <= 1065: PHY `+0x04 |= 0x20`, `+0x10 |= 0x200`, resync pulse (`82870`), `+0x10 &= ~0x200`.
      Not taken at 528.
   d. Geometry of channel ch (cap = `sdram_params + ch*0x6c`), all reads through `83c40` byte 0:
      - `cap.bw` = 1.
      - `mr8 = MRR(rank 0, MR8)`. LPDDR5: `cap.bk` = 4, `cap.cs0_row = (((mr8 >> 2) & 0xf) + 1) / 2 + 13`.
        (LP4: bk 3, + 14.) `cap.col` = 10. `cap.dbw` = 1.
      - If `(mr8 >> 6) & 3` = 1 (byte mode): `cap.dbw` = 0, `cs0_row += 1`.
      - `cap.row_3_4` = bit 2 of MR8 (density code is odd).
      - Save `PWRCTL` (ctl+0x10180), write 0 (trace 1775).
      - Second rank present? At MHz <= 799: read MR12, MR5, MR14 from rank 0 and rank 1 (in that order,
        trace 1776-1801); any pair that differs in the low 8 bits means no second rank. At >= 800 MHz instead:
        `859bc(dram_info, ch, 1, sdram_params, 0, 0, 0x10, 1, 0xff)` must return 0.
        No second rank: `cs1_row` = 0, rank = 1.
      - Second rank: `mr8b = MRR(rank 1, MR8)`; `cs1_row` by the same formula.
        - Rank 1 in byte mode, rank 0 x16: read MR0 of rank 0; bit 1 set -> print "CS0 (x16 mode) use byte mode
          latency.", treat as byte mode; clear -> print "L2869: CH%d CS0 x16 mode and CS1 x8 mode, but CS0 do
          not support byte mode latency!", return -1.
        - Rank 1 in byte mode (any rank 0 after the above): `cap.dbw` = 0, `cs1_row += 1`.
        - Rank 1 x16, rank 0 byte mode: read MR0 of rank 1; bit 1 set -> "CS1 (x16 mode) use byte mode latency.";
          clear -> the mirror-image error (line 2883), return -1.
        - rank = 2.
      - Store `cap.rank`; restore `PWRCTL`; copy `cs0_row`, `cs1_row` to +0x28, +0x2c.

On this board (trace 1770-1811): MR8 = 0x50 on both ranks, so density code 4, byte mode: 13 + 2 + 1 = 16 rows,
10 columns, 16 banks, die width 8, two ranks: 2 GB per rank, 4 GB per channel.

### 6.3 After detection (`8ad10`, also the resume path)

1. Write channel 0's result into the preset record (`0x3ff93ca8` for LPDDR5): width bits, ranks, rows, row copies,
   banks, columns, die width bits, row_3_4 (section 2.4).
2. `cfgw = 82e1c(type)`; `f = 84080(dram_info, 0, 0, cfgw[0] & 0xfff, 0)`: round F0 (2736) to what the PLL can
   make, without touching the PLL. Returns 2736.
3. `88598(sdram_params, timing_config_g, dram_timing_g, f, type, 1)`: timings for 2736 MHz with the real
   geometry. Nonzero: return.
4. `8a404(dram_info, sdram_params, 1)`: reset and init both channels again, this time ending at 2736 MHz, and
   apply the "com_perf" register list (trace from 2102).
5. Resume only (`8b8f4`): for each channel `PWRCTL |= 0x800` and wait `STAT & 0x23` = 0x23; `82e88` (release pad
   retention); then for each channel `PWRCTL &= ~0x800`, wait `STAT[1:0]` = 1, LPDDR5: MR28 = 4 to both ranks,
   1 us, `ZQCTL0` bit 31 set, controller ZQ command (`826e0`), bit 31 clear.
6. For each channel:
   - `859bc(dram_info, ch, rank == 2 ? 3 : 0, sdram_params, 0, 0, 0x18, 1, 0xff)`: sweep again (prints "chN ttot8").
   - The 533..1065 MHz PHY pulse as in 6.2 c (not taken at 2736).
   - `85214(sdram_params, dram_info, ch, rank, 0, 0)` (other group).
   - `v = MDLL_CON1 (phy+0xb4) >> 21`; save to `sdram_params+0x178+4*ch`; `MDLL_CON2` (phy+0xafc) bits 10:0 = v;
     pulse `MDLL_CON1` bit 17 (trace 2971-2973: v = 0xba).
   - `88578(dram_info, ch, sdram_params)`: prints "LPDDR5, 2736MHz" (first channel) and the "channel[n] BW=..." line.
7. If printing is on (`dram_info.a0` = 1, or `info_2t` bit 23): `83558` per channel. Off here.
8. `MRR(channel 0, rank 0, MR5)`; print "Manufacturer ID:0x%x" (0x6 here). If it is 0xff and the type is LPDDR5:
   read MR6 and MR8; MR6 = 0x08 with density code 5 sets `0x3ff95f60` = 1 and prints "tpbr2pbr 120ns".
9. If `dram_info.a0` = 1: `83c9c` prints the mode registers.
10. LPDDR5 and `dram_info.b0` = 0, ZQ master check: read MR4 of rank 0 (and rank 1 if present) of every channel;
    count readings with bit 6 set. The count must equal `(channels + 1) / 2`, i.e. 1 for one or two channels.
    Otherwise print "!!!!!!ERR: Not a master die, zq_master=%d" and each MR4, then hang forever if the boot source
    is USB (or > 0x80); from storage it carries on.
11. `868b0(dram_info, sdram_params)`: save the result for later stages (section 9).
12. LPDDR5: `826a8(dram_info)` writes OS_REG6. Return 0.

## 7. `8a404(dram_info, sdram_params, final)` reset and init of all channels; returns 0

`final` = 0 for the detection pass (ends at 528 MHz), 1 for the last pass (ends at 2736 MHz). Trace 1042-1524
(detection, LPDDR5) and 2102-2681 (final). Names of the `CRU` reset bits are not in our TRM extract.

1. `8d484(dram_info, sdram_params, 1)`: save `CRU_CLKSEL_CON76` (`0x27200430`) to `sdram_params+0x1c8`, write
   `0x007f0047`.
2. For each channel ch (GRF = DDR_GRF, `PHY_CON0` = GRF+0x530+4*ch, CRUn = DDRn_CRU):
   1. `84080(dram_info, ch, dram_info.a4, 24, 1)`: PLL to bypass, `CRUn+0x00` = `0x80008000`.
   2. Reset sequence:
      - `CRUn+0xa00` (`SOFTRST_CON00`) = `0x00160016`: assert `presetn_ddrphy`, `resetn_ddrphy2x`,
        `resetn_ddrphy2xdiv`; 10 us.
      - `CRUn+0xa00` = `0x00100000`: release `presetn_ddrphy`.
      - `CRU+0xa54` (ch0, value `0x00400040`) or `CRU+0xa58` (ch1, `0x00040004`): assert one reset
        (`CRU_SOFTRST_CON21` bit 6 / `CON22` bit 2).
      - `PHY_CON0` = `0x00080000` (`ddrphy2xclkgate_enable` = 0).
      - `CRUn+0xa00` = `0x00040000`: release `resetn_ddrphy2x`; 5 us.
      - `PHY_CON0` = `0x00080008`; 5 us.
      - `CRUn+0xa00` = `0x00020000`: release `resetn_ddrphy2xdiv`.
      - `CRU+0xa64` (ch0) / `CRU+0xa68` (ch1) = `0x007f007f`: assert 7 resets (`CRU_SOFTRST_CON25/26`); 5 us.
      - `CRU+0xa54/58` = `0x00400000` / `0x00040000`: release the first one; 5 us.
      - `PHY_CON0` = `0x00080000`; `CRUn+0xa00` = `0x00020002`: assert `resetn_ddrphy2xdiv` again.
      - `8823c(dram_info, ch, sdram_params, 1, 0)`: PHY clock mode and `GNR_CON0` (other group; trace 1055-1056).
      - `CRUn+0xa00` = `0x00020000`; `PHY_CON0` = `0x00080008`.
      - `CRU+0xa54` = `0x00080008` (ch0) or `CRU+0xa58` = `0x00010001` (ch1); 10 us; release it
        (`0x00080000` / `0x00010000`); 50 us.
   3. `875d0(dram_info, ch, sdram_params, final)`: controller register init (other group).
   4. `PWRTMG` (ctl+0xd0c) = `(old & 0xff00ffe0) | (sr_idle << 16) | (pd_idle & 0x1f)` -> `0x0000000d`.
      `ZQCTL0 |= 0x80000000`. `MSTR2 &= ~3`.
   5. `849c8(dram_info, ch, sdram_params, 0, 0, 0)` (other group; trace 1124-1132).
   6. Address map. `same = (cs0_row == cs1_row) && rank != 1`. LPDDR5: `ddrconfig = same ? 6 : 2` (LP4: 4 : 0).
      Store in `cap+0x38`. `ADDRMAP1` = entry word 0; `8215c` copies words 1..9 to `ADDRMAP3..11`.
      - `maxrow = max(cs0_row, cs1_row)`. If `maxrow > 17`: `ADDRMAP7[28:24] = ADDRMAP7[4:0]`.
      - For r = 18 down to `maxrow + 1`: set the 5-bit map field of row bit r-1 to 0x1f (unused):
        r = 18 `ADDRMAP7[28:24]`, 17 `[20:16]`, 16 `[12:8]`, 15 `[4:0]`, then `ADDRMAP8` the same way.
        Trace: 17 rows -> `1f090909`; 16 rows -> then `1f1f0909`.
      - One rank: `ADDRMAP1 |= 0x3f` (no rank bit). Two ranks: `8db6c`: if `ADDRMAP1[5:0] + 6 > col + bk + maxrow`
        then `ADDRMAP1[5:0] = col + bk + maxrow - 6` (not taken here: the field stays 8).
      - If `row_3_4` and `cs0_row > 13`: `ADDRMAP12` (ctl+0x30030) = `cs0_row - 13`.
   7. `CRU+0xa64/68` = `0x007f0000`: release the 7 resets.
   8. `OPCTRL1 |= 2`; `PCTRL_PORT0..4` (ctl+0x20090 + n*0x1000) bit 0 = 0; `SWCTL` = 0; `DFIMISC &= ~1`;
      `839b8` (`SWCTL` = 1, wait `SWSTAT` bit 0); `PCTRL_PORT0..4` bit 0 = 1; `OPCTRL1 &= ~2`.
   9. `8823c(dram_info, ch, sdram_params, 0, final)`: rest of the PHY init (other group).
   10. LPDDR5: `MRCTRL0 |= 8` (trace: 0x38).
3. `final` only: `8d3e0(cfg)` applies the "com_perf" list (section 2.7).
4. For each channel: `MDLL_CON0` (phy+0xb0) `&= ~0x20`; `SWCTL` = 0; `DFIMISC |= 0x20` (`dfi_init_start`);
   `839b8`; wait `DFISTAT` bit 0 = 1.
5. For each channel: `SWCTL` = 0; `DFIMISC &= ~0x20`; `DFIMISC |= 1`; `839b8`.
6. LPDDR5: wait 2210 us.
7. For each channel:
   - LPDDR5: PHY resync pulse (`82870`); `DDR_GRF_CHx_CON2` (GRF+0x008 / +0x108) = `0x00ff00ff` then
     `0x00ff0000` (all four `pre_dfi0_cs_combo` phases high, then low: a chip-select pulse); 2 us;
     `883c8(ctl, ch, sdram_params)` writes the mode registers; `MRCTRL0 &= ~8`; `ZQCTL0` bit 31 set,
     `826e0` (wait `OPCTRLSTAT` bit 16 clear, `OPCTRLCMD |= 0x10000`, wait clear), `ZQCTL0` bit 31 clear.
   - Wait `STAT[2:0]` = 1.
   - LP4 and cold boot: MR13, MR11, MR12, MR14, MR22 writes. LP4 branch, skipped.
   - PHY ZQ calibration: `ZQ_CON2` (phy+0x3d0) low 16 bits = 7; `ZQ_CON0` (phy+0x3c8) clear bit 3, set bits 2
     and 18; `ZQ_CON0 |= 2`; wait `ZQ_CON1` (phy+0x3cc) bit 0; `ZQ_CON0` clear bits 1 and 18.
     Trace: `001e0007`, `7f847404`, `7f847406`, `7f807404`.
   - `8442c(dram_info, ch, &sdram_params.dramtype, dram_info.a4, 2 * MHz)`: frequency change to the PLL
     (other group; trace 1403-1424). Note the argument is twice the frequency in `sdram_params+0xd8`.
8. `8d484(dram_info, sdram_params, 0)`: restore `CRU_CLKSEL_CON76` (`0xffff0085`).
9. For each channel: `p = 84950(type, MHz)`; `PHY_CON0` = `0x00200020`, `0x00100010` (`dfi_init_complete` = 1 and
   its select = 1: the controller sees "complete" from the GRF); `MDLL_CON0[6:5] = p[1]`; `MDLL_CON0 |= 0x40`;
   wait `MDLL_CON1` bit 18; `PHY_CON0` = `0x00100000`, `0x00200000`.

## 8. The read sweep and "ttot" (`859bc` bit 4, code `86164`..`86468`)

Runs when the training mask has bit 4, the rank argument is 0 or 3, argument 7 is nonzero and the stack argument's
low byte is not 1. ctl = controller, phy = PHY of the channel, f = `[sdram_params+0x130][0]` (MHz),
`r21 = ([sdram_params+0x128][0x68] == 0x80)` (WCK:CK is 2:1), RL = `GNR_CON0[5:0]` (8 in the 528 MHz pass).

"ttot" is the value of `phy_t_rddata_en`, `SCHD_TIME_CON0` (phy+0xa2c) bits 10:6: the delay from read latency to
the PHY's read-enable. The TRM requires RL + `phy_t_rddata_en` to be even.

1. If `0x3ff960ac` is nonzero the value is computed, not swept:
   `ttot = (0x40d990 / f + [0x3ff960ac]) * (r21 ? f/2 : f/4) / 1000000`. Main clears this global, so not used.
2. Start `i` = 2 if RL is even, 1 if odd; step 2; last value 18 (nine values at most). `min` = 0xff, `max` = 0.
3. For each `i`:
   - `SCHD_TIME_CON0[10:6] = i`.
   - f <= 799, LPDDR5: `SWCTL` = 0; `DFITMG0` (ctl + set*0x100000 + 0x580) bits 21:16 =
     `(RL + i) * (r21 ? 2 : 4)`; `839b8`; `MRR(rank 0, byte 0, MR12)`; pass if it equals the MR12 shadow byte
     `sdram_params[0xfc + 0x14*ch + 5]`, i.e. the value the trainer wrote to MR12 itself (0x50).
     (LP4: expected value is the low 16 bits of ctl+0x508, `DFITMG0` field = RL - 3 + i.)
   - f >= 800: pass if `82bf0([sdram_params+0x130], dram_info, ch, 0, 0xff)` returns 0 (PHY-driven test, other
     group).
   - On pass: `min = min(min, i)`, `max = max(max, i)`.
4. No pass at all: return -1. That is the only failure.
5. `ttot = min(min + 2, max)` (max capped at 18); if RL + ttot is odd, subtract 1. Print "ch%d ttot%d".
6. Program it: `SCHD_TIME_CON0[10:6] = ttot`; `PRBS_CON1` (phy+0x688) bits 8:5 = 8; LPDDR5 `DFITMG0[21:16] =
   (RL + ttot) * (r21 ? 2 : 4)` with the `SWCTL` bracket (LP4: RL - 3 + ttot).
7. Continue with `82bf0(..., rank argument, 0xff)` and, if the mask has bit 3, the next PHY step.

Trace 1529-1615, channel 0 at 528 MHz: i = 2..18 gives `DFITMG0` 0x14, 0x18, ... 0x34; ttot 6 gives 0x1c.
`blob-sequence.md` found the first good read at 0x18, so min = 4 and ttot = 6. At 2736 MHz both channels print
ttot8.

`84010(ctl)` and `84050(ctl, flag)` bracket every `859bc` call: `84010` sets `ZQCTL0` bit 31 if it was clear
(returns 1 if it did), sets `RFSHCTL0` bit 0 (`dis_auto_refresh`) and toggles bit 4; `84050` clears `ZQCTL0`
bit 31 if flag, clears `RFSHCTL0` bit 0 and toggles bit 4.

## 9. What is left for the next boot stage

### PMU registers (`868b0`, `826a8`), values from the full trace, lines 3249-3283

| Register | Value | Content |
|---|---|---|
| PMU0_GRF+0x48 (OS_REG18) | `0x48000003` | for resume: type << 27; per channel n: bit n = rank - 1, bit 12+n = die width code, bit 8+n set if `cs1_row - 1 == cs0_row`, bit 4+n set if `cs0_row == cs1_row + 1` |
| PMU0_GRF+0x4c (OS_REG19) | `0x00005050` | for resume: MR8 of rank 0, one byte per channel |
| PMU1_GRF+0x208 (OS_REG2) | `0x3bf63bf6` | Rockchip `sys_reg2` (from `82180`): per channel 16 bits: die width, width, CS1 rows, CS0 rows, banks, columns, ranks; bits 28, 29 channel present; bits 15:13 type low bits |
| PMU1_GRF+0x20c (OS_REG3) | `0x30001005` | `sys_reg3`: version 3, bits 13:12 type high bits, bits 1:0 and 3:2 CS1 column code per channel (bit names from U-Boot's `sdram_common.h`, not re-derived from `82180`) |
| PMU1_GRF+0x210, +0x214 (OS_REG4, 5) | 0 | written as 0 |
| PMU1_GRF+0x218 (OS_REG6) | `0x00000001` | bit 0 = `TMGCFG` bit 0 of the current set point (1 = 1:4), bit 1 = PHY `CAL_CON0` bit 15 |

After the first channel OS_REG2/3 are `0x10003bf6` / `0x30001001`; the second channel completes them.
`868b0` also does per channel: `839d0` (controller settings that depend on size, other group), `DERATECTL0 |= 1`
when `dram_info.98`, and `8dbb8` (per-channel register list). PMU0_GRF+0x44 is written `0x13579bdf` only on resume.

### Memory map in SYS_SGRF (`8d524`, tail-called from `83510`)

Arguments: `dram_info`, `sdram_params`, hash words (LPDDR5: `0x3ff9310c` = `0, 0, 0x800, 0x2000, 0x44000, 0x88000,
0, 0`), stride type (g `ch_info` byte 2 = 3). `c` = channel 0 `ddrconfig`. If channel 1 is absent, or the two
channels differ in `ddrconfig` or row counts, stride is forced to 0.

1. `mask` = `0x0ffffc00` if c = 0; `0x1ffff000` if c > 4 and c != 8; else `0x0ffff800`.
2. `+0x38` = `0x0fff0000 |` (`0x1f8` if stride != 0; else `0x88` with two channels, `0x48` with one).
   (If stride type is 6 and c != 2: stride becomes 6 for c = 6, 8, 9 and 5 otherwise.) `+0x6c` = `0x00070000`.
3. Stride 0: `+0x00` = 2, `+0x04..+0x14` = 0.
4. Otherwise `+0x00` = `(c << 8) | (stride << 4) | 3`; `s` = 8 if c is 2, 6, 8 or 9, else 7; then the
   five mask registers, each `(mask & hash[k]) | (bit << s)`:
   - c in 1, 3, 5, 7: `+0x04` hash[2], bit 1; `+0x08` hash[3], 2; `+0x0c` hash[4], 4; `+0x10` hash[5], 8;
     `+0x14` hash[6], 16 if c > 3 else 0.
   - other c: `+0x04` = 0; with `k0` = 2 for c in 0, 4 and 3 otherwise: `+0x08` hash[k0], 1; `+0x0c` hash[k0+1], 2;
     `+0x10` hash[k0+2], 4; `+0x14` = 0 for c in 0, 2, 8, else hash[6], 8.
5. `+0x6c` = `0x00070007`; wait `0x26004240` bits 13:12 = 3; `0x27500000 |= 0x20000000`; `+0x6c` = `0x00700070`.
6. Print "stride=0x%x, ddr_config=0x%x" (`+0x00` bits 7:4 and 11:8) and the five mask registers.

For this board (c = 6, stride 3) that gives `+0x38` = `0x0fff01f8`, `+0x00` = `0x633`, `+0x04` = 0,
`+0x08` = `0x2100`, `+0x0c` = `0x44200`, `+0x10` = `0x88400`, `+0x14` = `0x800`. This was a prediction from
the code when it was written; the full trace shows exactly these writes (lines 25692-25699) and the two
console lines (25703-25704).

### Data written to DRAM

| Address | Size | Content | By |
|---|---|---|---|
| `0x40100000` | 0x1320 | frequency set point data from `0x3ff94c40` (filled during `8a120`) | main step 14 |
| `0x40104000` | 16 + 0xb8c | `{u32 0xb8c, u32 type, 8 bytes not initialised}` then the whole config header | `82618` |
| `0x401fe000` | up to 0x2000 | Rockchip ATAGS | `8333c` |

ATAGS (`81b70` appends; each tag is `{u32 words, u32 magic, payload, u32 hash}`, list starts with
`{5, 0x54410001, 0, 0, 0}` and ends with two zero words; `81cf0` first clears 0x32c bytes if an old list is there):

- `0x54410050` serial: version 0, enable 1, u64 base `0x2ad40000`, baud 1500000, iomux 0, id 0.
- `0x54410052` DDR memory, 0xb8 bytes from `8d82c`: `count`, `version` 0, then u64 bases followed by u64 sizes,
  `flags |= 2` at +0xa8. With stride on and equal channels: count 1, base `0x40000000`, size = both channels
  together (8 GB here). With stride off and two channels: channel 1 is listed at `0x4_4000_0000`.
- `0x54410059` log area (`91cc0`): version 1 and eight `{address, size}` pairs, all zero here.
- `0x54410058` boot ROM parameters: version 0 and the first four words of `boot1_parm`.
- `0x5441005a` firmware version (`82658`): string "ddr-v1.15-b56024d209".

### Clock gating at the end (`8de78`)

For each channel: `DDR_GRF_CHx_PHY_CON0` = `0x40004000` (`ddrphy_pclk_cg_en`), `CLKGATECTL` (ctl+0x1018c)
`&= ~0x3f`, `DDR_GRF_CHx_CON1` = `0x00200020`.

### Return to the boot ROM

`91d64` returns 0 with the instruction cache invalidated. Nothing else is handed over in registers.

## 10. Remaining functions of the group

- `81040`, `810e4`, `8110c`, `81140`, `81208`: driver for a hardware memory tester at `0x2a100000`
  (`+0x00` mode 0 write / 3 compare, `+0x04`/`+0x08` address, `+0x0c` length in words, `+0x2c` options,
  `+0x20..` write pattern, `+0x60..` expected pattern, `+0xb8..` mask, `+0xe4` bit 0 start, `+0x54` status with
  low bits = 4 meaning pass, `+0xe0` busy). Called only from `812d4`, which the eye scan uses. Not on the boot path.
- `81620`: returns 26000000 if `CRU+0x3a0` bit 12 is set, else 24000000 (crystal frequency).
- `81648`, `81768`, `818e0`, `8196c`, `819b4`, `819bc`: sections 3 and 4.
- `819e8(dst, byte, len)`: memset. `81a04(dst, src, len)`: memcpy.
- `82e1c(type)`: pointer to the type's config words (7 -> cfg byte 0x18, 8 -> 0x20, 9 -> 0x1a), else prints
  "unsupported dram type" and returns 0.
- `82e88(dram_info)`: PMU0_GRF+0x10 = `0x00cc0000`, 1 us, `0x00330000`. On resume also PMU0 (`0x27360000`)
  `+0x24` from `+0x20` and `+0x10110`/`+0x10114` from `+0x10100`/`+0x10104` (not decoded).
- `8a120(dram_info, sdram_params)`: other frequency set points. w = g word 5 bits 2:0 (0 here). Clears
  `0x3ff94c40` (0x1320 bytes) on cold boot. Rounds F0..F3 with `84080(..., apply = 0)`. Then, each with a
  "change to Fn: <MHz>MHz" print and `88da0(dram_info, sdram_params, MHz, n, 1)`: F1 (534), F2 (1320),
  F3 (1968), F0 (2736); the set point equal to w is skipped in that list and done last, so the system ends in
  set point w. Finally, if F0 > 1065 MHz, for each channel: PHY `+0xa24 |= m << 18`, `+0xa48 |= m << 10`,
  `+0xa58 |= m << 10` with m = 1 for one rank, 3 for two, and `CAL_CON0` (phy+4) `|= 0x04000000`.
- `8d3e0(cfg)`: section 2.7. `8d484`: section 7 steps 1 and 8. `8d4b4`: section 4; `8d524` (same map.txt entry):
  section 9.
- `8333c`: ATAGS, section 9.
- `82f24(MHz)`: eye scan, only with `info_2t` bit 23. At the end it zeroes OS_REG2..5, writes `0xef08a53c` to
  `0x26024040`, waits for the UART to drain (`917d8`), writes `0xfdb9` to `CRU+0xc08` (global reset) and loops.
  So the board reboots into download mode after a scan.
- `83f88(ch, rank, byte, n, type)`: reads MR0; bits 4:3 = 1 prints "WARNING: ZQn may connect to VSSQ or float!",
  = 2 "short to VDDQ!", returns -1 for both. Called for LPDDR4/4X only.
- `84010`, `84050`: section 8.
- `83c40(ctl, rank mask, byte, mr, type)`: note the second argument is a mask (1 = rank 0, 2 = rank 1); it goes
  to `MRCTRL0[5:4]`. Sequence: `MRCTRL0` = `0x01000030`, wait `MRSTAT` bit 0 clear, `MRCTRL0` = `mask << 4 | 1`,
  `MRCTRL1` = `mr << 8`, set bit 31, wait bit 31 clear, wait `MRSTAT` bit 16, return byte of `MRRDATA0`.

## 11. Open points

1. `0x26005004`, `0x26005140`, `0x26005a80`/`0x26005ab0` (SYS_SGRF firewall block), `0x2601000c`, `0x26000004`,
   `0x2602601c`, `0x26004300`: meaning unknown. A replay of the recorded writes that read mode registers did
   not need lines 1-8, but DRAM access by other bus masters, or the next stage, may. Test: skip each write and
   see what breaks (DRAM read/write from the core, then SPL with storage and USB).
   Still open: the open trainer makes the same writes without knowing what they do (`soc_prepare()` in
   `src/lp5init.c`; `docs/status.md`, "Known gaps in understanding").
2. `0x27500000` bit 29 and the `+0x6c` / `0x26004240` handshake: unknown block. A read of `0x27500000` and
   `0x26004240` before and after the handshake would show whether bit 29 self-clears and what the status bits do.
3. Final SYS_SGRF values (`+0x00..+0x14`, `+0x38`) are predicted from the code, not observed. A register dump
   after the trainer returns, or the UART line "stride=..., ddr_config=..." and the hash line, settles it.
   Settled: the full trace has the writes and both console lines with the predicted values (section 9).
4. The address map (entry 6, `ADDRMAP1` rank field 8) only makes sense together with the SYS_SGRF hash/stride
   setting. How a system address becomes a controller address was not worked out; a DRAM pattern test after our
   own init (unique value per 64 MB across 8 GB) would show the layout.
   Settled in practice: the open trainer computes both maps from the detected geometry and its
   address-in-address test over all memory finds no wrong word (`docs/how-it-works.md` sections 4 and 5).
5. The PLL function is asked for twice the frequency in `sdram_params+0xd8` (1056 for "528", 5472 for "2736") and
   computes with `48 MHz x M / P / 2^S` (M = 88, S = 2 and M = 114, S = 0 in the trace). Whether the clock into the
   PHY is the nominal number or twice it depends on the PLL formula in the TRM; not checked here.
   Answered in `4-freq-change.md` ("PLL formula"): the output is `24 MHz * M / (P * 2^S)`, the nominal number,
   which is the WCK frequency.
6. Words 7, 8, 10, 11, 12 of the LPDDR5 config and bytes of the band table `0x3ff93bf8` are not decoded; they are
   consumed in `82410`, `8f120`, `849c8`, `879a8` (other groups).
7. `info_2t` bit 27, g word 5 bits 12 and 14: set, readers not found in this group.
8. `859bc` rank argument: 0 in detection, 1 for the second-rank test, 3 when two ranks exist. Read as "which
   ranks". Confirmed by `3-training.md` section 2: 0 and 1 select one rank, 3 both.
9. `sdram_params+0xfc` shadow: only bytes 0..2 (MR1..3) and 5 (MR12) are identified here.
10. The resume path (`0x02468ace`, jump to `0x40060000`) was read but not traced; a cold boot does not use it.

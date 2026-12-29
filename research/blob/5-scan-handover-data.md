# Group 5: eye scan, memory test, hand-over, data area (ddr-v1.15-b56024d209)

Written 2026-12-26. Read-only analysis of the disassembly and the raw binary. Addresses are `0x3ffXXXXX`,
written as the last five hex digits. "Confirmed" means the value also shows in the full trace
`traces/blob-v1.15-writes-full.txt` (trace line numbers in this note are lines of that file) or in the console
log of a normal run of the trainer on the 8 GB board (`results/8gb-board/blob-v1.15.log` is such a log).
Everything else is from the disassembly only.

Abbreviations: `di` = `dram_info` (97090), `sp` = `sdram_params_g` (97148), `cfg` = `timing_config_g` (96fd8),
`dt` = `dram_timing_g` (96778), `pb` = parameter block (92ff0), `gi` = global info inside
`pb` (`pb + 0x40`), `ctl` = DDRCTL base of a channel, `phy` = PHY base of a channel.

## 1. What runs in a normal boot, and what does not

Order in `main` (8cbac, other group) after the per-type detect/train call 8ac70 has succeeded:

| Step | Code | Normal boot on this board |
|---|---|---|
| 16-word walking-bit memory test per channel | inline in main, 8cf64..8d010 | yes (silent when it passes) |
| LPDDR4 ZQ check 83f88 | main 8cef0 | no (only types 7, 8) |
| 8c294 (prints `CHn RX Vref...`, `DQ roc`, `DQ rds`) | other group | yes |
| 8a120 frequency loop (`change to F1..F3, F0`) | other group | yes (skipped only if `gi[0x14]` bit 4 is set) |
| Eye scan 82f24 -> 91060 -> 90898 / 90af4 / 904c8 / 8bf14 / 8bcdc / 812d4 | this group | **no**: only if `gi[0x0c]` bit 23 is set, and here it is clear |
| 83510 -> 8d524: stride, ddr_config, hash masks into SYS_SGRF | section 4 | yes (`stride=0x3, ddr_config=0x6`, `hash bank_mask...`) |
| copy 0x1320 bytes 94c40 -> DRAM 0x40100000 | main 8d0d4 | yes |
| 8333c: ATAGs at 0x401fe000 | section 5 | yes |
| 8de78: final DDR_GRF / CLKGATECTL writes | section 4 | yes |
| 82618: parameter block copy to 0x40104000 | section 5 | yes |
| print `out`, 91b88 log copy | section 5 | `out` yes; log copy is off (`gi[0x10]` bit 0 = 0) |

The DMA2DDR pattern test 812d4 is reachable only from the eye scan (callers 904c8 and 91060). A normal boot never
touches DMA2DDR (0x2a100000). 8f120 (LPDDR5 timing calculation) runs many times in a normal boot (once per
88598 call, i.e. per type try and per frequency). 8e6f4 is the LPDDR4/4X twin and runs for the two failed
type tries (8, then 7) only.

## 2. Small helpers

### 819e8 memset(x0 dst, w1 byte, x2 len)
Byte loop. (Not in the list but used everywhere here.)

### 81a04 memcpy(x0 dst, x1 src, x2 len)
Returns at once if dst == src. If both pointers are 8-byte aligned: copies `len/8` 64-bit words, then the rest
as bytes; otherwise all bytes. No overlap handling.

### 81a74 js_hash(x0 buf, w1 len) -> w0
Rockchip ATAGs hash: `h = 0x47c6a7e6; for each byte b: h ^= (h << 5) + b + (h >> 2)`. Returns the seed if
buf is NULL or len is 0.

### 81ac4 atag_magic_bad(w0 magic) -> 0 ok / 1 bad
Accepts 0, 0x54410001 (core) and 0x54410050..0x544100ff. Otherwise prints `Magic is not support` and returns 1.

### 81b14 atag_overflow(x0 tag) -> 0 ok / 1 bad
Bad if `tag` is outside 0x401fe000..0x40200000 or `tag + tag->size*4` goes past 0x40200000. Prints
`Tag is overflow`.

### 81b70 atags_set_tag(w0 magic, x1 data) -> 0, or -22 / -61 / -1 / -12
The U-Boot `atags_set_tag()` of `rk_atags.c`. List base 0x401fe000 (DRAM), limit 0x2000 bytes.

1. `data == NULL` -> -61. Bad magic -> -22. Magic 0 or core -> -1.
2. If the word at 0x401fe004 is not 0x54410001: write the core tag `{size=5, magic=0x54410001, 0, 0, 0}` and
   continue behind it (0x401fe014). Else walk the list (`next = tag + size*4`), checking each tag with 81b14
   and 81ac4, until a tag with the same magic (overwrite in place) or the terminator (size 0 or magic 0).
3. Tag size in words comes from the byte table at 91fa0, 14 entries, index `magic - 0x54410050`
   (0x50 serial, 0x51 bootdev, 0x52 ddr_mem, 0x53 tos_mem, 0x54 ram_partition, 0x55 atf_mem, 0x56 pub_key,
   0x57 soc_info, 0x58 boot1_param, 0x59 pstore, 0x5a fwver, 0x5b none, 0x5c, 0x5d). Size 0 or
   index > 13 -> -22; past the 0x2000 limit -> -12.
4. Writes `{size, magic}`, copies `size*4 - 12` bytes of data, computes `js_hash(tag, size*4 - 4)` and stores it
   in the last word. If the tag was appended, writes a zero header `{0, 0}` behind it.

### 81cf0 atags_destroy()
If the word at 0x401fe004 is 0x54410001: `memset(0x401fe000, 0, 0x32c)`. Called first in 8333c.

### 81d1c print_dram_type(w0 type)
Prints the name of the type: 0 DDR4, 2 DDR2, 3 DDR3, 5 LPDDR2, 6 LPDDR3,
7 LPDDR4, 8 LPDDR4X, 9 LPDDR5, 10 LPDDR5X, anything else `Unknown Device`.

### 81db8 print_type_freq(x0 p)
Prints type name of byte `p[4]`, `", "`, decimal `p[0]`, `"MHz\n"` (the `LPDDR5, 2736MHz` line).

### 91918 printf(fmt, ...)
Formats into `printf_buffer` (97318, 128 bytes, **no bounds check**), then 91894 puts. Conversions: `%d %i %u`
(and `%o`, all decimal through 9174c with base 10, sign only for base 10), `%x %X` (lower-case hex), `%c`, `%s`,
`%%`. No width, precision or flags; an unknown conversion character is dropped. All integer arguments are
32-bit. 91894 sends `\r` before each `\n`. 916f0 putc: if the UART base (global 96770) is set, waits for
bit 1 of UART reg 0x7c (USR, TX FIFO not full) and writes THR; it also always stores the byte in a ring buffer
at **0x3fe70000** (PMU_SRAM), index in global 96768, wrapping at 0x2000 (then global 9676c = 0x2000).

### 91b88 save_console_log(w0 = gi[0x10])
`size = ((w0 & 0xf000) or 0x10000 if zero) << ((w0 >> 8) & 0xf)`, `addr = w0 & 0xffff0000`. Does nothing unless
`addr != 0` and bit 0 is set. Otherwise it keeps a ring buffer at `addr`: header `{magic 0x43474244 ("DBGC"),
write offset, used length}`, data from `addr + 0xc`, capacity `size - 12`; it appends the console ring buffer
(0x3fe70000, length = max of globals 96768 / 9676c rounded up to 8), padding with spaces to an 8-byte boundary.
Here bit 0 of `gi[0x10]` is clear, so nothing is written.

### 91cc0 set_pstore_tag(w0 = gi[0x10])
Builds ATAG 0x54410059 (0x88 bytes: `version = 1`, then 8 `{addr, size}` pairs): pair `i` is
`{w0 & 0xffff0000, size as above}` if bit `i` of `w0 & 0xff` is set, else `{0, 0}`. Here all eight are zero.

### 91d54 (and 91d5c)
Both are `return 0` stubs. The real top-level entry is 91d64 (blobmap merged it into 91d5c): it calls 91d54;
checks PMU0_GRF_OS_REG16 (0x26024040) for 0xef08a53c (set by the eye scan before its reset) together with the
word at 0x3ff80010; copies the caller's 32 bytes to `boot1_parm` (8c26c); SoC setup 818e0; console 917f0;
banner; 819bc (OTP check 81768, then main 8cbac); on return `ic ialluis; isb` and returns 0 or -1 to the caller.

## 3. Memory tests

### 3.1 The test in a normal boot (inline in main, 8cf64..8d020)

Runs only when `di[0xa8] == 0` (normal boot), right after 8ac70, at F0 (2736 MHz), before SYS_SGRF gets the
final stride (so the two channels are still mapped one after the other).

For each channel, in two passes, it writes 16 words with a walking one (second pass: a walking zero) at the
channel's base, reads them back and compares bit i of word i. A wrong bit prints a line with channel and data
line, and the trainer returns -1.

Only 64 bytes per channel, only bit `i` of word `i` is compared (DQ0..15 of the first beat), no address test,
no second rank. Plain CPU loads/stores, no DMA2DDR.

### 3.2 DMA2DDR pattern test (eye scan only)

DMA2DDR block at 0x2a100000 (named in the TRM address map, no register description). Register use seen:

| Offset | Use |
|---|---|
| 0x00 | command: 0 = write, 3 = read and compare |
| 0x04 / 0x08 | address low / high |
| 0x0c | length in 32-bit words |
| 0x2c | `w3 | w4 << 2 | w5 << 4` = 0x0e (callers pass 2, 3, 0) |
| 0x58 | 7 |
| 0x54 | status: 0 while busy; `(status & 7) == 4` = good, anything else = error code |
| 0x60..0x9c | 16 words write data |
| 0xa0..0xdc | 16 words expected data |
| 0xf8..0x134 | 16 words compare mask |
| 0xe0 | busy, waited to read 0 after a run |
| 0xe4 | bit 0 = start (set to run, cleared afterwards) |

- 81040 load_pattern(x0 wr, x1 exp, w2, w3, w4 mask): clears 0x60..0xdc; n = clamp(`(1 << (w3+1)) << w2`, 4, 16)
  = 16; for i < n: `[0x60+4i] = wr[i]` (if wr), `[0xa0+4i] = exp[i]` and `[0xf8+4i] = mask` (if exp).
- 81140 dma_write(addr, len, pattern, 2, 3, 0): cmd 0, loads pattern as write and expected data with mask
  0xffffffff, start, wait `[0x54] != 0`, result 0 if `(status & 7) == 4` else status; then 810e4 (wait
  `[0xe0] == 0`, clear start).
- 81208 dma_verify(addr, len, pattern, 2, 3, 0, mask): cmd 3, loads expected data and mask only, same wait.
- 8110c make_mask(w0 bw, w1 ignore): `m = ~ignore`; bw 0: low byte repeated 4 times; bw 1: low 16 bits
  repeated twice; bw 2: as is.

### 812d4 memtest(x0 addr, x1 len, w2 (unused, always 1), w3 bw, w4 ignore-mask, w5 dq, w6 mode) -> 0 / -1

`bw`: 0 = 8-bit, 1 = 16-bit, 2 = 32-bit data bus. `dq` = bit under test or -1. `mode` = the second argument
of 91060 (0 from 82f24). Pattern buffer: 16 words at 94af0. Four passes; each pass fills the buffer, then
`dma_write`, then `dma_verify` with `make_mask(bw, ignore)`; any non-zero result returns -1.

| Pass | mode 0, bw 0 / 1 / 2 | mode != 0, bw 0 / 1 / 2 |
|---|---|---|
| 0 | inverse of pass 1 | inverse of pass 1 |
| 1 | 0x00ff00ff / 0x0000ffff / even words 0xffffffff, odd 0 | 0xf00ff00f / 0xf0f00f0f / even 0x0f0f0f0f, odd 0xf0f0f0f0 |
| 2 | inverse of pass 3 | inverse of pass 3 |
| 3, dq = -1 | 0x0000ffff / even 0xffffffff, odd 0 / words 0,1 on, 2,3 off | 0xf0f00f0f / even 0x0f0f0f0f, odd 0xf0f0f0f0 / same switched by word bit 1 |
| 3, dq 0..31 | b = 1 << dq: bytes `b, ~b, b, ~b` / `b | ~b << 16` / even b, odd ~b | the 0x0f / 0xf0 checker (chosen by dq & 4) with only bit dq toggling between beats |

So passes 0/1 are a full-bus toggle, passes 2/3 either a slower toggle (dq = -1) or a single aggressor/victim
bit pattern for the DQ being scanned.

## 4. Address map, stride, ddr_config, hash: what is written where

No function of this group writes DDRCTL ADDRMAP*; that is 849c8 (other group). 82f24 only reads
`ADDRMAP1` (ctl+0x30004) bits 5:0 to find the rank-select address bit. Nothing in the blob addresses 0x27f80000;
the only 0x27f0xxxx (INTERCONNECT) writes come from the `com_perf` table (section 7.5).

### 8e664 dram_info_init(x0 di)
Fills the base pointers of `dram_info`, see 7.2.

### 8d4b4 hash_reset(x0 di) (called at the start of main)
SYS_SGRF = `di[0x58]` = 0x26004000 (not in the TRM). Writes, in this order (confirmed, trace lines 27-37):
`[0x38] = 0x0fff0088`, `[0x6c] = 0x00070000`, `[0x00] = 2`, `[0x04..0x14] = 0`, `[0x6c] = 0x00070007`, wait
until bits 13:12 of 0x26004240 read 3, `0x27500000 |= 1 << 29` (CCI block), `[0x6c] = 0x00700070`.

### 83510 -> 8d524 set_stride_hash(di, sp, hash_info, stride_type) -> 0
83510 picks `hash_info = pb + 4*pb[0x24]` for LPDDR5 (`pb[0x22]` for LPDDR4/4X) and
`stride_type = byte gi[0x0a]` = bits 23:16 of `ch_info` = 3 here. Its return value (always 0) is stored in
`sp[0xe4]`.

It computes the address-map words from ddr_config, the stride type and the mask words of the parameter block,
writes them to SYS_SGRF with the update handshake and prints the `stride=` and `hash bank_mask0-3` lines. The
part this trainer needs is `handover()` in `src/train.c`. The formulas are in `1-main-detect.md` section 9
("Memory map in SYS_SGRF").

This board: stride 3, ddr_config 6, mask 0x1ffff000, shift 8, hash words (pb+0x11c) =
`0, 0, 0x800, 0x2000, 0x44000, 0x88000, 0, 0`. Result: `SGRF[0x38] = 0x0fff01f8`, `SGRF[0x00] = 0x633`,
`SGRF[0x04] = 0`, `[0x08] = 0x2100`, `[0x0c] = 0x44200`, `[0x10] = 0x88400`, `[0x14] = 0x800`. This matches the
UART line `hash bank_mask0-3 0x0 0x2100 0x44200 0x88400, rank_mask0 0x800` exactly, so the formula is right.
The register names are guesses (SYS_SGRF is undocumented): `[0x00]` mode/ddr_config/stride, `[0x04..0x10]`
four bank hash masks, `[0x14]` rank hash mask, `[0x38]` and `[0x6c]` an update handshake with status at
0x26004240 and a kick in 0x27500000 bit 29.

### 82180 sdram_org_config(x0 ch_cap, x1 base = sp+0xd8, x2 *os_reg2, x3 *os_reg3, w4 ch)
Rockchip `sys_reg` version 3 encoding, called from 868b0 (other group) for each present channel; both channels
accumulate into the same two words. 868b0 then writes PMU1_GRF: `OS_REG2 (0x26026208) = os_reg2`,
`OS_REG3 (0x2602620c) = os_reg3`, `OS_REG4 (0x210) = 0`, `OS_REG5 (0x214) = 0` (channel index 2/3 would use
OS_REG4/5 instead).

| Field | os_reg2 bits | os_reg3 bits |
|---|---|---|
| dram type | 15:13 = type & 7 | 13:12 = type >> 3 |
| channels - 1 (max 2) | 12 | |
| row_3_4 | 30 + ch | |
| channel present | 28 + ch | |
| rank | ch0: bit 11 = (rank == 2); ch1: bit 27 = rank - 1 | ch0: bit 14 = (rank == 4) |
| col - 9 | 10:9 (+16 for ch1) | 1:0 (+2 for ch1) |
| bk != 3 | 8 (+16) | |
| 2 >> bw | 3:2 (+16) | |
| 2 >> dbw | 1:0 (+16) | |
| cs0_row - 13 | 7:6 (+16) = low 2 bits | bit 5 (+2) = bit 2 |
| cs1_row - 13 (if cs1_row != 0) | 5:4 (+16) | bit 4 (+2) |
| cs2/cs3 row differs from cs0 (ch0, rank > 2) | | 15, 16 |
| version 3 | | 29:28 |

Confirmed on this board (trace lines 3251-3270): after channel 0 `OS_REG2 = 0x10003bf6`,
`OS_REG3 = 0x30001001`; final **`OS_REG2 = 0x3bf63bf6`, `OS_REG3 = 0x30001005`**, `OS_REG4 = OS_REG5 = 0`.
That is type 9, 2 channels, each: rank 2, col 10, bk field != 3 (16 banks), bw 16, die width 8, rows 16/16.

Other OS registers the blob leaves behind (code in other groups, values confirmed in the trace):

- `PMU1_GRF_OS_REG6 (0x26026218) = 1` from 826a8: bit 0 = bit 0 of `DDRCTL_TMGCFG_FREQn` (ctl + (MSTR2 target
  frequency << 20) + 0xd00), bit 1 = bit 15 of PHY reg 0x04 (`CAL_CON0`).
- `PMU0_GRF_OS_REG18 (0x26024048) = 0x48000003`: bits 31:27 type, bit ch = rank - 1, bit 12+ch = dbw, bit 8+ch
  if `cs1_row - 1 == cs0_row`, bit 4+ch if `cs0_row == cs1_row + 1`. Read back on the "restart for DDR test"
  path (below).
- `PMU0_GRF_OS_REG19 (0x2602404c) = 0x5050`: MR8 of each channel, 8 bits per channel.
- `PMU0_GRF_OS_REG17 (0x26024044)`: if it holds 0x02468ace at entry, main sets `di[0xa8] = 1`, takes the type
  from OS_REG18 bits 31:27, rewrites OS_REG17 to 0x13579bdf, skips the memory test, the 0x40100000 copy and
  the ATAGs, prints `jump to 0x40060000` and calls 0x40060000. Not a normal boot.

### 8de78 final_grf(x0 di) (after the ATAGs, before `out`)
For each present channel `c`: `DDR_GRF_CHx_PHY_CON0 (0x530 + 4c) = 0x40004000`;
`DDRCTL_CLKGATECTL (ctl+0x1018c) &= ~0x3f`; `DDR_GRF_CHx_CON1 (0x004 + 0x100c) = 0x00200020`.

## 5. Hand-over to the next stage

### 5.1 Fixed addresses

| Where | Size | Content | Written by |
|---|---|---|---|
| PMU1_GRF OS_REG2/3 (+4/5 = 0), OS_REG6 | | memory geometry, see section 4 | 868b0, 826a8 |
| PMU0_GRF OS_REG18/19 | | type/rank summary, MR8 | 868b0 |
| SYS_SGRF 0x26004000.. | | stride, ddr_config, hash masks | 8d524 |
| DRAM 0x40100000 | 0x1320 | copy of the block at 94c40: per-frequency training results | main 8d0d4 |
| DRAM 0x40104000 | 0x10 + 0xb8c | header + copy of the parameter block | 82618 |
| DRAM 0x401fe000 | <= 0x2000 | ATAGs list | 8333c |
| PMU_SRAM 0x3fe70000 | 0x2000 | console log ring buffer | 916f0 |
| DDR0CRU/DDR1CRU +0x24 = 0x20002000 | | only if `gi[0x14]` bit 4 (not on this board) | main 8d134 |

The block at 94c40 (0x1320 bytes = 4 x 0x4c8) is zeroed at the start of the frequency loop (8a120, 8a16c) and
filled by 88da0 / 88948 (other group) with PHY register snapshots per frequency set point and channel
(inside each record: per-channel sub-blocks of 0x17c bytes starting at +0x174). It is copied only when
`di[0xa8] == 0`. I did not decode its fields.

### 82618 copy_params(x0 dst = 0x40104000, x1 src = pb, w2 len = 0xb8c, w3 dramtype)
Writes a 16-byte header `{u32 len = 0xb8c, u32 dramtype = 9, 8 bytes of stack garbage}` at dst, then
`memcpy(dst + 0x10, pb, 0xb8c)`.

### 8333c build_atags()
1. `uart_info = gi[0]`. Serial tag data (0x28 bytes): `version 0`, `enable`, `u64 addr`,
   `baudrate = uart_info & 0xffffff` (1500000), `m_mode = (uart_info >> 24) & 0xf` (0), `id = uart_info >> 28`
   (0). `id > 11` gives `enable = 0`; else `enable = 1` and addr from id: 0 -> 0x2ad40000, 1 -> 0x27310000,
   2..9 -> 0x2ad50000 + 0x10000*(id-2), 10/11 -> 0.
2. 81cf0 atags_destroy(), then `atags_set_tag(0x54410050, serial)`.
3. `8d82c(di, sp, buf, gi byte 0xf & 1)`, then `atags_set_tag(0x54410052, buf)` (ddr_mem, 0xb8 bytes).
4. `91cc0(gi[0x10])`: pstore tag 0x54410059.
5. boot1_param tag 0x54410058 (0x38 bytes): `version 0`, `param[0..3] = boot1_parm[0..3]`, rest 0.
   `boot1_parm` (97070) is the 32 bytes the caller's x0 pointed to at entry (8c26c).
6. 82658: fwver tag 0x5441005a (0x128 bytes): `version 0`, first string `"ddr-v1.15-b56024d209"` (0x15 bytes
   from 91fe0).

### 8d82c fill_ddr_mem(x0 di, x1 sp, x2 buf, w3 unused)
`struct tag_ddr_mem { u32 count; u32 version; u64 bank[20]; u32 flags; u32 data[2]; u32 hash; }`. `bank[0..count-1]`
are start addresses, `bank[count..]` sizes.

For each present channel: `cs0 = 81df8(ch, 0, type)`, `cs1 = 81df8(ch, 1, type)` (size of a rank in bytes), times
3/4 if `row_3_4`; `total[ch] = cs0 + cs1`; if `cs0 < cs1` the larger value is remembered (uneven ranks).
`stride = (SYS_SGRF[0] >> 4) & 0xf` (this is read back from the register, so 8d524 must have run).

- stride != 0, normal case: `count = 1`, `bank[0] = 0x40000000`, `bank[1] = total[0] + total[1]`.
- stride == 0, two channels: `count = 2`, `bank[0] = 0x40000000`, `bank[1] = 0x4_4000_0000`,
  `bank[2] = total[0]`, `bank[3] = total[1]`.
- stride == 0, one channel: `count = 1`, `bank[1] = total[0]`.
- extra cases for uneven ranks and for "rank 2, row_3_4, ddr_config <= 3" split one channel into two banks.

Always `version = 0`, `flags |= 2`. This board: `count 1, bank = {0x40000000, 0x2_0000_0000}, flags 2`
(prediction from the code, not dumped).

## 6. Eye scan (optional diagnostic, ends in a reset)

Enabled by `gi[0x0c]` bit 23. All `LP4 branch, skipped` notes refer to types 7/8.

### 82f24 eye_scan_all(w0 freq_mhz) (other group's list, summarised because it drives everything below)
1. Per present channel: if `DERATECTL0` (ctl+0x10100) bit 0 is set, clear it (LP5; LP4 branch sets bit 2).
   If the RX deskew of DQ0 (`phy[0x978] & 0x7f`) is > 7: subtract 8 and write that value to **all** RX deskew
   fields of the 12 registers 0x978..0x9a4 (every third register only its low 7 bits), then
   `OFFSETR_CON0 (phy+0x20) = 0x02080208`. Then `8290c(1, ch, 0, 3)` (other group).
2. Clears the shift-memory table (94b88, 2 x 0x5a bytes) and its key bytes 94b84, 94b85, 94c3c.
3. Fills `eye_scan_params` (7.3): `lock = MDLL_CON1 (phy0+0xb4) & 0x7ff`, `k = (MDLL_CON0 bit 0) ? 2 : 1`,
   `unit_fs = 1e9 / freq / lock / k` (femtoseconds per delay step), `steps = lock*k/6 + 1`. Margins in steps,
   rounded: rx `43000/unit` and `16000/unit`, tx `37000/unit` and `35000/unit` (i.e. 43 ps, 16 ps, 37 ps, 35 ps).
   Prints the step in femtoseconds and the four margins.
4. Per present channel: `start = 0x40000000 + (ch << 34)`; second address `start + (1 << (ADDRMAP1[5:0] + 7))`
   if the channel has 2 ranks, else 0; length 0x4000; `8dccc(di, ch, sp)`; `scan ch[%d]:`;
   `res[ch] = 91060(params, 0)`; `8ddac(di, ch, sp)`.
5. `all dq eye scan done`, `Channel %d result: pass|err`.
6. PMU1_GRF OS_REG2..5 = 0, `PMU0_GRF_OS_REG16 (0x26024040) = 0xef08a53c`, wait for the UART to drain (917d8),
   `CRU + 0xc08 = 0xfdb9` (global reset), loop forever.

### 82704 tx_delay_rw(w0 set, x1 *val, w2 cs, w3 idx, w4 ch) (helper)
TX per-bit delay of bit `idx` (0..15 DQ; 0x28, 0x29 the two extra per-byte bits, probably DM). Fine part:
10 bits in PHY reg `0x880 + 4*(idx & 7)` (+0x60 for cs 1), shift `16*(idx / 8)`; idx 0x28 -> reg 0x8a0 shift 0,
0x29 -> reg 0x8a0 shift 16. Coarse part: 3 bits in reg 0xdd0 (cs 0) or 0xdd8 (cs 1), +4 for idx 8..15, at
shift `3*(idx & 7)` (shift 24 for the two extra bits). `value = coarse * period + fine`, where
`period` = global 95f64 (DLL lock value) or half of it, depending on `MDLL_CON0` bit 0 (or bit 30 of the DVFS
copy when `phy[0xb8] >> 30` != 0). Set splits the value the same way.

### 8ba2c vref_range(x0 *min, x1 *max, x2 *cur, w3 dir, w4 ch) (helper)
Units 0.1 %. RX (dir 0): `cur = phy_vref_tab[phy[0x3ec] & 0x3f]` (DVFS copy: bits 25:20 of
`phy[0xd4 + 4*(n-1)]`); range LP5 106..500 (LP4 106..638, LP4X 106..600). TX (dir 1), LP5:
`cur = byte sp[0x103 + 0x14*ch] * 5 + 100`, range 100..735. LP4 TX branches skipped.

### 8bb8c vref_set(w0 v, w1 cs, w2 dir, w3 ch) -> value actually set (helper)
RX: clamp 106..638, `i` = first index with `phy_vref_tab[i] >= v` (0 if none), write `i` to `phy[0x3ec]` bits
5:0 and 13:8 (or bits 25:20 and 31:26 of the DVFS copy), PHY resync 82870, return `phy_vref_tab[i]`.
TX: `code = 82d44(&v, type)`, mode register writes MR14 and MR15 = code to rank mask `1 << cs` (3 if cs == 3).

### 8bcdc scan_limits(x0 *lo, x1 *hi, w2 cs, w3 dq, w4 dir, w5 ch) -> 0 / -1
`dq` must be -1..16, else -1. Stores `lock = phy[0xb4] & 0x7ff` in global 95f64;
`lim = lock * (MDLL_CON0 bit 0 ? 8 : 4) / 10`.
- RX: 7-bit deskew of DQ `i` is in PHY reg `0x978 + 12*(i / 8) + (i & 4)` at shift `8*(i & 3)`. One DQ:
  `lo = -v`, `hi = 0x6f - v`. All: `lo = -min`, `hi = 0x6f - max` over 16 DQ.
- TX: through 82704. One DQ: `lo = -v`, `hi = 0x3ff - (v & 0x3ff)`. All (18 bits): `lo = -min`, `hi = 0x3ff - max`.
- Finally `lo = max(lo, -lim)`, `hi = min(hi, lim)`.

### 8bf14 shift_delay(w0 delta, w1 cs, w2 dq, w3 dir, w4 ch) -> 0 / -1
Moves the delay(s) to "trained value + delta". It remembers the last delta in an s16 table at 94b88
(`[cs][45]`, slot = dq, slot 0 for "all"); the table is cleared when cs / dir / ch differ from the last call
(bytes 94b85, 94c3c, 94b84). `new = current - last_delta + delta`.
- TX: first `CAL_CON0 (phy+0x04) |= 0x20`; when `delta == 0` refresh global 95f64 from `MDLL_CON1`. Write
  through 82704; then `phy[0x10] |= 0x200`, resync 82870, `phy[0x10] &= ~0x200`.
- RX: write the 7-bit field (0..0x7f; out of range returns -1 for one DQ, clamps and flags for "all"), resync.
- "all" = 16 DQ for RX, 18 bits for TX; any field leaving 0..0x7f range check gives -1 at the end.

### 904c8 scan_edges(x0 params, w1 cs, w2 dq, w3 dir, x4 *res, w5 ch, w6 mode) -> 0 / -1
`ignore = dq == -1 ? 0 : ~(1 << dq)`. `scan_limits` gives `[lo, hi]`. Test at delta 0 with
`memtest(p.addr, p.len, 1, p.bw, ignore, dq, mode)`; for `dq == -1 && cs == 0` the other non-zero addresses in
`p[0x10..0x27]` are tested too. Then for both directions (first negative, then positive): step 8 while the
result is unchanged, then step 1 back to the exact edge; if the centre fails it searches outwards for a passing
window instead. Each step is `shift_delay(delta)` + memtest. At the end `shift_delay(0)`. Stores
`res[1] = left` (<= 0) and `res[2] = right`; returns -1 if no window or `left >= right`.

### 90898 scan_vref(x0 params, x1 range{min,max,cur}, w2 cs, w3 dq, w4 dir, w5 ch, w6 print, w7 mode) -> 0 / -1
1. Only for `dq` -1 or 0: `vref_range`; `step = (max - min) / 20`; starting at `cur`, walk up (then down) in
   steps, each time `vref_set` + `scan_edges(dq 0)`, until the eye closes; that narrows `max` (then `min`).
   If `print`: one line with the direction (`rx` or `tx`) and the vref values min, cur and max in percent.
2. `step = (max - min + 19) / 20`. Clears the result array at 96580 (20 x `{vref, left, right}`). For
   `v = max` down to `min`: `a = vref_set(v)`; skip if `a` equals the previous row's vref;
   `scan_edges(dq)` into the next row; on success store `vref = a`. Stops after 20 rows.
3. Restores `vref_set(cur)`. Returns -1 if no row passed.

### 90af4 print_eye(w0 cs, w1 dq, w2 dir, w3 ch, x4 *cur_vref, x5 params, x6 rows) -> 0 / -1
`scan_limits` into globals 96528 / 96670. Margins: rx `right >= p[0x54]`, `left <= -p[0x58]`, vref tolerance
`p[0x64]`; tx `p[0x5c]`, `p[0x60]`, `p[0x68]`. Finds the widest row and its vref; prints a heading with the
direction, the DQ (or "all dq") and the vref of the widest row, then one text line per row (the vref, one
character per column, then left, centre, right and the width); plot window and column step are kept in globals 96570/96574/96578.
Per DQ it stores the widest row in 963a8[dq], the row at the current vref in 96228[dq] and the best vref in
the u16 table 96530[dq]. Result -1 if a row whose vref is within `cur +- tolerance` misses a margin, or if
`p[0x6c] != 0` and the best vref of this DQ is below it.

### 91060 eye_scan_channel(x0 params, w1 mode) -> 0 pass / 1 fail
`ndq = 8, 16 or 32` for `p[0x24]` = 0, 1, other. For each of the four address slots `p[0], p[8], p[0x10],
p[0x18]` (index = cs; slots 1..3 skipped when 0):
1. `memtest(addr, p[0x20], 1, p[0x24], 0, -1, mode)`; on failure it prints a message with the rank and goes
   on to the next slot.
2. Prints a heading with the rank. For dir 0 (read) then 1 (write): for each DQ: `scan_vref` (a message with
   rank, direction and DQ on failure), `print_eye`; a failing DQ sets its bit in a mask; the rows are merged
   into a common array at 96678 (per vref: largest left, smallest right). After the last DQ:
   `print_eye(dq = -1)` on the merged rows, then the summary tables: for the widest eye and for the eye at
   the current vref the rows left, middle, right and range with the narrowest DQ and the average, then the
   best and the current vref per DQ with minimum, maximum and average, and last `pass` or the DQ that failed.
3. A last line with the result of all slots: pass or err.

## 7. Data area

### 7.1 Symbol table

The binary names a few data objects, and the notes use the names. `phy_vref_tab` is the only one with contents
in the file. The others are in RAM: `dram_timing_g`, `timing_config_g` and `sdram_params_g`, their twins
`dram_timing_fsp_g`, `timing_config_fsp_g` and `sdram_params_fsp_g`, `final_sdram_params`, `eye_scan_params`,
`boot1_parm`, `dram_info` and `printf_buffer`.

The file ends at 3ff95000; everything above is zero at load. The code reaches the named objects through a table
of pointers. `final_sdram_params` holds a pointer to `sdram_params_g`.

Other globals seen: 94af0 memtest pattern (64 bytes), 94b84/94b85/94c3c + 94b88 shift memory, 94c40 the
0x1320-byte per-frequency block, 95f60 (cleared in main, read by 839d0), 95f64 DLL lock value, 96220 argument of
8f114, 96228 / 963a8 / 96530 / 96570 / 96580 / 96678 eye scan results, 96768 / 9676c console log index,
96770 UART base.

### 7.2 dram_info (97090, 0xb8)

| Offset | Value / meaning |
|---|---|
| 0x00, 0x08, 0x10, 0x18 | ch0: DDRCTL 0x28000000, PHY 0x2a020000, HWLP 0x2a060000, DDR0CRU 0x27228000 |
| 0x20, 0x28, 0x30, 0x38 | ch1: 0x29000000, 0x2a030000, 0x2a070000, 0x27230000 |
| 0x40 | PMU1_GRF 0x26026000 |
| 0x48 | CRU 0x27200000 |
| 0x50 | CENTER_GRF 0x26014000 |
| 0x58 | SYS_SGRF 0x26004000 |
| 0x70 | PMU 0x27360000 |
| 0x78 | PMU0_GRF 0x26024000 |
| 0x80 | DDR_GRF 0x26012000 |
| 0x88, 0x8c | channel index tried first / second (0 or 1; 0xf = not used), from `ch_info` |
| 0x90, 0x94 | `sr_pd_info >> 16` (0), `sr_pd_info & 0xffff` (13) |
| 0x98, 0x9c, 0xa0 | `info_2t` bit 26 (1), bit 27 (1), inverse of bit 19 (0) |
| 0xa4, 0xa8 | restart-test mode: OS_REG18 bit 26, 1 if OS_REG17 magic was found |
| 0xac, 0xb0, 0xb4 | `gi[0x14]` bits 10:9 (0), bit 18 (0), bit 19 (0) |

### 7.3 sdram_params_g (97148, 0x1d0), timing_config, eye_scan_params

`sdram_params_g`: two channel records of 0x6c bytes, then base parameters.

| Offset (in channel record) | Field |
|---|---|
| 0x00 | rank |
| 0x04 | col |
| 0x08 | bk (3 = 8 banks; other values make the OS_REG "bk" bit 1) |
| 0x0c | bw (2 = 32, 1 = 16, 0 = 8) |
| 0x10 | dbw, die width (0 = 8-bit byte mode) |
| 0x14 | row_3_4 |
| 0x18, 0x1c, 0x20, 0x24 | cs0..cs3 row |
| 0x28..0x34 | not decoded (4 words, zeroed at init) |
| 0x38 | ddr_config (6 on this board) |

`sp + 0xd8` base: `+0` freq MHz, `+4` (sp[0xdc]) dram type, `+8` (sp[0xe0]) channel count field (init 4),
`+0xc` (sp[0xe4]) return of 8d524 (0), `+0x10`. `sp[0x103 + 0x14*ch]`: TX vref code used by 8ba2c.
`sp[0x128]`, `sp[0x130]`: pointers to the current `timing_config` and `dram_timing`.

`timing_config` (0x98), as filled by 82410 from the type template and by 88598 (LPDDR5 values):

| Offset | Meaning | LPDDR5 source |
|---|---|---|
| 0x00 | speed-bin code | template (0x15) |
| 0x04 | rank count | template (2) |
| 0x08, 0x0c | capacity per rank in bytes, used only for tRFC | constant 0xc0000000 |
| 0x10 | die width in bits (8 or 16) | `8 << (template[0x20] >> 4)` = 16 |
| 0x28 | dram type | |
| 0x2c | frequency in MHz (data rate / 2) | |
| 0x30 | number of die records (1) | |
| 0x34 | burst length | 16 |
| 0x3c | DLL bypass | freq <= 300 |
| 0x40 | DRAM ODT enabled | freq > `lp5[0x18] & 0xfff` (800) |
| 0x44, 0x48 | DBI read, DBI write | 0, 0 |
| 0x4c | DRAM drive ohm | `lp5` byte 0x13 or 0x0f (40) |
| 0x50 | DRAM DQ ODT ohm | `lp5` byte 0x14 (40) if ODT enabled else 0 |
| 0x54 | DRAM CA ODT ohm | `(lp5[0x14] >> 18) & 0xff` (80) if freq > `lp5[0x24] & 0xfff` (800) else 0 |
| 0x58 | RDQS preamble code (MR10 OP[5:4]) | byte 9 of the per-frequency record from 84950 |
| 0x5c | NT-ODT ohm | `lp5` byte 0x2b (0) if ODT enabled and rank != 1 |
| 0x60 | LPDDR5X only | |
| 0x68 | 0x80 = WCK:CK 2:1 (MR18 OP[7]) | 0x80 if freq <= 1600 else 0 |
| 0x6c | MR3 OP[4:3] bank organisation: 0x10 = 16B, 8 = 8B, 0 = BG | 0x10 if freq <= 1600 else 0 |
| 0x70, 0x74 | write / read link ECC (MR22) | 0, 0 |
| 0x78 | WCK always on (MR18 OP[4]) | 1 if the table record (93d08 / 93d98) has word 1 == 0 |
| 0x7c | MR20 (RDQS mode) | 2 |
| 0x80 | MR10 OP[1] | 0 |
| 0x84 | RDQS postamble code (MR10 OP[7:6]) | per-frequency record byte 0x13 |
| 0x88 | MR10 OP[0] | per-frequency record byte 0x14 |
| 0x8c, 0x94 | 0 | |
| 0x90 | WCK postamble code (MR10 OP[3:2]) | 2 |

`eye_scan_params` (96ad0, 0x70): `0x00` u64 test address, `0x08/0x10/0x18` u64 further addresses (rank 1; 0 =
unused), `0x20` length 0x4000, `0x24` bw (`sp[0xc]`), `0x28` channel, `0x2c/0x30` steps, `0x34` 0,
`0x38/0x48/0x4c/0x50` 1, `0x54/0x58` rx margins, `0x5c/0x60` tx margins, `0x64/0x68` vref tolerance 20
(2.0 %), `0x6c` minimum best vref (0).

### 7.4 Constant tables

- **92eb0**: 8 records of 40 bytes. Not used by this group. It is the address map table of `1-main-detect.md`
  section 2.5.
- **93b80 / 93be8**: per-type default records pointed to by the templates. In the LPDDR5 record (93be8) byte 0
  is the burst length (16), byte 2 a default for the DRAM drive, bytes 3 and 4 defaults for DQ and CA ODT, and
  bytes 7 and 8 are the DBI flags for read and write (0). The bytes that follow (93bf8..93c66) are
  per-frequency records read through 84950 (other group).
- **93c68 / 93ca8**: type templates (0x40 bytes) for LPDDR4(X) / LPDDR5. The LPDDR5 words are, in order: bus
  width 16, 2 ranks, rows 17 and 17, two row copies, the bank code, 10 columns, die width 16, row_3_4 0, the
  speed bin, type 9, a pointer to the default record, and the frequency (overwritten). 88598 with flag 0
  seeds both channel records of `sdram_params` from it.
- **93ce8** four pointers `"min  ", "mid  ", "max  ", "range"`; **94918** four pointers `"left ", "midd ",
  "right", "range"`.
- **93d08** (6 x 6 words, used for freq <= 1600) and **93d98** (10 x 6 words), keyed by data rate:
  `{rate, a, b, c, d, e}`; 88598 only tests word 1 for zero (-> `cfg[0x78]`). The rows that `tools/lp5model.py` uses are in
  `2-ctl-phy-config.md` section 2.3.
- **phy_vref_tab 93e88**: 64 x u16, PHY RX vref in 0.1 % per code 0..63, from 106 to 638
  (`2-ctl-phy-config.md` section 2.4).
- **93f08** (2:1, 6 rows) and **93fb0** (4:1, 14 rows), 7 words per row: nWR for die x16, die x8, x16 with write
  link ECC, x8 with write link ECC; two unused words; MR2 OP[7:4] value (`index << 4`). The nWR values that `tools/lp5model.py` uses are in
  `2-ctl-phy-config.md` section 2.2.
- **94138** (2:1, 6 rows), **942e8** (4:1, 14 rows), **946d8** (4:1 with read link ECC, 8 rows for rates above
  3200), 18 words per row. The row index is the data-rate step (<= 533, 1067, 1600, 2133, 2750, 3200, 3733,
  4267, 4800, 5500, 6000, 6400, 7500, 8533). The values that `tools/lp5model.py` uses are in
  `2-ctl-phy-config.md` section 2.1.

  | Word | Meaning (JEDEC name is my reading) |
  |---|---|
  | 0, 1, 2 | RL set 0 / 1 / 2 |
  | 3, 4 | WL set A / set B (only A is used) |
  | 5 | MR2 OP[3:0] |
  | 6 | MR1 value |
  | 7, 8 | tWCKENL_WR set A / B (only A used) |
  | 9 | -> dt[0x220] (tWCKPRE_static?) |
  | 10 | -> dt[0x224] (tWCKPRE_toggle_WR?) |
  | 11 | -> dt[0x228] (tWCKPRE_toggle_RD?) |
  | 12, 13, 14 | tWCKENL_RD set 0 / 1 / 2 |
  | 15, 16 | -> dt[0x230], dt[0x234] (unknown) |
  | 17 | -> dt[0x238] (tWCKENL_FS?) |

- **91f18**: three u32 lists of mode register numbers for the MR print code (other group; `3-training.md`
  section 10.2).
- **91fa0**: ATAG size table (section 2). **91fe0**: `"ddr-v1.15-b56024d209"`. **94ab8**: the banner string.

### 7.5 Parameter block (92ff0, 0xb8c bytes) = Rockchip "ddrbin" parameters

This is `struct sdram_head_info_index_v2` of Rockchip's U-Boot `sdram_common.h`: the start tag
0x12345678, a version and a header of `{u8 offset, u8 size}` pairs (both in 32-bit words from the block
start), one per memory type and per hash block; the two register lists have u16 offset and size. main rejects
the block (`common info error`) unless `version == 6`, global size 8, lp4 / lp5 / lp4x size 13 and the offsets
of global, lp4, lp5, lp4x, lp4_hash, lp5_hash are non-zero.

| Index entry (header offset) | Block | Size |
|---|---|---|
| global (0x0a) | pb+0x40 | 8 words |
| lp4 (0x18) | pb+0x60 | 13 words |
| lp5 (0x1a) | pb+0xc8 | 13 words |
| lp4x (0x20) | pb+0x94 | 13 words |
| lp4_hash (0x22) | pb+0xfc | 8 words |
| lp5_hash (0x24) | pb+0x11c | 8 words |
| ch_perf (0x34 offset, 0x36 size) | pb+0x13c | 54 entries |
| com_perf (0x38 offset, 0x3a size) | pb+0x3c4 | 166 entries |

The other index entries (cpu_gen, ddr2, ddr3, ddr4, ddr5, lp2, lp3, skew, dq_map, further hash blocks) are 0.

**Global info (pb+0x40)**

| Offset | Decoded |
|---|---|
| 0x00 uart_info | id 0 (0x2ad40000), iomux 0, 1500000 baud |
| 0x04 sr_pd_info | bits 31:16 self-refresh idle 0, bits 15:0 power-down idle 13 |
| 0x08 ch_info | first channel 0, channel mask 3, stride type 3 |
| 0x0c info_2t | bits 27, 26, 22, 21, 19 set. Code uses: bit 23 eye scan (0), bit 24 (0), bit 26 -> di[0x98], bit 27 -> di[0x9c], bit 19 -> di[0xa0] inverted |
| 0x10 | log / pstore buffer: address, size, enable bits 7:0 = 0 |
| 0x14 | bit 4 = skip the frequency loop (0); bits 8:5 = 8: type try order 8, 7, 9 (value 9 gives 9, 7, 8; other 7, 8, 9); bits 10:9, 18, 19 -> di[0xac..0xb4] (0); bits 12 and 14 set, use not seen in this group |
| 0x18, 0x1c | not used, 0 |

**LPDDR5 info (pb+0xc8, 13 words)**. Field names follow Rockchip's `struct lp4_info`; the bit layouts marked
"code" are the ones the blob's code reads, the others are from the public header and not checked here.

| Word | Decoded |
|---|---|
| 0 ddr_freq0_1 | F0 = 2736 MHz (bits 11:0), F1 = 534 (bits 23:12) (code, 8a18c) |
| 1 ddr_freq2_3 | F2 = 1320, F3 = 1968 (code) |
| 2 ddr_freq4_5 | not set |
| 3 drv_when_odten | PHY DQ 30, PHY CA 30, PHY CLK 30, DRAM DQ 40 ohm (byte 3 used by code) |
| 4 drv_when_odtoff | same |
| 5 odt_info | DRAM DQ ODT 40 (byte 0, code), PHY ODT 40 (byte 1), DRAM CA ODT 80 (bits 25:18, code), bits 27:26 = 3 |
| 6 odten_freq | DRAM DQ ODT above 800 MHz (bits 11:0, code), PHY ODT above 800 (bits 23:12) |
| 7, 8 sr | slew rates, not set |
| 9 ca_odten_freq | DRAM CA ODT above 800 MHz (bits 11:0, code), 800 (bits 23:12), byte 3 = 40 |
| 10 cs_drv_ca_odt_info | byte 3 = NT-ODT ohm (0, code); bytes 0 and 1 not decoded |
| 11 vref_when_odten | 10-bit fields: 241, 250, 360 (0.1 %) |
| 12 vref_when_odtoff | 500, 500, 500 |

The LPDDR4 block (pb+0x60) and the LPDDR4X block (pb+0x94) have the same layout.

**Hash info**. lp5 (pb+0x11c): `0, 0, 0x800, 0x2000, 0x44000, 0x88000, 0, 0`; words 2..6 are the masks used by
8d524. lp4 (pb+0xfc): eight words of the same kind.

**ch_perf (pb+0x13c)** and **com_perf (pb+0x3c4)**: arrays of `{u32 address, u32 mask, u32 value}`; address
0xffffffff = unused slot. ch_perf addresses are offsets into the channel's DDRCTL (applied by 8d364 when
`<= 0x3fffff`: `reg = (reg & ~mask) | value`), e.g. `0x10200: 0x13f -> 0x136`, `0x20004 + 0x1000*n`,
`0x20008 + 0x1000*n`, `0x20094..0x200a0 + 0x1000*n` (port and QoS registers). com_perf entries are absolute
addresses, applied by 8d3e0 only inside 0x27f00000..0x27ffffff, 0x26010000..0x26013fff and
0x26018000..0x26019fff. Used entries: `2601000c 003f003f 003f0024`; `2601806c/70/74/78 01ff01ff 01ff0101`;
`26012554 ffffffff 40104010`; `26012034, 26012134, 2601203c, 2601213c: 1f1f1f1f 1f1f0001`;
`26012038, 26012138: 7fff7fff 000020c2`; `26012040, 26012140: 1f7f1f7f 1f7f1f02`;
`2601204c, 2601214c: 711f711f 711f001f`; `27f00208 0707 0404`; `27f03008 0707 0101`; `27f13008 0707 0303`;
`27f08098, 27f08118, 27f18898, 27f18918: 1 1`.

## 8. LPDDR5 timing calculation

### 8f114 set_flag(w0)
Stores w0 in global 96220. Always called with 0 before 8f120; no reader found in this group.

### 8e6f4 lp4_timing(x0 cfg, x1 dt, w2 type)
LP4 branch, skipped. Called from 8f120 for types 7 and 8 only.

### 8f120 dram_get_parameter(x0 cfg, x1 dt) -> 0 / -1
Type from `cfg[0x28]` through the jump table at 9207c: 7 and 8 -> 8e6f4; 9 and 10 -> below; other -> -1.
Pure computation, no register access. `dt` is zeroed first (0x2bc bytes).

Inputs: `f = cfg[0x2c]` (MHz), `rate = 2f` (Mbps), `ratio = (cfg[0x68] == 0x80) ? 2 : 4`, `ck = f / ratio`
(CK in MHz), `bankmode = cfg[0x6c]`, `width = cfg[0x10]`, `BL = cfg[0x34]`, `maxcap` = largest rank capacity.
`ns(x) = (x*ck + 999) / 1000` (round up), `max(a, b)`. Errors (-1): rate above 3200 in 2:1 mode, above 8533
in 4:1 mode, or read link ECC with f < 1600.

`byte flag = (width == 8)`. RL set: with read link ECC: 1 if width 8, else 0. Without: width 8 and DBI-read: 2;
width 8 or DBI-read: 1; else 0. Row of the latency tables by rate, see 7.4.

| dt offset | Value | Meaning |
|---|---|---|
| 0x00 | f | |
| 0x04, 0x18 | ns(200000) | tINIT1 (200 us) |
| 0x08 | ns(10) | tINIT2 |
| 0x0c, 0x1c | ns(2000000) | tINIT3 (2 ms) |
| 0x10 | 5 | tINIT4 |
| 0x14 | ns(2000) | tINIT5 |
| 0x20 | ck*3900/1000 | tREFI (3.9 us), rounded down |
| 0x24, 0x28 | max(ns(18), 2) | tRCD, tRPpb |
| 0x2c | max(ns(21), 2) | tRPab |
| 0x30 | max(ns(34), 3); byte-mode die: max(ns(36), 3) | tWR |
| 0x38 | tRBTP + (BG mode ? BL/n_min : BL/n) | read to precharge |
| 0x3c, 0x40 | tRPab + tRAS, tRPpb + tRAS | tRC |
| 0x44, 0x1d4 | max(ns(5), 2); 8B mode: max(ns(10), 2) | tRRD |
| 0x48 | BL/n | tCCD |
| 0x4c | 16B / 8B mode only: max(ns(12), 4), byte-mode max(ns(14), 4) | tWTR |
| 0x50 | read-to-write gap, see below | |
| 0x54 | min(ck*70200/1000, 9*tREFI) | tRAS max |
| 0x58 | max(ns(42), 3) | tRAS min |
| 0x5c | ns(20); 8B mode ns(40) | tFAW |
| 0x60, 0x64 | by maxcap: > 2 GiB 380 / 190 ns; > 1 GiB 280 / 140; > 512 MiB 210 / 120; > 256 MiB 180 / 90; else 130 / 60 | tRFCab, tRFCpb |
| 0x170 | ns(90) | tPBR2PBR |
| 0x70 | tRFCab + max(ns(7.5), 2) | tXSR |
| 0x78 | max(ns(7), 3) | tXP |
| 0x9c | max(ns(14), 5) | tMRD |
| 0xa0 | 8 (2:1) or 4 (4:1) | |
| 0xa4 | tRCD + 2 | |
| 0xa8 | WL minus: 4:1: 1 (rate <= 1600), 2 (<= 3733), 3; 2:1: 1 (<= 533), 2 (<= 1600), 3 (<= 2750), 4 | write latency for the DFI side |
| 0xac | WL + (BL == 16 ? 5 : 9) in 2:1; 4:1: WL + (BL == 16 ? 3 : 5), BG mode WL + (BL == 16 ? 3 : 7) | |
| 0xb4, 0xbc, 0xc4 | RL minus the same step as 0xa8 (2:1) / 1, 2 (<= 3733), 3 (4:1); then with RDQS enabled: -2 (2:1, or 4:1 with preamble code 3), -1 (4:1) | read data enable |
| 0xb0, 0xb8, 0xc0 | 2:1: RL + (BL == 16 ? 5 : 9), +1 above 1600; 4:1 <= 3200: RL + (BL == 16 ? 3 : 5); 4:1 above: RL + 3 (+4 above 3733) + (8B ? 2 : 4); then with RDQS enabled +2 (2:1) / +1 (4:1). 0xb8/0xbc keep the values before the RDQS correction | |
| 0xc8, 0xd4 | (1.5 ns) rounded up | ODT on/off min |
| 0xcc | (1.5 ns) rounded down | |
| 0xd0, 0xd8 | (3.5 ns) rounded up | ODT on/off max |
| 0x100 | max(ns(50), 3) | tZQRESET |
| 0x104 | max(ns(14), 14) | unknown |
| 0x108 | max(ns(20), 14) | unknown |
| 0x134 | table B word 6 | MR1 |
| 0x138 | table B word 5 | table A word 6 | MR2 |
| 0x13c | `cfg[0x48] << 7 | cfg[0x44] << 6 | cfg[0x6c] | 6` | MR3 (PDDS code 6) |
| 0x14c | CA ODT code << 4 (240 -> 1, 120 -> 2, 80 -> 3, 60 -> 4, 48 -> 5, other -> 6, 0 -> 0); if ODT enabled also DQ code (240 -> 1, 120 -> 2, 80 -> 3, 60 -> 4, 48 -> 6, other -> 0) OR 8 | MR11-like, see open points |
| 0x154 | 0 | |
| 0x164 | cfg[0x7c] | MR20 |
| 0x168 | `cfg[0x74] << 6 | cfg[0x70] << 4` | MR22 (link ECC) |
| 0x174 | 2 | |
| 0x17c | max(ns(15), 2) | tSR |
| 0x19c | max(ns(30), 4) | tZQLAT |
| 0x1d8 | max(ns(12), 4), byte-mode max(ns(14), 4) | tWTR_L (BG mode) |
| 0x1ec | 0 | |
| 0x1f0 | table B word `set` | RL |
| 0x1f4 | table B word 3 | WL (set A) |
| 0x1f8 | BL | |
| 0x1fc | table A word `2*(write ECC) + byte flag` | nWR |
| 0x200 | `cfg[0x88] | cfg[0x80] << 1 | cfg[0x90] << 2 | cfg[0x58] << 4 | cfg[0x84] << 6` | MR10 |
| 0x204 | `cfg[0x68] | (rate > 3200 ? 8 : 0) | (cfg[0x78] ? 0x10 : 0)` | MR18 without the WCK ODT bits |
| 0x208 | LPDDR5X only (cfg[0x60] 120 -> 0x40, 240 -> 0x80) | |
| 0x20c | NT-ODT code << 5 (240 -> 1, 120 -> 2, 80 -> 3, 60 -> 4, 48 -> 5, other -> 6) if ODT enabled | MR41 |
| 0x210, 0x214, 0x218 | 2:1: BL/4 each. 4:1 BG mode: BL/4, (BL == 16 ? 2 : 3*BL/16), BL/4. 4:1 8B/16B: BL/8 each | BL/n, BL/n_min, BL/n_max |
| 0x21c | table B word 7 | tWCKENL_WR |
| 0x220, 0x224, 0x228 | table B words 9, 10, 11 | |
| 0x22c | table B word 12 + set | tWCKENL_RD |
| 0x230, 0x234, 0x238 | table B words 15, 16, 17 | |
| 0x23c | 8B mode ns(10), else ns(7.5) | |
| 0x240, 0x25c | 2 | |
| 0x244 | max(ns(6.25), 4), byte-mode max(ns(8.25), 4) | tWTR_S (BG mode) |
| 0x248 | max(ns(7.5), n) - n, n = 4 (2:1) or 2 (4:1) | tRBTP |
| 0x24c | 0 (2:1, 8B/16B); 4:1 BG: BL == 16 ? 2 : BL/16 | |
| 0x250 | ns(10) + 1 | |
| 0x254 | 3 | |
| 0x258 | max(ns(5), 3) | tCSLCK |
| 0x260 | (1.75 ns in units of 1/f) rounded up | uses f, not ck |
| 0x264 | ns(3) | |
| 0x268 | max(ns(14), 6) | |
| 0x26c, 0x270 | 2:1: postamble code + 1, code; 4:1: (code == 2) + 1, (code == 2) | RDQS postamble |
| 0x274 | (0.6 ns) rounded up | |
| 0x278, 0x27c | 1.9 ns (rate <= 3200) or 1.6 ns, rounded up / down | tWCK2DQO max |
| 0x280 | max(ns(10), 5) | tMRW |
| 0x284 | ns(10) | |
| 0x288 | ns(200000) | |
| 0x28c, 0x290 | 2:1: WCK post code + 2, + 1; 4:1: (code != 0) + 1, (code != 0) | WCK postamble |
| 0x294, 0x298, 0x29c | ns(1500), ns(3000), ns(6000) | tZQCAL variants |
| 0x2a0 | ns(30) | |
| 0x2a4..0x2b0 | four rank-to-rank gaps built from RL, WL, BL/n, tWCK2DQO, the ODT times and tWCKENL (code 90108..9033c; three variants: WCK always on with / without NT-ODT, WCK not always on) | |
| 0x2b4 | dt[0x50] before the ECC +1, plus BL/n_min - BL/n_max in BG mode | |
| 0x2b8 | max(ns(8), 2) | |

`dt[0x50]` (read to write): with `X = tWCK2DQO(0x278) + dt[0x270] + RL + (BG ? BL/n_max : BL/n) - dt[0xa8] -
dt[0xcc] + 1`; +2 in BG mode (other modes: +1 in 4:1, +2 in 2:1, and only with RDQS enabled) when NT-ODT is on,
write link ECC off and `cfg[0x94] == 0`; +1 with write link ECC.

After the call 88598 patches for LPDDR5 (ck as above): `dt[0x84] = dt[0x250]`, `dt[0x88] = dt[0x17c]`,
`dt[0x8c] = dt[0x258]`, `dt[0x90] = dt[0x25c]`, `dt[0x98] = dt[0x1e4] = dt[0x1e8] = 0`,
`dt[0x180] = max(dt[0x254], dt[0x240])`, `dt[0x6c] = (3.5 ns)` rounded up, `dt[0x194] = max(ns(14), 10)`.

Check against the trace at 2736 MHz (rate 5472, 4:1, row 9): the table gives MR1 = 0x90, MR2 = 0x99,
MR3 = 0x06, MR10 = 0x99; the trace has the mode register writes `0x0190, 0x0299, 0x0306, 0x0a99`. At the
first init the row is 1 (MR2 = 0x11) with MR3 = 0x16 and MR18 = 0x90, also as traced.

## 9. Open points

- **MR11**: `dt[0x14c]` as decoded sets bit 3 whenever ODT is enabled and maps DQ ODT 40 ohm to code 0, 48 ohm
  to code 6, yet the trace shows MR11 = 0x36 (later 0x06) written at 2736 MHz. Either the writer (882c4 /
  883c8) recomputes the DQ code and masks bit 3, or `cfg[0x50]` is not 40 at that point. Check the code that
  reads `dt[0x14c]`, or break at 8f558 and read `cfg[0x50]`.
- **Die width in the timing input**: `cfg[0x10]` comes from the template (16), but the memory is byte mode
  (`Die BW=8`). Byte mode changes RL set, nWR, tWR and tWTR. Some code outside this group must patch the
  template word 93cc8 or `cfg[0x10]` after detection (strings `use byte mode latency` in 8ac70). The traced
  MR2 = 0x99 does not settle it (MR2 codes are the same for both). Dump `timing_config_g` after the run.
  Answered in `2-ctl-phy-config.md`: the width in the timing input follows the detected die width (section
  1.5), and the controller values traced at 2736 MHz are those of byte mode (point 2 there).
- **tRFC**: with the fixed capacity 0xc0000000 the LPDDR5 path always takes 380 / 190 ns. Confirm by reading
  `dram_timing_g[0x60]` or `RFSHSET1TMG1` after boot.
  Answered in `2-ctl-phy-config.md` section 3.6: after detection `839d0` rewrites the refresh timing for the
  real rank size.
- **SYS_SGRF 0x26004000**: register names and the meaning of `[0x38]`, `[0x6c]`, status 0x26004240 and
  0x27500000 bit 29 are inferred. The final values were not traced (the full trace stops earlier); a register
  dump after `out` should show `0x633, 0, 0x2100, 0x44200, 0x88400, 0x800` at offsets 0..0x14 and
  `0x0fff01f8` at 0x38 (if readable from EL3).
  Settled for the values: the full trace in `traces/` runs to the end and shows exactly these writes at lines
  25692-25699. The meaning of the registers is still inferred.
- **ddr_config = 6**: computed outside this group (`sp[0x38]`); only its use is documented here.
  Its computation is in `1-main-detect.md` section 7 (the address map step).
- **Block at 0x40100000** (0x1320 bytes): layout not decoded; needs 88948 / 88da0. A dump of 0x40100000 after
  boot together with a PHY register dump would map it quickly. Whether TF-A / U-Boot / Linux on this board read
  it is not known from the blob.
  The layout as far as the code shows it is in `4-freq-change.md` ("Saved set point table" and `88948`). The
  open trainer does not write this block (`docs/status.md`, "Not done").
- **ATAGs**: the `tag_ddr_mem` content (`count 1, 0x40000000, 0x2_0000_0000`) and the 8 header bytes of
  garbage at 0x40104008 are predictions; dump 0x401fe000..0x401fe400 and 0x40104000 after `out`.
- Table B words 9, 10, 11, 15, 16, 17 and `dt` fields 0x104, 0x108, 0x23c, 0x250, 0x260, 0x264, 0x268, 0x274,
  0x2b8: formulas are exact, names are guesses or missing; the users are in the controller-register group.
- `gi[0x14]` bits 12 and 14, `info_2t` bits 21, 22: set in the block, no reader in this group.
- DMA2DDR register meanings (0x2c = 0x0e, 0x58 = 7) are unknown; only needed if we want the eye scan.
- The 8 x 40-byte table at 92eb0 and the per-frequency records behind 93bf8 are not decoded here.

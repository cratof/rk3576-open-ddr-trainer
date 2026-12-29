# What the Rockchip trainer does before its first LPDDR5 read

Measured 2026-12-26 on the 8 GB board with `tools/wtrace.py` (hardware watchpoints on every store into the DDR
blocks) and `tools/blobhits.py`; the table of waits is from the disassembly. Trace:
`traces/blob-v1.15-writes-to-mrr53.txt`, and the line numbers below are lines of that file;
`tools/annot.py` adds register names. Trainer: `ddr-v1.15-b56024d209`. Code addresses below are in that build,
written as the last five hex digits of `0x3ffXXXXX`.

This was the first result of studying the trainer. The full analysis is in `blob/`; the init that came out of
it is `src/lp5init.c`.

## Order of events

1. One-time SoC setup (trace lines 1-40): console, timer, writes to blocks the TRM does not describe
   (`0x26004000`, `0x26005000`, `0x27500000`; see `blob/1-main-detect.md` section 4), release of all eight DDR
   pad retention bits in `PMU0_GRF_SOC_CON4` (`0x00cc0000`, then `0x00330000`), `pclk_ddr_root` = `0x47` in
   `CRU_CLKSEL_CON76`.
2. It does not know the memory type. It tries type 8, then 7 (LPDDR4X and LPDDR4 settings, PHY clock mode 1),
   then 9 (LPDDR5). Each try is a full reset and init of both channels followed by nine reads of MR12. On this
   board only the third try gets an answer.
3. LPDDR5 try, per channel (lines 1042-1532), everything at 24 MHz with the DDR PLL in bypass:
   - resets through `DDRnCRU_SOFTRST_CON00`, `CRU_SOFTRST_CON21/22/25/26` and the PHY clock gate in
     `DDR_GRF_CHx_PHY_CON0` bit 3;
   - PHY `CLKMODE_CON` = `0x1a`: mode 2 (MC:CK:WCK = 1:1:2), `clk_2x`, `dll_2x`. The TRM-only bring-up used
     mode 4 (1:1:4);
   - controller timing registers, `MSTR0` = `0x03080008`, address map, `DFIMISC` = 4, ports enabled;
   - PHY scheduler, WCK2CK sync, `LP5_MR_OP*`, `GNR_CON0`, `CAL_CON0..3`, `LP_CON0` = `0x000c4740`;
   - `MRCTRL0` = `0x38` (software init), DLL off, `dfi_init_start`, wait `dfi_init_complete`, then
     `dfi_init_complete_en`; PHY resync pulse; CS pulse through `DDR_GRF_CHx_CON2`;
   - mode register writes to both ranks: MR1=00, MR2=11, MR3=16, MR10=08, MR11=00 (each rank), MR12..15=50,
     MR17=16 (rank 0) and 3e (rank 1), MR18=90, MR20=02, MR25=b0, MR41=00;
   - leave software init, controller ZQ calibration command, wait for normal operating mode, PHY ZQ calibration.
4. Still before any read: frequency change to the PLL. `dfi_init_start`, gate the PHY clock, program the PLL
   (M=88, P=1, S=2: 528 MHz), wait for lock, leave bypass, ungate, `dfi_init_start` = 0, wait complete.
5. PHY DLL start (`MDLL_CON0` bit 6) and wait for lock (`MDLL_CON1` bit 18), refresh settings, `CAL_CON1`.
6. Read sweep: `DFITMG0.dfi_t_rddata_en` from 0x14 upward in steps of 4, with `SCHD_TIME_CON0` in step, one MR12
   read (through `MRCTRL0`, like ours) per value, nine values. The UART line `chN ttot6` follows.

So the blob never reads at 24 MHz. The TRM-only bring-up (`trm-only-bringup/`) stopped at the end of step 3
and tried to read there, in PHY mode 4 with the DLL off.

## Waits between writes (from the disassembly)

| After the write at | Wait for |
|---|---|
| `8399c` (MRCTRL0 start) | `MRCTRL0` bit 31 clear, `MRSTAT` bit 0 clear |
| `839c0` (SWCTL = 1) | `SWSTAT` bit 0 |
| `8ac54`, `84520` + sw_done | `DFISTAT` bit 0 set |
| `84490` + sw_done | `DFISTAT` bit 0 clear |
| `84314` (PLL power up) | PLL `CON6` bit 15 (lock), polled every 1 us, up to 1000 times |
| `8ab90` (DLL start) | `MDLL_CON1` bit 18 |
| `8aa7c` (PHY ZQ start) | `ZQ_CON1` bit 0 |
| `826f4` (OPCTRLCMD) | `OPCTRLSTAT` bit 16 clear, before and after |
| `8a96c` | `STAT` operating mode = 1 |

## Check by replaying the writes

On 2026-12-26 a test build replayed the recorded writes of lines 26-40 and 1042-1532 with these waits and then
ran our own read sweep. MR12 read 0x50 at `dfi_t_rddata_en` 0x18 on both channels; MR5 read 0x06 (SK hynix)
and MR8 0x50 on both channels and ranks; MR4 read 0x87 or 0xc7.
The replay code was replaced by `src/lp5init.c`, which computes the values, and is not in the repository.

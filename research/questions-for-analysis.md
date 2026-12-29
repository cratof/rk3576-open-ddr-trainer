# Questions the TRM-only phase could not answer

A historical record. This list was written on 2026-12-25, when the code had been written from public documents
only and had reached the first point where they do not say what to do. It asks for behaviour ("register X gets
value Y at point Z"), to be found by studying Rockchip's trainer. That study started on 2026-12-26 (see
`SOURCES.md`) and answered all eight questions; each one is followed by its answer and where the details are.
The questions are kept as they were written.

State when written: the payload ran TRM 7.6.3 steps 2-30 at CK 24 MHz (the code now in `trm-only-bringup/`).
Both controllers reached normal operating mode and accepted mode register writes, but a mode register read of
MR5 or MR8 returned 0 for every read-timing value tried, the PHY's read monitors stayed at 0, and the DQ pad
mirror read 0.

1. **Power and pads before step 2.** What is done to supplies, power domains and pad retention before the PHY
   leaves reset? We found `PMU0_GRF_SOC_CON4` = 0xff after power-on (both channels' pads in software
   retention) and clear bits 0 and 2 per channel after step 13. Is that the right register, order and moment?
   Is anything done through the PMU (`PMU_DDR_RET_CON*`, VD_DDR power domain) or a PMIC?

   Answer: the register is right, the moment is earlier. The trainer clears all eight retention bits of both
   channels in two writes during its one-time SoC setup, before the first reset of a PHY. The recorded cold
   starts contain no write to the PMU. `blob/1-main-detect.md` section 4; in our code `soc_prepare()` in
   `src/lp5init.c`.

2. **RESET_n.** Who drives the memory's RESET_n during init: the controller's own sequence or the
   `DDR_GRF_CHx_CON2[13:12]` override? With which timing relative to the CS pulse of step 28?

   Answer: the override is not used: the only values written to `DDR_GRF_CHx_CON2` are the two of the chip
   select pulse. After the DFI init handshake the trainer waits 2210 us, pulses chip select and starts the
   mode register writes 2 us later. `blob/1-main-detect.md` section 7, steps 6 and 7.

3. **First frequency.** Is the first memory access really done at 24 MHz with the DLL off, or only after the
   first frequency change? Which clock ratio (1:1:2 or 1:1:4) and which MR18 value are used at that point?

   Answer: reset, init and the mode register writes are done at 24 MHz with the DLL off, but nothing is read
   there. The first read comes after the switch to the PLL at 528 MHz and the DLL lock. The ratio at that
   point is 1:1:2 (`CLKMODE_CON` = 0x1a) and MR18 is 0x90. `blob-sequence.md`.

4. **Controller DFI timing** at the first frequency: `DFITMG0`, `DFITMG1`, `DFITMG2`, `DFITMG4`, `DFITMG5`
   and `DFIMISC`, and how they follow from RL and WL at other frequencies.

   Answer: `blob/2-ctl-phy-config.md` section 3.3 has the formula of every per-frequency controller register;
   `tools/lp5model.py` computes them.

5. **PHY read path for the first mode register read:** `LP_CON0`, `GNR_CON0` (read latency field),
   `RANK1_CON0`, `CAL_CON0`, `CAL_CON2`, `GATE_CON0`, `SHIFTC_CON0`, `WCK2CKSYNC_CON0/1`, `SCHD_*`, and whether
   `OFFSETD_CON0.ctrl_resync` is pulsed after changing them.

   Answer: `blob/2-ctl-phy-config.md` section 4 (4.2 and 4.3 for the registers named here). The resync pulse
   is given once per channel before the chip select pulse, and again around training steps:
   `blob/1-main-detect.md` section 7 and `blob/3-training.md`.

6. **Which mode registers are written before the first read,** in which order, and when `MRCTRL0.sw_init_int`
   is cleared.

   Answer: MR1, MR2, MR3, MR10, MR11, MR12 to MR15, MR17, MR18, MR20, MR25 and MR41, with the values in
   `blob-sequence.md` step 3; `sw_init_int` is cleared right after them, before the controller's ZQ
   calibration command (`blob/1-main-detect.md` section 7, step 7).

7. **Is the first read issued by the controller (`MRCTRL0`) or by the PHY scheduler (`SCHD_DIRECT_CMD*`)?**

   Answer: by the controller, through `MRCTRL0` and `MRCTRL1`. `blob-sequence.md` step 6;
   `blob/1-main-detect.md` section 10 describes the read function.

8. **MR13 OP[7]** (single or dual VDD2 rail): which value is written on this board?

   Answer: 0 (dual rail): MR13 is written as 0x50. `blob/2-ctl-phy-config.md` section 1.4.

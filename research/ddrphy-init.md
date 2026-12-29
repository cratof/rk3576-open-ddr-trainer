# DDRPHY low-frequency init: what the RK3576 TRM defines

Written 2026-12-25, before Rockchip's trainer was studied; `SOURCES.md` says what was used later. A few
passages were corrected afterwards and say so.

Source: RK3576 TRM v1.2 only (Part 2 chapter 7 "DMC" and the DDRPHY/DDRCTL register chapters; Part 1 for
DDR_GRF), read through `tools/trm.py` and the text of the TRM (see `SOURCES.md`). Silicon reset values come from
`research/trm-reset-check-2026-12-25.txt`. No vendor binary, disassembly or other code was used for this note.

What this note asks and could not answer was answered later from the trainer: the working sequence is
`src/lp5init.c`, described in `docs/how-it-works.md`; section 8 says where each answer is.

Conventions used below:

- "TRM" marks what the manual states. "Derived" marks arithmetic or a reading of mine that the manual does not
  state in those words. "Unspecified" marks a gap.
- Register offsets are relative to each DDRPHY base. Bit ranges are inclusive. `tFS` is the PHY's fine delay
  step; the TRM defines it only as `tCK / ctrl_lock_value`.
- DS0 / DS1 = data slice 0 / 1 = DQ[7:0] / DQ[15:8]. "ctrl slice" = CA/CS/CK side.
- DDR_GRF base is 0x26012000. Most DDR_GRF control registers use the upper 16 bits as a per-bit write enable
  for the lower 16.

## 0. Things that matter most

1. The TRM's 42-step flow never reads from the DRAM at 24 MHz. Steps 29-30 only send MRW. Everything that makes
   a read work (WCK enable, PHY scheduler clock, WCK timing, gate/read settings) is placed in steps 39-42,
   after the switch to the target frequency. A mode register read at 24 MHz therefore needs a subset of steps
   39, 40 and 42 pulled forward, and the TRM gives no low-frequency values for them.
2. `DDRPHY_LP_CON0.wck_enable` resets to 0 ("LPDDR4 option"). Without WCK an LPDDR5 device cannot return read
   data, so this bit (and `ctrl_scheduler_en`) is a hard prerequisite for MRR.
3. `DDRPHY_CAL_CON0.freq_offset_en` resets to 1, and its description says it should be 0 whenever the DLL is
   off. Step 24 turns the DLL off, so this bit has to be cleared for the low-frequency phase. The TRM step
   list does not mention it.
4. `DDRPHY_MDLL_CON0` resets with `ctrl_dll_on=1` and `ctrl_start=1`, i.e. the DLL is already trying to lock
   at 24 MHz when the PHY leaves reset.
5. The ctrl-slice IO fields in `DDRPHY_ZQ_CON0` reach the pads only on a 0 to 1 edge of `zq_manual_str` (or
   during a frequency change). So "IO settings" written at step 23 take effect at step 33 at the earliest.
6. Read ODT is disabled at reset (`CAL_CON2.ctrl_rodt_disable=1`) although a 60 ohm termination value is
   selected.

## 1. Steps 22-33 and 39-42

For each step: what the TRM says, the registers that can hold it, and what is missing.

### Step 22: "read latency, write latency and burst length and so on"

The TRM names no register here. Candidate fields, from the register chapter:

| Item | Register.field | Offset, bits | Reset | Unit / encoding (TRM) | Gap |
|---|---|---|---|---|---|
| Read latency rank 0 | GNR_CON0.ctrl_rdlat_rank0 | 0x0000 [5:0] | 0x11 | "Read latency (RL) for rank0", nothing else | Unit not stated. Whether it is the JEDEC RL in tCK, or RL plus a PHY offset, is not stated |
| Read latency rank 1 | RANK1_CON0.ctrl_rdlat_rank1 | 0x0A1C [5:0] | 0x20 | Used only when RANK1_CON0.per_rank_rl_enable [18] = 1 (reset 0) | Same |
| RL extension | CAL_CON4.cmdfifo_wl_ext | 0x0014 [14] | 0 | LPDDR5 only; when 1 "PHY can support RL = 21"; tied to auto DQS clean | What limit applies when 0 is not stated |
| Write latency (scheduler) | SCHD_TIME_CON0.WL | 0x0A2C [5:0] | 0x12 | Latency for generating dfi_wrdata_en after a write command issued by the PHY scheduler; 7.6.5 says match the DRAM WL | Only used for PHY-generated commands. No PHY field takes WL for controller-driven writes |
| rddata_en latency (scheduler) | SCHD_TIME_CON0.phy_t_rddata_en | 0x0A2C [10:6] | 0x07 | trddata_en = (RL + phy_t_rddata_en) memory clocks; RL + phy_t_rddata_en must be even, else add 1. 7.6.5 says set to 6 | For PHY-generated reads only |
| Additional WL | SCHD_TIME_CON3.Additional_WL | 0x0A38 [1:0] | 0 | 00 WL, 01 WL+1, 10 WL-1; for write training | |
| Burst length | GNR_CON0.ctrl_bstlen | 0x0000 [13:8] | 0x10 | 0x10 = BL16, 0x20 = BL32; ignored when ctrl_otf_bl=1 | |
| On-the-fly BL | GNR_CON0.ctrl_otf_bl | 0x0000 [14] | 1 | 1 = on-the-fly BL enabled | Which value LPDDR5 needs is not stated |
| BL/n | SCHD_TIME_CON3.tBL_divn | 0x0A38 [7:4] | 0x8 | LPDDR5: BL/n | For scheduler commands |
| Write preamble | GNR_CON0.ctrl_twpre | [15] | 0 | 0 = 2 tCK (higher speeds), 1 = 1 tCK (lower speeds) | Wording is LPDDR4-style (DQS); LPDDR5 meaning not stated |
| Write postamble | GNR_CON0.ctrl_twpst | [27] | 0 | 0 = 0.5 tCK, 1 = 1.5 tCK, "vendor specific" | Same |
| Read preamble | CAL_CON2.ctrl_rpre_opt | 0x000C [31] | 0 | LPDDR5: 0 = 2 tWCK static, 1 = 2 tWCK static + 2 tWCK toggle | Must match DRAM MR10 |
| Read postamble | CAL_CON1.ctrl_rpost_opt | 0x0008 [15:14] | 0 | LPDDR5: 00 = 0.5 tWCK, 01 = 2.5 tWCK, 10 = 4.5 tWCK static | Must match DRAM MR10 |
| Bank mode | CAL_CON0.LP5_16bank_mode | 0x0004 [15] | 0 | 1 = 16 bank, 0 = 4 BG / 4 bank; ignored for 8 bank | |
| Ranks | GATE_CON0.rank_en | 0x001C [25:24] | 3 | 11 both ranks, 01 rank 0, 10 rank 1; used for read-command decode and gate generation | |
| Slice enable per rank | GATE_CON0.rank0_dsen / rank1_dsen | [1:0] / [13:12] | 3 / 3 | bit per data slice | Silicon reads 0x0300F00F: bits [3:2] and [15:14], documented as reserved, read 1 |
| Per-rank DLL codes | CAL_CON0.wr_per_rank_en / rd_per_rank_en / cs_default | [29] / [28] / [31:30] | 1 / 1 / 1 | Per-rank write and read codes; cs_default used when wr_per_rank_en=0 | Requires training on both ranks when 1 |
| DLL off companion | CAL_CON0.freq_offset_en | [23] | 1 | "should be set to 1'b0 if DLL is off" | Not in the step list; must be cleared for steps 24-33 |
| CA pin mapping | CASWIZZLE_CON | 0x0A98 | 0x65432100 | 3-bit field per SoC CA bit (p0 [2:0], p1 [10:8], p2 [14:12], p3 [18:16], p4 [22:20], p5 [26:24], p6 [30:28]) giving the DRAM CA bit it is wired to. Extra field `ext_dfi_addressH_p0` at [6:4] | Used by PHY-generated commands; the controller must swap dfi_address itself |

Relation to DFI timing in the controller (DDRCTL_DFITMG0_FREQn, 0x0580): `dfi_tphy_wrlat` [5:0],
`dfi_tphy_wrdata` [13:8], `dfi_t_rddata_en` [22:16] are all in "DRAM data clock cycles" and all say "refer to
PHY specification for correct value". The TRM contains no such PHY specification. This is the main gap for a
controller-issued MRR: the formula linking RL, `ctrl_rdlat_rank0` and `dfi_t_rddata_en` is not given.

Derived consistency check on reset values: with the 1:4 formulas in WCK2CKSYNC_CON1 (below),
`ctrl_wckdur_adj` reset 0x34 = (9+4)*4 and `ctrl_rwckdur_adj` reset 0x58 = (18+4)*4, i.e. the reset values
correspond to WL = 9 and RL = 18, while `ctrl_rdlat_rank0` resets to 17 and `SCHD_TIME_CON0.WL` to 18. So the
reset values are not one coherent operating point and cannot be used to infer the RL offset.

### Step 23: "Apply DDRPHY IO settings before ZQ calibration"

Nothing more is said. The IO-related fields are listed in section 4. Fields that plausibly belong here and are
not drive/ODT/Vref tuning:

| Register.field | Offset, bits | Reset | Meaning |
|---|---|---|---|
| GNR_CON0.ctrl_cmosrcv | 0x0000 [6] | 0 | 0 = differential receiver for high speed; 1 = CMOS receiver "for low speed operation (under 400MHz)" for DQ, DM and DQS |
| GNR_CON0.ctrl_dfdqs | [26] | 1 | 1 = differential DQS receiver, 0 = single-ended |
| GNR_CON0.write_se_dqs / write_se_ck, LP_CON0.write_se_wck | [18] / [17], 0x0018 [3] | 0 | Single-ended drive of DQS / CK / WCK to save power; CK and WCK must be switched together for LPDDR5 |
| LP_CON0.ds_io_pd | 0x0018 [14] | 1 | 1 = DQ/DM/DQS receivers on only during reads; 0 = always on |
| LP_CON0.cs_io_pd | [15] | 0 | 1 = command drivers power down dynamically |
| LP_CON0.ctrl_pulld_dqs | [1:0] | 3 | 11 = DQS pulled down (and NDQS pulled up when ctrl_dfdqs=1). Must stay set when gate training is not used |
| LP_CON0.ctrl_pulld_dq | [17:16] | 0 | 11 = DQ/DM pulled down while high-Z ("debug"; normal = 0) |
| LP_CON0.ctrl_dq_rcv_on | [7] | 0 | Forces DQ receiver on |
| ZQ_CON0.zq_mode_lp4, ZQ_CON6.zq_ds0_lp4 / zq_ds1_lp4 | 0x03C8 [31], 0x03E0 [0] / [8] | 1 | VSSQ-termination receiver mode |
| ZQ_CON0.zq_rgddr3, ZQ_CON6.zq_ds*_rgddr3 | [20], [2] / [10] | 0 | "GDDR3 mode"; no guidance |

Unspecified: which of these Rockchip intends for LPDDR5 at 24 MHz, in particular whether `ctrl_cmosrcv=1` is
required below 400 MHz or merely allowed.

### Step 24: DLL force for < 100 MHz

TRM: `DDRPHY_MDLL_CON0.ctrl_force = 11'h2ef`, `ctrl_dll_on = 0`.

MDLL_CON0 (0x00B0), reset 0x2000017E:

| Bits | Field | Reset | Meaning |
|---|---|---|---|
| 31:24 | ctrl_start_point | 0x20 | Number of delay cells where lock search starts |
| 23 | clkm_cg_en_sw | 0 | 1 = master DLL clock gated (freezes lock value; used during training) |
| 18:8 | ctrl_force | 0x001 | Used in place of ctrl_lock_value[9:0] (one DRAM clock period in delay steps) only when ctrl_dll_on = 0; generates the 270 degree clock and the 90 degree DQS shift |
| 7 | ctrl_half_gtlich_mask_ignore | 0 | DVFS glitch mask option |
| 6 | ctrl_start | 1 | 1 = locking enabled, 0 = master DLL reset |
| 5 | ctrl_dll_on | 1 | 1 = DLL on. Must be set before ctrl_start |
| 4:1 | ctrl_ref | 0xF | Jitter filter for ctrl_locked. 0001 to 1110 = 16 to 120 clocks (8 per step). 1111 = once ctrl_locked and dfi_init_complete are set they stay set until rst_n |
| 0 | ctrl_half | 0 | Low-speed lock mode for 266 to 533 MHz DFI PHY clock |

Derived: keeping the other reset fields, step 24 gives `MDLL_CON0 = 0x2002EF5E` (force 0x2EF, dll_on 0,
ctrl_start left at 1). The TRM does not say whether ctrl_start should also be cleared while the DLL is off.

Unspecified: why 0x2EF (751 steps), what tFS is, and the maximum delay-line length. A note in DVFS0_CON1 says
`ctrl_force/4` is the base code of the read path when the DLL is off and read training is disabled; the
OFFSET* registers say shifted values are limited to a quarter of the maximum master delay.

"and update" in the step title: no update action is listed. The only documented way to push DLL codes and reset
the PHY FIFOs by software is `OFFSETD_CON0.ctrl_resync` (0x0050 [24], rising-edge triggered, set then clear).
In PHY-initiated update mode (`upd_mode` [28] = 0, reset) a dfi_phyupd_req/ack handshake has to follow the
edge; in MC-initiated mode (`upd_mode` = 1) the update proceeds without handshake. Whether a resync is needed
after step 24 is not stated.

### Step 25: DFI initialization

TRM: set `ctrl_dll_on = 0` (again), controller raises dfi_init_start, wait for dfi_init_complete to rise.

| Signal | Normal driver | Override | Observation points |
|---|---|---|---|
| dfi_init_start | DDRCTL_DFIMISC.dfi_init_start (0x10510 [5]), written inside a sw_done=0 / sw_done=1 bracket | DDR_GRF_CHx_PHY_CON0 [6] sel, [7] value | DDR_GRF_CHx_PHY_STATUS0 [3]; DDRPHY_MON_CON0 [26] |
| dfi_init_complete | DDRPHY | DDR_GRF_CHx_PHY_CON0 [4] sel, [5] value (towards DDRCTL) | DDRCTL_DFISTAT [0]; DDR_GRF_CHx_PHY_STATUS0 [4]; DDRPHY_MON_CON0 [25] |

Unspecified: what makes the PHY raise dfi_init_complete with the DLL off, and how long it takes.
`LOCK_CHECK_CON` (0x0E08) can additionally gate dfi_init_complete on lock-value stability, but only when
`lock_check_avg_en` [0] = 1 (reset 0).

Step 19 has already cleared `dfi_init_complete_en`, so the controller does not start DRAM init on its own when
dfi_init_complete arrives.

### Steps 26-27 (controller, listed for context)

- 26: `DDRCTL_MRCTRL0 = 0x8`, i.e. `sw_init_int` [3] = 1: software may issue MRW/MRR before the automatic
  SDRAM init. The field description adds that it must be cleared afterwards or the init routine will not
  restart. The TRM steps never clear it explicitly.
- 27: sw_done=0; `dfi_init_start = 0`, `dfi_init_complete_en = 1`; sw_done=1.

### Step 28: CS toggle (power-down exit)

TRM: wait "an appropriate period" according to `DDRCTL_INITTMG1.dram_rstn_x1024`, then write
DDR_GRF_CHA_CON2[7:0] and DDR_GRF_CHB_CON2[7:0] = 0xFF, then 0x00.

DDR_GRF_CHA_CON2 (0x0008) / CHB_CON2 (0x0108), reset 0, hiword write-enable:

| Bits | Field | Meaning |
|---|---|---|
| 13 | pre_dfi0_reset_n_sel | 0 = DDRCTL drives the PHY's dfi_reset_n; 1 = bit 12 drives it |
| 12 | pre_dfi0_reset_n | Level of dfi_reset_n when bit 13 = 1 |
| 11:8 | csysreq_axi_pmu, csysreq_axi_hwlp, csysreq_ddrc_pmu, csysreq_ddrc_hwlp | Low-power request routing |
| 7:6, 5:4, 3:2, 1:0 | pre_dfi0_cs_combo_P3 .. P0 | "These grf bits drive dfi_cs_P3..P0": two bits (CS1, CS0) for each of the four DFI phases |

Derived: the two writes are 0x00FF00FF then 0x00FF0000 to each register.

Unspecified:
- How the GRF bits combine with the controller's own dfi_cs (OR, or a hidden mux). There is no select bit.
- The length of the CS high pulse and the wait before it. `dram_rstn_x1024` is in units of 1024 DRAM clocks
  and resets to 0; `INITTMG0.pre_cke_x1024` (reset 0x4E: the wait between reset and the first high level on
  CKE, which is CS for LPDDR5) and `post_cke_x1024` (reset 2) are the related controller timers.
- Whether the controller's init state machine is already running here (step 27 has just set
  dfi_init_complete_en) and therefore drives RESET_n itself during this window.

### Steps 29-30 (controller)

- 29: the controller starts the memory initialization with MRW commands. Interface: MRCTRL1.mr_data
  [15:8] = MR address, [7:0] = data; MRCTRL0.mr_rank [5:4], mr_type [0] (0 write, 1 read), then mr_wr [31] in a
  separate write; poll MRSTAT.mr_wr_busy [0]. Which mode registers and values: unspecified.
- 30: poll DDRCTL_STAT.operating_mode for normal.

### Step 31: "vref related registers settings without vref training"

No values given. Registers: ZQ_CON1.zq_vref (ctrl slice), ZQ_CON9.zq_ds0_vref / zq_ds1_vref (data slices),
plus the DRAM-side CA Vref helper CBT_CON0.cbt_ca_vref. See section 4. Encoding of the 6-bit code is not in
the TRM.

### Step 32: "ODT related registers settings"

No values given. Registers: ZQ_CON0.zq_mode_term / zq_mode_noterm, ZQ_CON6.zq_ds*_term / zq_ds*_noterm,
CAL_CON2.ctrl_rodt_disable and the ctrl_read* timing fields. See section 4.

### Step 33: PHY ZQ calibration

TRM sequence: set ZQ_CON0.zq_clk_div_en; set ZQ_CON0.zq_manual_str; wait for ZQ_CON1.zq_done; clear
zq_manual_str; clear zq_clk_div_en. Field detail is in section 6. This calibrates the SoC's own drivers against
the ZQ_A / ZQ_B pads; DRAM ZQ calibration is a controller function.

### Steps 34-38 (frequency change and DLL lock; controller, CRU and GRF, listed for context)

After the handshake at the new frequency: set GRF PHY_CON0 [5] then [4] so the controller sees
dfi_init_complete from the GRF; set MDLL_CON0.ctrl_dll_on = 1; write ctrl_start 0 then 1; wait for
MDLL_CON1.ctrl_locked; clear GRF PHY_CON0 [4]. The reason given: turning the DLL on pulls dfi_init_complete
low, which upsets the controller.

### Step 39: "DDRPHY SFR settings"

| TRM setting | Register, bit | Reset | Field meaning |
|---|---|---|---|
| LP_CON0.wck_enable = 1 | 0x0018 [9] | 0 | 1 = WCK enable (LPDDR5), 0 = disable (LPDDR4) |
| LP_CON0.ctrl_scheduler_en = 1 | 0x0018 [6] | 0 | PHY scheduler clock enable; "LPDDR5 should be enabled" |
| LP_CON0.ctrl_dqs_drv_off = 1 if write link ECC is disabled | 0x0018 [8] | 0 | Turns the DQS output driver off; "should be enabled when LPDDR5 is used" |
| GNR_CON0.wdqs_oen_mode = 1 | 0x0000 [19] | 0 | 1 = DQS driven only during writes; 0 = driven except during reads (then ds_io_pd must be 1) |

Derived: LP_CON0 = 0x000C4743 from the reset value 0x000C4403.

Other LP_CON0 fields: ctrl_wck_phy_cg_en_ignore [19:18] reset 3 (WCK ignores phy clock gating, per byte, for
WCK free-running mode); scheduler_HW_clock_gating_disable [13]; pcl_pd [12] (control-logic clock gating, enable
only after all initial training; several SW-mode fields require pcl_pd = 0); mdll_cg_en [11]; dqs_enable [10]
reset 1.

Unspecified: why these are placed after the frequency change, and whether they are safe to set at 24 MHz.

### Step 40: "wck_adj, rwck_adj, wckdur_adj, rwckdur_adj ... gate/read settings"

WCK2CKSYNC_CON1 (0x0AE0), reset 0x23340758. DVFS copies at 0x0AE4 / 0x0AE8.

| Bits | Field | Reset | TRM rule for CK:WCK = 1:4 |
|---|---|---|---|
| 31:28 | ctrl_wck_adj | 0x2 | WCK start point for writes = tWCKPRE_toggle_WR / 4 |
| 26:24 | ctrl_wck2ck_static | 0x3 | = tWCKPRE_Static |
| 23:16 | ctrl_wckdur_adj | 0x34 | WCK duration for writes = (WL + 4) * 4 tWCK |
| 12:8 | ctrl_rwck_adj | 0x07 | WCK start point for reads = tWCKPRE_toggle_RD / 4 |
| 7:0 | ctrl_rwckdur_adj | 0x58 | WCK duration for reads = (RL + 4) * 4 tWCK |

(For 1:2 the divisors and factors become /2, (WL+8)*2, (RL+8)*2; rwck_adj stays /4 in the text.)

Every field refers to an "LPDDR5 WCK2CK sync parameter reference guide on PHY Datasheet" that is not part of
the TRM. Units of wck_adj / rwck_adj / wck2ck_static are not stated (tCK is the natural reading of
"tWCKPRE_toggle/4"). tWCKPRE values come from the DRAM datasheet for the chosen WL/RL set.

Gate/read settings: no values given. Fields:

| Register.field | Offset, bits | Reset | Meaning |
|---|---|---|---|
| CAL_CON0.gate_cal_mode | 0x0004 [1] | 0 | 1 = use gate-training result; 0 = gate positioned by ctrl_shiftc |
| CAL_CON2.ctrl_shgate | 0x000C [29] | 0 | 0 = gate length BL/2 + N (N from ctrl_gateduradj; for use with DQS pull-down); 1 = BL/2 minus 1 (the operator is garbled in the text dump; "-" assumed) |
| CAL_CON2.ctrl_gateadj (+ ctrl_gateadj_ext [2]) | [23:20] | 0 | Gate start in clock cycles relative to end of RL. Bit 3 = subtract, bits 2:0 = amount; ext adds 8 |
| CAL_CON2.ctrl_gateduradj (+ ext [3]) | [27:24] | 2 | Gate duration adjust, same encoding |
| CAL_CON2.ctrl_readadj (+ ext [10]) | [15:12] | 1 | Start of the internal "ctrl_read" (read ODT / receiver window), same encoding |
| CAL_CON2.ctrl_readduradj (+ ext [11]) | [19:16] | 0 | Its duration |
| CAL_CON2.ctrl_read_width | [1:0] | 0 | 0 = termination window BL/2 + 1.5 cycles (recommended), 1 = BL/2 + 1 |
| CAL_CON2.ctrl_maskdur_adj | [9:8] | 3 | Single-ended NDQS glitch mask: 11 = 3.5 tCK, 10 = 4.5, 00 = 5.5 |
| SHIFTC_CON0.ctrl_shiftc0 / 1 | 0x004C [2:0] / [5:3] | 0 | Gate delay as fraction of clock: 000 = 0, 001 = T, 010 = T/2, 011 = T/4, 100 = T/8, 101 = T/16, 111 = 3T/4. Used when gate_cal_mode = 0. Valid only after a dfi_ctrlupd_req pulse |
| OFFSETC_CON0, GTCC_CON0 | 0x0040, 0x0A18 | 0 | Signed fine offsets on the gate (bit 9 = subtract, [8:0] steps) |
| OFFSETR_CON0 | 0x0020 | 0 | Signed fine offset on read DQS per slice |
| OFFSET_DQ_CON0 | 0x003C [6:0] / [13:7] | 0 | Extra delay on read DQ/DM per slice so DQS leads DQ before read training |
| READ_DQ_OFFSET_CTRL0..5 (+ _CS1) | 0x0978..0x09A4 | 0x37 per bit | "Initial DLL code" per read DQ bit |
| CAL_CON3.auto_dqs_clean | 0x0010 [11] | 0 | Auto DQS clean; preconditions listed in the field (gate training off, differential IO with VSSQ termination, ctrl_shgate = 0, ctrl_gateduradj = 0001, ctrl_gateadj = 1001 if tDQSCK(min) <= 2 tCK else 0000) |
| CAL_CON4.glitch_removal_en / glitch_removal_length | 0x0014 [22] / [23] | 0 / 1 | Postamble glitch removal for auto DQS clean; length 0 = 1.5 tCK, 1 = 1 tCK |
| TESTIRCV_CON0.dqs0_testircv / dqs1_testircv | 0x0400 [3:0] / [7:4] | 0 | 7.6.5.2 says set both to 3 for auto DQS clean |

7.6.5.2 gives two ways to get a clean read strobe without gate training:

- Auto DQS clean, "mandatory above 3200 Mbps": testircv = 3, gate_cal_mode = 0, auto_dqs_clean = 1,
  ctrl_rodt_disable = 0. RL must be at least the value in Table 7-3, DRAM postamble 4.5 tWCK static and
  preamble 2 tWCK static, 2 tWCK toggle or 4 tWCK static. Table 7-3 is printed rotated, one letter per line in
  the text of the TRM; read from it, the minimum read latency is:

  | PHY mode | Memory | Minimum RL with auto DQS clean |
  |---|---|---|
  | 0 | LPDDR4/4X | 28 CK |
  | 1 | LPDDR4/4X | 24 CK |
  | 2 | LPDDR5 | 14 CK (28 WCK) |
  | 3 | LPDDR5 | 9 CK (36 WCK) |
  | 4 | LPDDR5 | 9 CK (36 WCK) |

- "DQS clean using IO RCV single-ended mode on VSSQ termination", "mandatory under 3200 Mbps": the text only
  says that the receiver's single-ended mode and its ODT have to be on. No register or field is named.

Added later, from the values in `research/blob/2-ctl-phy-config.md` section 4.3, which are also what
`src/lp5init.c` writes. Both recipes are in use, and neither operating point runs gate training:

- At 2736 MHz (5472 Mbit/s): PHY mode 4, `CAL_CON3.auto_dqs_clean` = 1, `TESTIRCV_CON0` low byte 0x33,
  `CAL_CON2.ctrl_rodt_disable` = 0. RL is 15 (16-bit dies) or 16 (byte mode), above the 9 CK of the table.
- At 528 MHz (1056 Mbit/s): PHY mode 2 with RL 8, below the 14 CK of the table, so auto DQS clean is off;
  `GNR_CON0.ctrl_dfdqs` = 0 selects the single-ended DQS receiver, as the second recipe asks.

### Step 41: initial training

Section 7.6.5. Summary of what must be set first: OFFSETD_CON0.upd_mode = 0; DVFS_CON.freq_train (0x00B8
[11:0], MHz of the DFI PHY clock, reset 0x640); initial Vref; MDLL_CON0.clkm_cg_en_sw = 1 (the text says
MDLL_CON1, which has no such field); SCHD_TIME_CON0.phy_t_rddata_en = 6 and WL = DRAM WL;
SCHD_TIME_CON1.tCCD = 8, tWTR = 0x1F; LP5_MR_OP0/1 = the DRAM's current MR values; then per-training enables
in SCHD_TRAIN_CON0 and phy_train_en [0], wait phy_train_done [1], clear phy_train_en. Afterwards:
clkm_cg_en_sw = 0, CAL_CON5.wrtrn_cyc_mode = 0, CAL_CON0.cal_vtc_en = 1, CAL_CON0.dvfs_wr_train_en = 1,
toggle ctrl_resync.

Low-speed rule: PHY training below 1600 Mbps in modes 3/4 (below 1067 Mbps in mode 2) requires WCK always-on
mode (WCK_MODE_APB = 1, CAS_EN = 0, DRAM MR18 OP[4] = 1, controller holds dfi_wck_en at 1 after one CAS).
Write training below 533 MHz has its own recipe (dvfs_wr_train_en = 1, dvfs_wr_start_adj = 0,
wrtrn_cyc_en = 0, then add lockvalue/4 to the results by SW mode).

### Step 42: WCK mode before normal operation

| Mode | WCK2CKSYNC_CON0.ctrl_WCK_MODE_APB (0x0ADC [1:0]) | SCHD_CMD_CON0.CAS_EN_APB (0x0A70 [0]) |
|---|---|---|
| WCK always on | 1 | 0 |
| WCK always-on disabled | 0 | 1 |

Reset is 0 / 1, i.e. already the "always-on disabled" pair. Field text: mode 00 = WCK driven by the PHY during
PHY training and by the controller in normal operation; 01 = always driven by the controller; 10 = always
driven by the PHY (debug). `ctrl_wck_out_enable_APB` [3:2] selects idle WCK pad state per slice (0 high-Z,
1 low).

## 2. Register group catalogue

Offsets in hex. "S:" gives the silicon reset where it differs from the TRM.

| Group | Registers (offset) | Purpose |
|---|---|---|
| GNR | GNR_CON0 (0000, 0x44005011) | DLL update policy, DDR type, DQS/CK single-ended options, BL, receiver type, RL rank 0 |
| CAL | CAL_CON0 (0004, 0x789606C0), CAL_CON1 (0008), CAL_CON2 (000C, 0x42001300), CAL_CON3 (0010, 0xFC7F9000), CAL_CON4 (0014), CAL_CON5 (0160) | Training modes, per-rank enables, VT compensation, gate/read window timing, SW-restore modes, step sizes |
| LP | LP_CON0 (0018, 0x000C4403), DFI_LP_CON0 (0E04) | Power-down and clock gating, WCK/scheduler enables, DQS pulls; DFI low-power response times |
| GATE | GATE_CON0 (001C; S: 0x0300F00F), SHIFTC_CON0 (004C), OFFSETC_CON0 (0040), GTCC_CON0 (0A18), CAL_GT_CS0/CS1_VWMC0 (00F0, 05E4), CAL_GT_CS0/CS1_CYC (00FC, 05F0), GT_STATUS_CON0/1 (058C, 0590), GT_FSM_STATUS_CON1 (0594) | Rank enable, manual gate placement, gate training results and debug flags. GT_STATUS reads non-zero and different per channel on silicon (floating DQS sampled) |
| OFFSET* | OFFSETR_CON0 (0020), OFFSETW_CON0 (0030), OFFSET_DQ_CON0 (003C), OFFSETD_CON0 (0050), OFFSETO_CON0 (0058), FREQ_OFFSET_CON (0680, RO) | Signed fine offsets for read DQS, write DQ, read DQ, CA, DQ output enable. OFFSETD_CON0 also holds ctrl_resync, upd_mode, resync flags |
| WR_LVL | WR_LVL_CON0..3 (006C..0078), CAL_WRLVL_STAT (00E4) | Write (WCK2CK) levelling codes, timing, result |
| CA deskew | CA_DESKEW_CON0..6 (007C..0094) | Per-bit delay for CA0..6, CK, CS0/1, CKE0/1 in tFS |
| MDLL | MDLL_CON0 (00B0, 0x2000017E), MDLL_CON1 (00B4; S: 0x00200000), MDLL_CON2 (0AFC), LOCK_VAL0..2 (0728..0730), LOCK_CHECK_CON (0E08) | Master DLL control, lock status, forced value, lock monitors |
| TDLL | TDLL_CON0/1 (0A9C, 0AA0), TDLL_MON* (0AA4..0AB0), DQ*PARITY* (0AB4..0AD0), READCAL_URG_DS0/1 | "For debug purpose" only |
| ZQ / drive / ODT / Vref | ZQ_CON0 (03C8, 0xFF807404), ZQ_CON1 (03CC, 0x00140000), ZQ_CON2 (03D0), ZQ_CON3 (03D4, 0x003F3F3F), ZQ_CON5 (03DC; S: 0x073F003F), ZQ_CON6 (03E0, 0x2121), ZQ_CON9 (03EC, 0x1414), ZQ_CON12 (03F8, 0x0707), TESTIRCV_CON0 (0400, 0x00080000), Periodic_ZQ_CON (0C70) | See sections 4 and 6 |
| Duty | WRITE/READ_DQ_DLINE_DUTY_CTRL*, WRITE_DQS_DLINE_DUTY_CTRL0, CK_DLINE_DUTY_CTRL0 (09A8..09E4), IO_DUTY_CTRL0..5 (09E8..09FC), DQSDUTY_CON0..7 (0B80..0B9C), DUTY_CAL0 (06BC), DVFSx_DCC_CON0 | Duty-cycle trims. IO_DUTY_CTRL0..3 have no reset value in the TRM summary table |
| WCK | WCK2CKSYNC_CON0 (0ADC), WCK2CKSYNC_CON1 (0AE0), WCKOSC_CON0..3 (0DE0..0DEC) | WCK driving policy and timing; WCK oscillator tracking |
| CBT | CBT_CON0 (0600; S: 0x0003E24D), CBT_CON2 (0608), CBT_CON3 (060C, 0x00C80000), CBT_CON5 (05F4; S: 0x000D340A), CBT_CMD (05FC; S: 0x0008043F), CBT_CAL_STAT0 (0BC4), CMD_DESKEWC_CODE0..4, CMD_LEFT/RIGHT_CODE* (0BB0..0BEC), DQ_IO_RDATA0 (03A0) | Command bus training; also direct control of CKE/CS, ODT and RESET pads during CBT |
| Scheduler | SCHD_CON0 (0A20, 0x40), SCHD_TRAIN_CON0/1 (0A24, 0A28), SCHD_TIME_CON0..3 (0A2C..0A38), SCHD_DIRECT_CMD0..4 (0A5C..0A6C), SCHD_CMD_CON0..2 (0A70..0A78), SCHD_CMD_GATING0/1 (0AEC, 0AF0), SCHD_FSM (0A90), OP_CODE_RDC (0A7C), LP4_MR_OP0/1, LP5_MR_OP0/1 (0A88, 0A8C), LP5_MR_OP2 (0E34), WRTRN_PARA_CON0 (0DF8), PHYUPD_PARA_CON0 (0E40) | PHY-internal command generator: timing, training enables, software-issued commands, shadow copies of DRAM MRs |
| Clock mode | CLKMODE_CON (0A94, 0x09), CASWIZZLE_CON (0A98) | MC:CK:WCK ratio; CA bit mapping |
| Latency | GNR_CON0.ctrl_rdlat_rank0, RANK1_CON0 (0A1C, 0x00020820), SCHD_TIME_CON0, CAL_CON4.cmdfifo_wl_ext, PTC_CON6 (wrlatadj/rdlatadj, "feedback" test mode) | See step 22 |
| DVFS copies | DVFS_CON (00B8), DVFS0/1_CON0..6 (00BC..00E0, 0934/0938, 0A00/0A04), DVFS_UPD_CON0/1, DVFS0/1_SCHD_TIME_CON0..3 (0A3C..0A58), DVFS0/1_WCK2CKSYNC_CON0/1, DVFS0/1_CLKMODE_CON (0BF0, 0BF4), DVFS0/1_WCKOSC_CON0, DVFS0/1_WRTRN_PARA_CON0, DVFS0/1_LP5_MR_OP2, DVFS0/1_PHYUPD_PARA_CON0 | Alternate copies of frequency-dependent fields, used when dvfs_mode = 1 or 2 |
| Training results | CAL_RD_VWMC/L/R0 (0100..0120), CAL_WR_VWMC/L/R0 (0130..0150), RD_DESKEW_CENTER/LEFT_CSx_CON* , WR_DESKEWC/L_CSx_CON*, DM_DESKEW*, RD_DQS_VWML/VWMC_CSx_CON0, VWMC/VWML/VWMR_STAT*, DM_VWM*_STAT0 (S: 0x03FF03FF), WR_BYTEx_CYC_CSx_CODE (0DC0..0DCC), CAL_FAIL_STAT0/1 (00E8, 00EC), DQ_SEL_CTRL0..7 (09C4..09E0), READ_DQ_OFFSET_CTRL* | Per-bit read and write codes and windows, fail flags |
| SW restore | SW_RD_* (07C0..0870), SW_WR_* / SW_DM_* (0880..0930), SW_WR_BYTEx_CYC_CSx_CODE (0DD0..0DDC) | Values written back when CAL_CON3.rd_sw_mode / wr_sw_mode are set |
| Patterns | CAL_WR_PATTERN_CON0..19 (0098..00A8, 093C..0974), CAL_RD_PATTERN_CON0 (00AC) | Expected data for write and read training |
| PRBS | PRBS_CON0..13 (0684..06B8), PRBS_LEFT/RIGHT_MARGIN_* (0D00..0D8C) | PRBS training and margins |
| Monitor | MON_CON0 (0700; S: 0), MON_CON1..7 (0704..071C), WR_TRAIN_MON0 (0720), WR_CHECK_CON0..2, MON_RCNT0..3, DFI_RDDATA0..7 / DFI_RDDATA_DM (0E10..0E30), DTB (0A14), VERSION_INFO_STAT0 (03AC, 0x09080005) | DFI status, last read data, FSM states, debug bus |
| Test | PTC_CON0..22 (0C00..0C58; PTC_CON2 S: 0x00008080), TESTILP5_* (0B00..0B7C, 0x000199E0 each) | PHY test control and per-pad test inputs; all "for debug purpose" or undocumented |

Bit-level detail for the low-frequency fields not already tabled above:

GNR_CON0 (0x0000): ctrl_upd_time [31:30] reset 1 (00 always, 01 on ctrl_flock, 10 periodic, 11 never);
ctrl_upd_range [29:28]; ctrl_twpst [27]; ctrl_dfdqs [26]; ctrl_ddr_mode [25:24] (00 LPDDR4, 10 LPDDR5);
ctrl_fnc_fb [23:21]; dvfs_gate_upd_mode [20]; wdqs_oen_mode [19]; write_se_dqs [18]; write_se_ck [17];
ctrl_pd_width [16]; ctrl_twpre [15]; ctrl_otf_bl [14]; ctrl_bstlen [13:8]; ctrl_ckdis [7] deprecated;
ctrl_cmosrcv [6]; ctrl_rdlat_rank0 [5:0].

CAL_CON0 (0x0004): cs_default [31:30]; wr_per_rank_en [29]; rd_per_rank_en [28]; gate_rdchk_en [27] reset 1;
dvfs_wr_train_en [26]; avg_window_size [25:24]; freq_offset_en [23] reset 1; cal_vtc_en [22] reset 0;
ca_swap_mode_dis [21]; wck_vtc_en [20] reset 1 (text: needs cal_vtc_en = 1); rdtrn_dbi_cal_en [18];
wrtrn_dbi_cal_en [17]; wrlvl_resp [16] RO; LP5_16bank_mode [15]; ctrl_upd_interval [14:13];
lock_sample_condition [12:11]; wrtrn_dqs_edge_en [10:9]; wrlvl_start [8]; rdlvl_dqs_edge_en [7:6];
wr_cal_mode [5]; lock_average_en [4]; rd_cal_mode [3]; ca_cal_mode [2]; gate_cal_mode [1]; wrlvl_mode [0].
With wr_cal_mode = 0 and rd_cal_mode = 0 (reset) the slave delays come from the master DLL value / 4 rather
than from training, which is the state wanted for an untrained low-frequency read.

OFFSETD_CON0 (0x0050): resync_handshake_mode [29]; upd_mode [28] (1 = MC-initiated, PHY does not assert
dfi_phyupd_req; 0 = PHY-initiated); resync_done_flag_cs / ds1 / ds0 [27] / [26] / [25] RO; ctrl_resync [24];
ctrl_offsetd [9:0]. The ctrl_resync text adds that a command outside the JEDEC truth table can be decoded as a
read and corrupt the read FIFO and gate, and that ctrl_resync restores them.

MON_CON0 (0x0700): dvfs_modei [31:30]; dvfs_modei_prev [29:28]; debug_mode_en [27] RW;
dfi_init_start_status [26]; dfi_init_complete_status [25]; cs_phydvfs [24:22]; cs_phyupd [21:20];
write_drive_en [19] RW; ctrl_phy_cg_en_status [18]; dfi_dram_clk_disable_status [17] (TRM reset 1, silicon
0); ReadWriteAccess_mode [16]; mdll_monitor_en [15]; gate_debug_en [14:11]; rddata_en_phase_err_ds1 / ds0
[9] / [8] (1 = dfi_rddata_en phases p0..p3 not asserted together); read_dur_err [5:4]; write_dur_err [1:0].

SCHD_CON0 (0x0A20): schd_fsm_clear [7]; sw_cmd_start [6] reset 1; phy_mstr_cnt_en_APB [5];
dvfs_train_force [4]; periodic_train_force [3]; phy_mstr_bypass [2]; scheduler_cg_en_disable [1];
scheduler_sw_mode [0].

SCHD_TIME_CON0 (0x0A2C), reset 0x005A01D2: tMRW [23:18] = 0x16; tMRR [17:14] = 0x8; phy_t_rddata_en [10:6] =
7; WL [5:0] = 0x12. SCHD_TIME_CON1 (0x0A30): tNOP [31:28]; tWTR [27:22]; tRCD [21:14]; tRTP [13:8];
tCCD [7:0]. SCHD_TIME_CON2 (0x0A34): tDES [30:27]; tURTW [26:21]; tRP [20:13]; tMRD [12:6]. All "based on
memory clk".

CLKMODE_CON (0x0A94): ctrl_phy_dll_2x [4] (1 = DLL runs on WCK instead of WCK/2; mode 4 only, under
3200 Mbps); ctrl_phy_clk_2x [3]; ctrl_phy_mode [2:0] (1 = LP4 1:2:2, 2 = LP5 1:1:2, 3 = LP5 2:1:4,
4 = LP5 1:1:4).

DVFS selection: DVFS_CON.dvfs_mode (0x00B8 [31:30]) picks normal / DVFS0 / DVFS1 register sets after a
frequency change; DDR_GRF_CHx_PHY_CON0.dvfs_clk_mode [1:0] is described the same way but "for clock mode".
Whether both must be written is not stated. MON_CON0.dvfs_modei shows the active one. Reset = normal set, so
the non-DVFS registers are the ones that count at 24 MHz.

## 3. DDR_GRF fields that matter for init

Only CON0, 1, 2, 4, 6, 7, 8, 12..19 exist per channel (CHA at 0x000.., CHB at 0x100..); STATUS0, 16, 17, 19 at
0x200.. / 0x300..; PHY_CON0 at 0x530 (CHA) and 0x534 (CHB); PHY_STATUS0 at 0x538 / 0x53C.

| Register | Field | Use during init |
|---|---|---|
| CHx_CON0 (0x00) | ddrctl_axi_cg_en [12:8], ddrctl_slverr_enable [4] | Clock gating and APB error response; leave 0 |
| CHx_CON1 (0x04), reset 0x0600 | ddrctl_apb_pclk_cg_en [15], dfi_phyupd_type [14:13], ddrmon_pclk_cg_en [12], auto_sr_dly [11:8] = 6, dfi_scramble_cg_en [7], ddrctl_mem_cg_en [6], bsm_clk_cg_en [5], ddrctl_syscreq_cg_en [4], selfref_type2_en [3], ddrctl_core_cg_en [2], ddrctl_apb_cg_en [1] | All gating off at reset. dfi_phyupd_type tells the controller which tphyupd type the PHY requests |
| CHx_CON2 (0x08) | See step 28 | CS override, dfi_reset_n override, low-power request routing |
| CHx_CON4 (0x10) | awpoison, arpoison, awautopre, arautopre | Keep 0 |
| CHx_CON6 (0x18) | cmd_dly_eq0_en [15], wr_lat_delay [14:8], rd_lat_delay [6:0] | Stretch of dfi_lp_data_req around writes / reads; only relevant with DFI data low power |
| CHx_CON7 (0x1C); S: 0x8000 | scramble_lp5_8bank_mode [14], scramble_rdbi_en [13], scramble_wdbi_en [12], scramble_dq_bus_width [9:8], scramble_rank_num [7:6], scramble_ddr_bl [5:4], scramble_freq_ratio [3], scramble_ddr_type [2:0] (110 = LPDDR5) | Configuration of the DFI scramble block that sits between controller and PHY. Bit 15 is documented reserved but reads 1 on silicon |
| CHx_CON8 (0x20) | scramble_*_noff [15:13], [11:10] (0 = signal passes through 3 pipeline stages, 1 = none), scramble_wdbi_pattern_opt [9], scramble_ddr_2t_en [8] (keep 0), scramble_tphy_wrdata [6:4] (= DFITMG0.dfi_tphy_wrdata / 4 for WCK:CK 4:1), scramble_tphy_wrlat [1:0] (= dfi_tphy_wrlat[1:0] for LPDDR5 4:1) | The scramble block is "by default bypassed" (7.3.3) but the enable bit is not identified in the fields I read; the 3-stage pipeline remark suggests it can add latency to DFI sideband signals |
| CHx_CON12..19 | QoS, urgent and mask controls | Not needed for bring-up |
| CHx_PHY_CON0 (0x530 / 0x534), reset 0x0400 | ddrphy_pclk_cg_en [14]; ctrl_clkm_cg_en [13] (master DLL clock gate, ORed with MDLL_CON0.clkm_cg_en_sw); dfi_phymstr_type [12:11]; dfi_phymstr_state_sel [10] = 1; dfi_phymstr_cs_state [9:8]; dfi_init_start [7]; dfi_init_start_sel [6]; dfi_init_complete [5]; dfi_init_complete_sel [4]; ddrphy2xclkgate_enable [3]; i_g_drcg_en [2]; dvfs_clk_mode [1:0] | Root clock gate (steps 5, 9, 13, 34), init handshake overrides (steps 35, 38) |
| CHx_PHY_STATUS0 (0x538 / 0x53C) | st_dfi_init_complete [4], st_dfi_init_start [3], st_ddrphy2xclkgate_enout [2], st_dfi_phymstr_active [1], st_dfi_error [0] (read FIFO pointer error, DLL update colliding with wrdata or rddata) | Poll points |
| CHx_STATUS0 (0x200 / 0x300) | st_mrr_data0 [31:0] | "MRR data from DDRCTL" |
| CHx_STATUS16 (0x220 / 0x320) | bready_4..0 [30:26], rready_4..0 [25:21], scramble_shift_ready [20], st_stat_ddrc_reg_selfref_type [19:18], st_cactive_aclk [17:13], st_csysack_aclk [12:8], st_csysreq_aclk [7:3], st_cactive_ddrc [2], st_csysack_ddrc [1], st_csysreq_ddrc [0] | TRM reset 0x7FE01FFB, silicon 0x7FE01FFF (st_cactive_ddrc reads 1) |
| CHx_STATUS17 (0x224 / 0x324) | st_wr_credit_cnt [22:16], st_hpr_credit_cnt [14:8], st_lpr_credit_cnt [6:0] | TRM reset 0x00401F21, silicon read 0 at the time of the check |
| CHx_STATUS19 (0x22C / 0x32C) | st_derate_temp_limit_intr_fault [9:8] (01 no fault, 10 fault), st_hif_refresh_req_bank [5:0] | Silicon 0x100 = "no fault" |

Naming problems in the TRM:
- Steps 5, 9, 13, 34 refer to "DDR_GRF_CHA/CHB_PHY_CON0[3] and DDR_GRF_CHA/CHB_PHY_CON1[3]". There is no
  PHY_CON1. The two registers that exist are CHA_PHY_CON0 and CHB_PHY_CON0.
- Steps 35 and 38 call the same registers "GRF_CHA/CHB_DDRPHY_CON0 / CON1".
- The register names for 0x110 (CHB_CON4), 0x220 (CHA_STATUS16) and 0x544 (COMMON_CON1) follow a page break
  in the text of the TRM. When this note was written `tools/trm.py` showed the page header in their place;
  it reads them correctly now.

## 4. Drive strength, ODT, Vref

Wrong drive strength, termination or reference voltage settings can damage hardware. When this note was
written the rule was to leave everything in this section at its reset value. The values the trainer writes now
are the ones Rockchip's trainer uses on the 8 GB board (`BOARD_NO_ODT` and `BOARD_ODT` in `tools/gen_point.py`).
Reset values below are TRM values; they match silicon except where noted.

### Encodings stated by the TRM

- Driver strength, 3-bit `*_dds` (pull-down) and `*_pdds` (pull-up): 100 = 48 ohm, 101 = 40 ohm, 110 = 34
  ohm, 111 = 30 ohm; "one of these is recommended instead of 0"; other codes reserved. The ohm list is printed
  for the dds fields and for ZQ_CON0.zq_mode_pdds; the other pdds fields only say "pull-up strength".
- Termination, 3-bit `*_term`, one-hot: 100 = 60 ohm, 010 = 120 ohm, 001 = 240 ohm, "far end VSSQ
  termination".
- Vref, 6-bit code (VSEL5..VSEL0): no formula or percentage; the text refers to an "SSTL IO datasheet".
- `*_impp` / `*_impn` 3-bit "immediate control codes" for pull-up / pull-down: no encoding.

### Registers

| Register (offset) | Field, bits | Reset | Applies to |
|---|---|---|---|
| ZQ_CON0 (03C8) | zq_mode_pdds [30:28] | 7 (30 ohm) | ctrl slice pull-up |
| | zq_mode_dds [26:24] | 7 (30 ohm) | ctrl slice pull-down |
| | zq_mode_term [23:21] | 4 (60 ohm) | ctrl slice ODT value |
| | zq_mode_noterm [19] | 0 | 1 = termination disabled |
| | zq_mode_lp4 [31] | 1 | VSSQ-termination mode |
| | zq_force_impp [14:12], zq_force_impn [17:15] | 7, 0 | ctrl slice immediate codes |
| ZQ_CON1 (03CC) | zq_vref [21:16] | 0x14 | ctrl slice Vref |
| ZQ_CON3 (03D4) | zq_ck_dds [21:19], zq_ck_pdds [18:16] | 7, 7 | CK pad |
| | zq_ds1_dds [13:11], zq_ds1_pdds [10:8] | 7, 7 | data slice 1 |
| | zq_ds0_dds [5:3], zq_ds0_pdds [2:0] | 7, 7 | data slice 0 |
| ZQ_CON5 (03DC) | zq_reset_dds [26:24] | 7 | RESET pad pull-down |
| | zq_cke1_dds [21:19], zq_cke0_dds [18:16] | 7, 7 | CKE1 / CKE0 pads (these pads carry LPDDR5 CS1 / CS0 per Table 7-1) |
| | bits [5:0] | TRM: reserved 0. Silicon: 0x3F | Undocumented; plausibly the matching pull-up codes, but that is a guess |
| ZQ_CON6 (03E0) | zq_ds1_term [13:11], zq_ds0_term [5:3] | 4, 4 (60 ohm) | data slice ODT value |
| | zq_ds1_noterm [9], zq_ds0_noterm [1] | 0 | 1 = termination disabled |
| | zq_ds1_lp4 [8], zq_ds0_lp4 [0] | 1 | VSSQ-termination mode |
| | zq_ds1_rgddr3 [10], zq_ds0_rgddr3 [2] | 0 | |
| ZQ_CON9 (03EC) | zq_ds1_vref [13:8], zq_ds0_vref [5:0] | 0x14, 0x14 | data slice Vref |
| | zq_ds*_vref_fsbst [14] / [6] | 0 | Vref fast boost |
| | zq_ds*_vref_pd [15] / [7] | 0 | Vref power down |
| ZQ_CON12 (03F8) | zq_ds1_impn [13:11], zq_ds1_impp [10:8], zq_ds0_impn [5:3], zq_ds0_impp [2:0] | 0, 7, 0, 7 | data slice immediate codes |
| TESTIRCV_CON0 (0400) | zq_mode_testizq [20:18] = 2, ibias controls [17:8], dqs1/dqs0_testircv [7:4] / [3:0] | 0x00080000 | Calibration sequence option, bias current, DQS receiver test mode |
| CAL_CON2 (000C) | ctrl_rodt_disable [30] | 1 | 1 = read ODT never enabled; 0 = enabled for the read window |
| DVFS0/1_CON3 (00D4, 00D8) | ds1/ds0 vref [31:26] / [25:20] = 0; zq_mode_dds / pdds, zq_ds1/ds0 dds / pdds [17:0] = 7 each | 0x0003FFFF | DVFS copies. Note DVFS Vref copies reset to 0, not 0x14 |
| DVFS0/1_CON4 (00DC, 00E0) | zq_ds1_term [21:19], zq_ds0_term [18:16] | 4, 4 | DVFS copies |
| DVFS0/1_CON6 (0A00, 0A04) | zq_ck_dds [21:19], zq_ck_pdds [18:16] = 7; ibias and testircv copies | 0x003F0000 | DVFS copies |
| DVFS0/1_CON2 (00CC, 00D0) | rodt_disable [29] = 1, dfdqs [30] = 1, cmosrcv [31] = 0, pulld_dqs [25:24] = 0 | 0x60062001 | DVFS copies. Note pulld_dqs copy resets to 0 while LP_CON0.ctrl_pulld_dqs resets to 3 |
| PTC_CON0 (0C00) | ptc_ext_zq_mode_vref [29:24] = 0x26, dds / pdds = 7 | 0x26770000 | Test-mode copies, "for debug purpose" |
| CBT_CON0 (0600) | cbt_ca_vref [7:0] | 0x4D | Value sent to the DRAM for its CA Vref during CBT (an MR12-style code, not an SoC setting) |
| LP5_MR_OP0/1 | MR10, MR11, MR12, MR16, MR17, "MR18" shadows | 0 | Tell the PHY what the DRAM's ODT / Vref MRs hold during PHY-initiated training; they do not program the SoC pads |

### Must be written for function vs tuning

Must be written for function (not electrical tuning, but they change pad behaviour):

- ZQ_CON0.zq_clk_div_en and zq_manual_str for the calibration itself (step 33).
- CAL_CON2.ctrl_rodt_disable = 0 if a read path that relies on read ODT is chosen (auto DQS clean, or the
  "RCV ODT" of the SE-mode recipe). This switches on the already-selected 60 ohm termination during reads.
- GNR_CON0.ctrl_cmosrcv / ctrl_dfdqs if the single-ended or CMOS receiver is used at 24 MHz.
- TESTIRCV_CON0.dqs*_testircv = 3 only if auto DQS clean is used.

Tuning (left at reset in the TRM-only phase): every `*_dds`, `*_pdds`, `*_term`, `*_noterm`, `*_vref`, `*_impp`,
`*_impn`, `*_lp4`, ibias and duty field, and their DVFS copies. Steps 31 and 32 of the TRM flow fall in this
class: the TRM asks for "settings" but gives none, so the reset values are the only documented ones.

Unknown: whether the reset drive strength (30 ohm), termination (60 ohm) and Vref code 0x14 are suitable for
this board; the TRM gives no board-level guidance.

## 5. RESET_n and CKE-less power-up

- Pad: `LP4_RESET / LP4x_RESET / LP5_RESET` appears only in the channel 0 pad table (Table 7-1). Table 7-2
  (channel 1) has no reset pad. Whether one pad serves both channels or the entry is simply missing is not
  stated.
- LPDDR5 has no CKE. The pads named LP4_CKE0/1 are LP5_CSN0/1 (chip select for rank 0 / 1). The LP4_CSN0/1
  pads are unused for LPDDR5. Consequence (derived): fields named "cke" in the PHY (ZQ_CON5.zq_cke*_dds,
  CA_DESKEW_CON6.CKE*DeSkewCode, CBT_CON3.cbt_cke) act on the LPDDR5 CS pads, and it is unclear whether
  CA_DESKEW_CON5.CS*DeSkewCode or CON6.CKE*DeSkewCode delays LPDDR5 CS (7.6.5.1 uses CON5 for "CS").
- Who drives RESET_n: the PHY takes `dfi_reset_n`. DDR_GRF_CHx_CON2 [13] selects its source: 0 (reset) = the
  controller's dfi0_reset_n, 1 = DDR_GRF_CHx_CON2 [12]. With the override selected and bit 12 at its reset
  value 0, RESET_n would be driven low.
- Controller side: DDRCTL_INITTMG1.dram_rstn_x1024 [25:16] = number of 1024-clock units the SDRAM reset is
  asserted during the init sequence (reset 0; text says minimum 1 "for use with a Synopsys DDR PHY");
  DDRCTL_INITTMG0.pre_cke_x1024 [12:0] = wait after reset before driving CKE (CS for LPDDR5) high, reset 0x4E;
  post_cke_x1024 [25:16] = wait after that, reset 2; skip_dram_init [31:30]. No DDRCTL register text mentions
  dfi_reset_n directly, so the reset pulse is produced by the controller's init state machine using these
  timers.
- PHY side: CBT_CON3.cbt_reset [19] (reset 1) is the level on the reset output during command bus training,
  cbt_cke [23:22] (reset 3) the level on the CKE (LPDDR5 CS) outputs during CBT. DTB.DTB_select = 8 puts
  dfi_reset_n on the PHY debug bus.
- Power-down exit: step 28 pulses CS high on all four DFI phases and both ranks through DDR_GRF_CHx_CON2 [7:0],
  described as issuing "power down exit asynchronously".

Unspecified:
- The level of RESET_n between power-on and the start of the controller's init sequence (PHY in reset,
  controller in reset through steps 7 to 16).
- The exact relationship between dfi_init_complete_en = 1 (step 27), the controller's reset pulse, and the
  software CS pulse of step 28: whether the controller is waiting inside its init sequence while software
  toggles CS, and how software knows the reset phase has finished other than by waiting.
- tINIT timing targets in real time at 24 MHz (the timers count DRAM clocks).

## 6. ZQ calibration and DLL

### ZQ_CON0 (0x03C8), reset 0xFF807404

| Bits | Field | Reset | Meaning |
|---|---|---|---|
| 31 | zq_mode_lp4 | 1 | See section 4 |
| 30:28 | zq_mode_pdds | 7 | |
| 27 | zq_clk_en | 1 | ZQ IO clock enable; must be 1 before calibration |
| 26:24 | zq_mode_dds | 7 | |
| 23:21 | zq_mode_term | 4 | |
| 20 | zq_rgddr3 | 0 | |
| 19 | zq_mode_noterm | 0 | |
| 18 | zq_clk_div_en | 0 | Enables the divider for io_zq_clk (ratio from ZQ_CON2) |
| 17:15 | zq_force_impn | 0 | |
| 14:12 | zq_force_impp | 7 | |
| 11:4 | zq_udt_dly | 0x40 | ZQ IO clock enable duration for auto calibration |
| 3:2 | zq_manual_mode | 1 | 00 force calibration, 01 long calibration, 10 reserved for short, 11 reserved |
| 1 | zq_manual_str | 0 | Start manual calibration |

All IO-related fields of this register (lp4, pdds, dds, term, rgddr3, noterm, force_impn/impp, udt_dly) are
latched to the pads on a 0 to 1 transition of zq_manual_str, and also during a frequency change after
dfi_init_start falls.

ZQ_CON1 (0x03CC): zq_cal_fsm [31:28] RO; zq_vref [21:16]; zq_pmon [8:6] RO and zq_nmon [5:3] RO (codes found
for pull-up / pull-down); zq_mon [2] RO (1 = calibration failed); zq_pending [1] RO; zq_done [0] RO.

ZQ_CON2 (0x03D0): zq_upd_ack_cycle [21:16] = 0x1E (debug); ctrl_zq_clk_div [15:0] = 2, must be 1..7, set
before the first calibration and not changed afterwards. io_zq_clk = clk_dfi / ((ctrl_zq_clk_div + 1) * 2),
so clk_dfi / 6 at reset.

Periodic_ZQ_CON (0x0C70): periodic_zq_cnt_en [31], periodic_zq_time [30:0] in clk_osc periods.

Procedure (TRM step 33): zq_clk_div_en = 1, zq_manual_str = 1, wait zq_done = 1, zq_manual_str = 0,
zq_clk_div_en = 0. Derived values from reset: 0xFF847404, 0xFF847406, poll ZQ_CON1 bit 0, 0xFF847404,
0xFF807404. Check zq_mon afterwards.

Unspecified: the allowed io_zq_clk frequency range (at a 24 MHz-derived clk_dfi the ZQ clock is very slow),
expected calibration time and a timeout, what "force calibration" does with the impp/impn codes, whether the
result is applied automatically to all slices, and whether zq_done clears when zq_manual_str is cleared.

### DLL

MDLL_CON0 is tabled under step 24. MDLL_CON1 (0x00B4), TRM reset 0x00200100, silicon 0x00200000:

| Bits | Field | Meaning |
|---|---|---|
| 31:21 | ctrl_lock_value_init (RO, RW when bit 17 set) | Reference lock value captured at initial training, used for VT compensation |
| 20 | ctrl_clock | Coarse lock |
| 19 | ctrl_flock | Fine lock |
| 18 | ctrl_locked | Stable lock: set after ctrl_flock, cleared when ctrl_flock stays low for the ctrl_ref period |
| 17 | lock_value_init_override | 1 = ctrl_lock_value_init writable |
| 10:0 | ctrl_lock_value | [10:3] coarse cells, [2:0] fine; tFS = tCK / ctrl_lock_value |

Silicon shows ctrl_lock_value = 0 where the TRM says 0x100. MDLL_CON2 (0x0AFC) [10:0] SW_ctrl_lock_value_init
is the software value used with the override.

`ctrl_force` meaning: with ctrl_dll_on = 0 the PHY takes ctrl_force as the number of fine steps in one clock
period and derives its quarter-period shifts from it (270 degree write clock, 90 degree read DQS shift;
ctrl_force / 4 as read base code). It is a substitute lock value, not a delay in absolute time.

Lock status for step 37: poll MDLL_CON1.ctrl_locked. Related: ctrl_half for 266..533 MHz; LOCK_CHECK_CON
(0x0E08) lock_check_avg_en [0], lock_check_avg_n_sel [2:1], get_avg_lock_extend [5:4], lock_ratio_threshold
[10:6], lock_diff_threshold [22:12], lock_check_diff_en [24] for an averaged lock check that gates
dfi_init_complete; CAL_CON0.lock_average_en / avg_window_size / lock_sample_condition for lock averaging;
MON_CON0.mdll_monitor_en with LOCK_VAL0..2 for min / max / relock values; GNR_CON0.ctrl_upd_time and
ctrl_upd_range for when slave DLLs take a new value. Minimum DLL frequency: the only numbers are "under
100 MHz" in step 24 for forcing and 266 MHz as the bottom of the ctrl_half range.

DLL-off companions stated in field text: CAL_CON0.freq_offset_en = 0 (and DVFSx_CON0 [9] copies, reset 0).
CAL_CON0.wck_vtc_en resets to 1 while cal_vtc_en resets to 0, although the text says wck_vtc_en needs
cal_vtc_en; the TRM enables cal_vtc_en only after training.

## 7. MRR data path

### Controller-issued MRR (the intended route)

1. MRCTRL1.mr_data [15:8] = MR address. MRCTRL0: mr_type [0] = 1, mr_rank [5:4] (one rank at a time for a
   read; reset 3 = both), then set mr_wr [31] in a separate write.
2. MRSTAT.mr_wr_busy [0] goes low once the command has been issued; MRSTAT.mrr_done [16] goes high when the
   controller has received MRR data; clear with MRCTRL0.mrr_done_clr [24].
3. Data: DDRCTL_MRRDATA0 (0x10094, DQ[31:0]) and MRRDATA1 (0x10098, DQ[63:32]). The same data is exported to
   DDR_GRF_CHx_STATUS0.st_mrr_data0.

Derived: each channel is 16 bits wide, so only MRRDATA0[15:0] is meaningful per channel. With two x8 dies per
rank, each die answers on its own byte, so [7:0] and [15:8] carry the two dies' values (subject to board DQ
bit order).

Requirements on the controller side that the TRM leaves to a missing "PHY specification":
DFITMG0.dfi_t_rddata_en and dfi_t_ctrl_delay, DFITMG2.dfi_tphy_rdcslat, DFITMG4.dfi_twck_en_rd / dfi_twck_dis,
DFITMG5.dfi_twck_toggle / toggle_cs / toggle_post, DFIMISC.dfi_data_cs_polarity.

### What the PHY needs for a controller read, as far as the TRM shows

- LP_CON0.wck_enable = 1, ctrl_scheduler_en = 1 (step 39 items, needed early).
- RL in GNR_CON0.ctrl_rdlat_rank0 (and rank 1 if per_rank_rl_enable).
- WCK2CKSYNC_CON1 read fields for the low-frequency RL; WCK2CKSYNC_CON0.ctrl_WCK_MODE_APB = 0 with CAS_EN = 1
  (reset) so that WCK is driven on behalf of the controller.
- GATE_CON0.rank_en covering the rank being read.
- Gate without training: gate_cal_mode = 0 (reset), LP_CON0.ctrl_pulld_dqs = 3 (reset; "should be always set"
  when gate training is not used), gate position from ctrl_shiftc / ctrl_gateadj / ctrl_gateduradj /
  ctrl_shgate, or one of the two DQS-clean recipes of 7.6.5.2.
- Read path delays from the forced DLL value (rd_cal_mode = 0, reset), freq_offset_en = 0.
- Receiver on during the read: ds_io_pd = 1 keeps receivers on only inside the PHY's read window, so the
  window timing (ctrl_readadj / ctrl_readduradj, ctrl_pd_width) matters; ds_io_pd = 0 keeps them always on.
- ctrl_resync toggle after changing delay or latency fields (stated generally for DLL codes and FIFO
  pointers; not stated for latency fields).
- No DQ bit or byte mapping register exists in the PHY for normal reads. Only CA mapping (CASWIZZLE_CON) and a
  WCK-oscillator-specific swap (WCKOSC_CON1.wck_osc_dq_swizzle_APB) are documented. Board DQ swaps therefore
  show up as permuted bits in MRRDATA.
- Read training is not required by anything in the TRM for an MRR, but nothing says an untrained read works
  either.

### Where read data can be observed in the PHY

| Register | Content | Condition |
|---|---|---|
| MON_CON2 (0x0708), MON_CON3 (0x070C) | Last valid dfi_rddata_w0 / w1 of the previous read. Byte order is rearranged: status[31:16] = {w[31:24], w[15:8]}, status[15:0] = {w[23:16], w[7:0]} | MON_CON0.debug_mode_en [27] = 1 |
| MON_CON4 (0x0710) | Last dfi_rddata_dmi_w0 / w1 | debug_mode_en = 1 |
| MON_CON1 (0x0704) | dfi_rddata_en / dfi_wrdata_en duration counters per slice | debug_mode_en = 1 |
| MON_CON0 [9:8] | dfi_rddata_en phase error per slice | |
| DFI_RDDATA0..7 (0x0E10..0x0E2C), DFI_RDDATA_DM (0x0E30) | Eight read bursts, 16 bits per slice each, plus DM | Only when SCHD_CON0.scheduler_sw_mode = 1 |
| DQ_IO_RDATA0 (0x03A0) | Live, unlatched mirror of the DQ[15:0] pad inputs | Intended for CBT feedback; useful as a raw "is anything driving DQ" probe |
| GT_STATUS_CON0/1, GT_FSM_STATUS_CON1 | Gate/DQS relationship flags, command FIFO read/write fail flags for auto DQS clean | |
| DDR_GRF_CHx_PHY_STATUS0 [0] | st_dfi_error | |

### PHY-issued MRR (alternative that bypasses the controller's DFI read timing)

The PHY scheduler can issue commands by itself: SCHD_CON0.scheduler_sw_mode = 1; SCHD_CMD_CON2.MA_CODE_APB
[11:4] = MR address (OP_CODE_APB [29:12] for MRW data); SCHD_CMD_CON0.RANK_SEL_APB [25:22]; pulse
SCHD_DIRECT_CMD3.CMD_MRR_req_APB [11] (CMD_MRW_req_APB [12] for a write; CMD_CAS_LP5_req_APB in
SCHD_DIRECT_CMD4 [11] with WS_RD_APB in SCHD_CMD_CON0 [10] for the WCK sync CAS); read DFI_RDDATA0..7. Timing
comes from SCHD_TIME_CON0 (tMRR, phy_t_rddata_en, WL) and the RL field. The TRM uses this mechanism only
inside CBT (to write MR16 through MA_CODE = 0x10) and never documents an MRR sequence, the request-bit
protocol (pulse width, completion flag) or whether the controller must be idle or in a particular state while
the PHY drives the bus.

## 8. Open questions and contradictions

The list is as written on 2026-12-25. The study of Rockchip's trainer answered the questions the working init
depends on:

- 1, 2, 3: `blob/2-ctl-phy-config.md` section 3.3 (the controller's DFI timings) and section 4.3 (the PHY's
  read latency field and WCK2CK sync values).
- 4: `blob/2-ctl-phy-config.md` section 4.4 (the drive, termination and vref settings the trainer writes).
- 5: section 1 of this note, at Table 7-3 (which field selects the single-ended receiver);
  `blob/2-ctl-phy-config.md` section 4.3 for the gate fields.
- 6, first part: `blob-sequence.md`: the trainer does not read at 24 MHz at all. It writes the same forced
  lock value 0x2EF (`blob/2-ctl-phy-config.md` section 4.3).
- 8, 9: `blob/1-main-detect.md` section 7 (the chip select pulse, the waits, when `sw_init_int` is cleared)
  and `blob-sequence.md` (the mode registers).
- 7, 10, 11, 12, 13 were not followed up.

Required but not defined by the TRM:

1. The "PHY specification" values for the controller: dfi_t_rddata_en, dfi_tphy_wrlat, dfi_tphy_wrdata,
   dfi_t_ctrl_delay, dfi_tphy_rdcslat / wrcslat, dfi_twck_* as functions of RL / WL and the 1:1:4 ratio.
2. The unit and offset of ctrl_rdlat_rank0, and the supported RL range without cmdfifo_wl_ext.
3. The "LPDDR5 WCK2CK sync parameter reference guide" behind WCK2CKSYNC_CON1, and the units of wck_adj,
   rwck_adj and wck2ck_static.
4. Which IO settings step 23 means, and which Vref / ODT values steps 31-32 mean. Vref code to voltage
   mapping. Meaning of impp / impn codes.
5. The register fields behind "IO RCV SE mode" and "RCV ODT" for sub-3200 Mbps DQS cleaning, and gate settings
   (ctrl_shiftc, ctrl_gateadj, ctrl_gateduradj) for an untrained read.
6. Whether reads at 24 MHz with the DLL off are supported at all; the origin of ctrl_force = 0x2EF; the size of
   tFS and of the delay lines; whether ctrl_start should be 0 while the DLL is off; whether a ctrl_resync is
   needed after forcing.
7. What raises dfi_init_complete with the DLL off, and timeouts for it and for zq_done.
8. How DDR_GRF CON2 CS bits combine with controller CS; pulse width and timing for step 28; RESET_n state
   before the controller's init sequence; whether one RESET pad serves both channels.
9. Which MRW commands step 29 expects and when sw_init_int is to be cleared.
10. Whether the DFI scramble block adds latency while bypassed and where its enable bit is.
11. ZQ clock frequency limits at 24 MHz and the behaviour of "force" vs "long" calibration.
12. Undocumented bits that read 1 on silicon: GATE_CON0 [15:14] and [3:2]; ZQ_CON5 [5:0]; CBT_CON0 [17:13] and
    [9]; CBT_CMD [19]; CBT_CON5 [3] and [1]; DDR_GRF_CHx_CON7 [15]. Writes to these registers should preserve
    the bits read back.
13. Whether both DVFS_CON.dvfs_mode and DDR_GRF PHY_CON0.dvfs_clk_mode must be set, and the order.

Contradictions and errors found in the TRM text:

- PHY_CON1 / DDRPHY_CON1 registers are referenced but do not exist (section 3).
- 7.6.5 says to set DDRPHY_MDLL_CON1.clkm_cg_en_sw; the field is in MDLL_CON0 [23].
- 7.6.5.3 / 7.6.5.4 use DDRPHY_CAL_CON3.ctrl_link_ecc_mode, DDRPHY_ECC_DESKEWC_*, DDRPHY_SW_ECC_DESKEWC_*,
  DDRPHY_CAL_WR_PATTERN1..4_CON*, DDRPHY_DVFSx_TRAIN_CON0: none of these exist in the register chapter
  (CAL_CON3 bit 3 is "reserved"; patterns are CAL_WR_PATTERN_CON0..19).
- 7.6.5.1 writes the DRAM mode register by toggling "CMD_MWR_req" with MA_CODE / OP_CODE; the register
  chapter defines CMD_MWR_req_APB as masked write and CMD_MRW_req_APB as mode register write, so MRW is
  presumably meant. The same section refers to "MR13 OP[6]" for CBT mode and to "wck_out_enable = 0x1" for a
  2-bit per-slice field.
- 7.6.5.1 pattern generator writes DIRECT_CS_2 and DIRECT_CMD_2 into "DDRPHY_SCHD_DIRECT_CMD1"; they live in
  SCHD_DIRECT_CMD2. The right-edge variant omits the DIRECT_EN_APB pulse.
- LP5_MR_OP1 field "LP5_MR18_OP" lists its bits as "MR30 OP[..]".
- OP_CODE_RDC labels both PATA and INVB as "LP5: MR32", while 7.6.5.3 talks about MR31..MR34.
- CAL_CON1.rdlvl_periodic_incr_adj: reset 0x01, but the text calls 0x40 (T/32) the default.
- DVFSx_CON1.dvfsN_wck_phy_cg_en_ignore quotes bit numbers in its text that do not match the field position
  ([27]/[26] for a [29:28] field).
- Step 24 title promises an "update" that no sub-step performs; step 25 repeats ctrl_dll_on = 0.
- Reset-value disagreements with silicon are listed in `research/trm-reset-check-2026-12-25.txt`; the ones
  that affect this document are MDLL_CON1 (lock value 0, not 0x100), MON_CON0 (0, not 0x00020000), GATE_CON0,
  ZQ_CON5 and the CBT registers.

Caveats of the TRM text made with `pdftotext`: Table 7-3 (minimum RL for auto DQS clean) is printed rotated
and comes out one letter per line (its values are in section 1); the operator in CAL_CON2.ctrl_shgate "burst
length / 2 ? 1" is lost; IO_DUTY_CTRL0..3 reset values are missing from the summary table.

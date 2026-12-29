# DDRCTL register programming spec (RK3576, LPDDR5)

Written 2026-12-25, before Rockchip's trainer was studied; `SOURCES.md` says what was used later. The values the trainer programs now come from `tools/lp5model.py` and `tools/gen_point.py`, and the formulas behind them are in `blob/2-ctl-phy-config.md`; where they differ from a rule below, they are what was tested on hardware.

Source: RK3576 TRM Part 2 v1.2, chapter 7 only (7.1 overview, 7.4.2/7.4.3 DDRCTL registers, 7.6.1 and 7.6.3 application notes). Nothing else was used for this note. Wording is ours; formulas and field names are the TRM's.

Bases: DDRCTL0 = 0x28000000, DDRCTL1 = 0x29000000. Offsets below are relative to the base.

## Conventions

- **Mode** column: `S` = static (TRM: writable only while the controller is in reset; see SWCTLSTATIC for the unlock bit), `D` = dynamic (any time), `D-ref` = "Dynamic - Refresh Related" (takes effect via RFSHCTL0.refresh_update_level toggle), `QDn` = quasi-dynamic group n (see "Quasi-dynamic groups"). A field listed as `QD1,2,4` may be written under any one of those groups' conditions. All static and quasi-dynamic fields can be written freely while `core_ddrc_rstn` is asserted (7.6.3 step 15).
- **Unit** `tCK` = the TRM's "DRAM clock cycles". `DFI` = "DFI clock cycles". Other units are quoted as written.
- RU()/RD() = round up / round down, as the TRM writes them.
- "LP4-only" = the TRM describes the field only for LPDDR4, or says it is unused/don't-care for LPDDR5: leave at reset value.
- `BL/n`, `BL/n_min`, `BL/n_max` are JEDEC LPDDR5 effective-burst-length terms. The TRM uses them without defining them (see Open questions).
- "Volatile" attributes are omitted. Reset values of all 296 registers were already checked against silicon (research/trm-reset-check-2026-12-25.txt: 0 differences).
- "Note 1 from Notes on Timing Registers" is referenced by every `_x32`/`_x1024` field, but that note is NOT present in the TRM text. Fields carrying this reference are marked **[Note1]**.

## Per-frequency copies (verified from the register list)

Every `_FREQ0` register below has `_FREQ1/2/3` copies at offset + 0x100000 × n with identical reset values and identical field layouts, **except** four registers that exist only as FREQ0: `DFILPTMG0` (0x5A0), `DFILPTMG1` (0x5A4), `DFIUPDTMG0` (0x5A8), `DFIMSGTMG0` (0x5B0). (One cosmetic difference: DRAMSET1TMG8_FREQ0 bits 31:15 are printed "RW reserved", the FREQ1-3 copies print "RO reserved".) The active set is selected by MSTR2.target_frequency.

Per-port registers: PORT1..4 copies of PCFGR/PCFGW/PCTRL/PCFGQOS0/1/PCFGWQOS0/1 are at PORT0 offset + 0x1000 × n. PCCFG (0x20000) and PSTAT (0x20114) exist once.

---

## REGB_FREQ0: SDRAM timing

### DRAMSET1TMG0_FREQ0 — 0x0000 — reset 0x0F101B0F
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 31:24 | wr2pre | QD1,2,4 | tCK | `WL + BL/2 + tWR`, then "add one extra cycle for LPDDR4/5". The TRM gives only this generic formula (BL/2, not BL/n) — ambiguous for LPDDR5, see Open questions. |
| 23:16 | t_faw | QD2,4 | tCK | tFAW |
| 15:8 | t_ras_max | QD2,4 | 1024 tCK | `RoundDown(tRAS(max)/tCK/1024)` |
| 7:0 | t_ras_min | QD2,4 | tCK | tRAS(min) |

### DRAMSET1TMG1_FREQ0 — 0x0004 — reset 0x00080414
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 21:16 | t_xp | QD2,4 | tCK | `tXP + tCSH` |
| 15:8 | rd2pre | QD1,2,4 | tCK | BG mode: `BL/n_min + RU(tRBTP/tCK)`; 16B mode: `BL/n + RU(tRBTP/tCK)` |
| 7:0 | t_rc | QD2,4 | tCK | tRC |

### DRAMSET1TMG2_FREQ0 — 0x0008 — reset 0x0305060D
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 30:24 | write_latency | QD1,2,4 | tCK | `WL` (DFITMG0/1 must also be programmed) |
| 22:16 | read_latency | QD1,2,4 | tCK | `RL` (DFITMG0/1 must also be programmed) |
| 15:8 | rd2wr | QD1,2,4 | tCK | BG, DQ ODT off: `RL + BL/n_max + RU(tWCKDQO(max)/tCK) - WL`. BG, DQ ODT on: `RL + BL/n_max + RU(tWCKDQO(max)/tCK) + RD(tRPST/tCK) - ODTLon - RD(tODTon(min)/tCK) + 1`. 16B, ODT off: `RL + BL/n + RU(tWCKDQO(max)/tCK) - WL`. 16B, ODT on: `RL + BL/n + RU(tWCKDQO(max)/tCK) + RD(tRPST/tCK) - ODTLon - RD(tODTon(min)/tCK) + 1`. May need increasing after PHY training ("refer to PHY documentation"). |
| 7:0 | wr2rd | QD1,2,4 | tCK | BG: `WL + BL/n_max + RU(tWTR_L/tCK)`; 16B: `WL + BL/n + RU(tWTR/tCK)`. The "+1"/"extra cycle" is stated for LPDDR4 only. May need increasing after PHY training. |

### DRAMSET1TMG3_FREQ0 — 0x000C — reset 0x00040404
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 22:16 | t_mr | QD2,4 | tCK | larger of `tMRR, tMRW, tMRWPD, tMRD` |
| 15:8 | rd2mr | QD2,4 | tCK | `RL + RU(tWCKDQO(max)/tCK) + BL/n_max + MAX[RU(7.5ns/tCK),4nCK] + nRBTP` |
| 7:0 | wr2mr | QD2,4 | tCK | `WL + BL/n_max + MAX[RU(7.5ns/tCK),4nCK] + nWR` |

### DRAMSET1TMG4_FREQ0 — 0x0010 — reset 0x05040405
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 31:24 | t_rcd | QD1,2,4 | tCK | `tRCD - tAL` (no rounding rule given; AL does not exist in LPDDR5) |
| 21:16 | t_ccd | QD2,4 | tCK | `BL/n` |
| 13:8 | t_rrd | QD2,4 | tCK | BG: `RU(tRRD_L/tCK)`; 16B: `RU(tRRD/tCK)` |
| 6:0 | t_rp | QD2,4 | tCK | `RoundUp(tRP/tCK)` (single-bank precharge; tRPpb vs tRPab not distinguished) |

### DRAMSET1TMG5_FREQ0 — 0x0014 — reset 0x05050403
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 29:24 | t_cksrx | QD2,4 | tCK | `tCKCSH` (clock stable before SRX) |
| 22:16 | t_cksre | QD2,4 | tCK | `tCSLCK` (clock kept after SRE/PDE) |
| 14:8 | t_ckesr | QD2,4 | tCK | `tSR` |
| 5:0 | t_cke | QD2,4 | tCK | `tCSPD` (PDE to PDX) |

### DRAMSET1TMG6_FREQ0 — 0x0018 — reset 0x00000005
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 5:0 | t_ckcsx | QD2,4 | tCK | `tXP + 2` |

### DRAMSET1TMG7_FREQ0 — 0x001C — reset 0x00000000
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 3:0 | t_csh | QD2,4 | tCK | `tCSH` (CS high pulse width at PDX). Reset is 0: must be programmed. |

### DRAMSET1TMG8_FREQ0 — 0x0020 — reset 0x00004405
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 14:8 | t_xs_dll_x32 | not stated | — | Not used for LPDDR4/5: leave at reset |
| 6:0 | t_xs_x32 | not stated | — | Not used for LPDDR4/5: leave at reset |

### DRAMSET1TMG9_FREQ0 — 0x0024 — reset 0x0004040D
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 20:16 | t_ccd_s | QD2,4 | tCK | tCCD_S (different bank group). TRM adds: for bank switching (bank a to bank b) the minimum is "this value + 1" — reads as controller behaviour, not a programming adjustment; unclear. |
| 13:8 | t_rrd_s | QD2,4 | tCK | tRRD_S (different bank group) |
| 7:0 | wr2rd_s | QD1,2,4 | tCK | `WL + BL/n_min + RU(tWTR_S/tCK)` |

### DRAMSET1TMG12_FREQ0 — 0x0030 — reset 0x00020000
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 19:16 | t_cmdcke | QD2,4 | tCK | `Max(tESPD, tCMDPD)` |

### DRAMSET1TMG13_FREQ0 — 0x0034 — reset 0x1C200004
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 30:24 | odtloff | QD2,4 | tCK | LP4-only: leave at reset (0x1C) |
| 22:16 | t_ccd_mw | QD2,4 | tCK | BG: `4*BL/n_max`; 16B: `4*BL/n` |
| 3:0 | t_ppd | QD2,4 | tCK | tPPD |

### DRAMSET1TMG14_FREQ0 — 0x0038 — reset 0x000800A0
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 24:16 | t_osco | QD2,4 | tCK | "LPDDR5A: tOSCODQI = tOSCODQO = max(40ns, 8nCK)" |
| 11:0 | t_xsr | QD2,4 | tCK | tXSR. 0xFFF is illegal. |

### DRAMSET1TMG23_FREQ0 — 0x005C — reset 0x00000000
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 23:16 | t_xsr_dsm_x1024 | D-ref | 1024 tCK | Delay from Deep Sleep Mode exit to SRX **[Note1]**. No JEDEC name given. |
| 11:0 | t_pdn | D-ref | tCK | Minimum interval between DSM entry and exit. No JEDEC name given. |

### DRAMSET1TMG24_FREQ0 — 0x0060 — reset 0x000F0F0F
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 25:24 | bank_org | QD1,2,4 | enum | 0 = "4 Banks / 4 Bank groups" (BG mode), 1 = 8 Banks, 2 = 16 Banks, 3 = reserved. Must match the DRAM's bank organisation MR setting (TRM does not name the MR). |
| 23:16 | rd2wr_s | QD1,2,4 | tCK | DQ ODT off: `RL + BL/n_min + RU(tWCKDQO(max)/tCK) - WL`; DQ ODT on: `RL + BL/n_min + RU(tWCKDQO(max)/tCK) + RD(tRPST/tCK) - ODTLon - RD(tODTon(min)/tCK)` (note: no "+1" here, unlike rd2wr) |
| 15:8 | max_rd_sync | QD1,2,4 | tCK | `RL + BL/n_max + RU(tRPST/tCK)` (read to WCK2CK sync off) |
| 7:0 | max_wr_sync | QD1,2,4 | tCK | `WL + BL/n_max` (write to WCK2CK sync off) |

### DRAMSET1TMG25_FREQ0 — 0x0064 — reset 0x00000000
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 18:16 | lpddr4_diff_bank_rwa2pre | QD1,2,4 | — | Don't care for LPDDR5: leave 0 |
| 15:8 | wra2pre | QD1,2,4 | tCK | `WL + BL/n_min + nWR + 1`. Reset is 0: must be programmed. |
| 7:0 | rda2pre | QD1,2,4 | tCK | `BL/n_min + nRBTP`. Reset is 0: must be programmed. |

### DRAMSET1TMG30_FREQ0 — 0x0078 — reset 0x00000000
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 23:16 | mrr2mrw | QD2,4 | tCK | "MRR to MRW delay" — no formula given |
| 15:8 | mrr2wr | QD2,4 | tCK | "MRR to WR delay" — no formula given |
| 7:0 | mrr2rd | QD2,4 | tCK | "MRR to RD delay" — no formula given |

## REGB_FREQ0: init mode-register values

All four INITMR registers are described **only for LPDDR4**. The TRM says nothing about what they hold for LPDDR5 (see Open questions).

### INITMR0_FREQ0 — 0x0500 — reset 0x00000510
| Bits | Field | Mode | TRM description |
|---|---|---|---|
| 31:16 | mr | QD1,4 | LPDDR4: value written to MR1 |
| 15:0 | emr | QD4 | LPDDR4: value written to MR2 |

### INITMR1_FREQ0 — 0x0504 — reset 0x00000000
| Bits | Field | Mode | TRM description |
|---|---|---|---|
| 31:16 | emr2 | QD4 | LPDDR4: value written to MR3 |
| 15:0 | emr3 | QD2,4 | LPDDR4: value written to MR13 |

### INITMR2_FREQ0 — 0x0508 — reset 0x00000000
| Bits | Field | Mode | TRM description |
|---|---|---|---|
| 31:16 | mr4 | QD2,4 | LPDDR4: MR11 value (not for init; used by HWFFC) |
| 15:0 | mr5 | QD1,4 | LPDDR4: MR12 value (not for init; used by HWFFC) |

### INITMR3_FREQ0 — 0x050C — reset 0x00000000
| Bits | Field | Mode | TRM description |
|---|---|---|---|
| 31:16 | mr22 | QD4 | LPDDR4: MR22 value (not for init; used by HWFFC) |
| 15:0 | mr6 | QD4 | LPDDR4: MR14 value (not for init; used by HWFFC) |

## REGB_FREQ0: DFI timing

### DFITMG0_FREQ0 — 0x0580 — reset 0x07020002
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 28:24 | dfi_t_ctrl_delay | QD4 | DFI | DFI tctrl_delay; round up if DRAM clock and memory clock are not phase aligned. Value from PHY. |
| 22:16 | dfi_t_rddata_en | QD1,4 | "DRAM data clock cycles" | DFI trddata_en; "refer to PHY specification" |
| 13:8 | dfi_tphy_wrdata | QD4 | "DRAM data clock cycles" | DFI tphy_wrdata; from PHY; max supported value 8 |
| 5:0 | dfi_tphy_wrlat | QD2,4 | "DRAM data clock cycles" | DFI tphy_wrlat; from PHY. (">60 unsupported" stated for LPDDR4.) |

"DRAM data clock" is not defined anywhere in the TRM (CK? WCK?) — see Open questions.

### DFITMG1_FREQ0 — 0x0584 — reset 0x00000404
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 20:16 | dfi_t_wrdata_delay | QD4 | DFI | For LPDDR5 use `twck_delay + BL/n_max - BL/n_min` instead of twrdata_delay (twck_delay is PHY-defined: dfi_wck_en de-assert to WCK completion on the DRAM bus). Then: frequency_ratio = 0 (1:2): divide by 2 and round up; frequency_ratio = 1 (1:4): divide by 4 and round up. |
| 12:8 | dfi_t_dram_clk_disable | QD4 | DFI | DFI tdram_clk_disable; round up if not phase aligned |
| 4:0 | dfi_t_dram_clk_enable | QD4 | DFI | DFI tdram_clk_enable; round up if not phase aligned |

### DFITMG2_FREQ0 — 0x0588 — reset 0x00000202
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 21:16 | dfi_twck_delay | QD2,4 | "DFI PHY clock cycles" | dfi_wck_en de-assert to WCK completion on DRAM bus; from PHY |
| 14:8 | dfi_tphy_rdcslat | QD2,4 | text says "DFI PHY clock cycles", Unit line says "DRAM data clock cycles" (inconsistent) | DFI tphy_rdcslat; from PHY |
| 5:0 | dfi_tphy_wrcslat | QD2,4 | same inconsistency | DFI tphy_wrcslat; from PHY |

### DFITMG4_FREQ0 — 0x0590 — reset 0x00000000
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 31:24 | dfi_twck_en_rd | QD1,4 | WCK cycles | CAS-WS_RD command to dfi_wck_en = ENABLED |
| 23:16 | dfi_twck_en_wr | QD1,4 | WCK cycles | CAS-WS_WR command to dfi_wck_en = ENABLED |
| 15:8 | dfi_twck_en_fs | QD1,4 | WCK cycles | CAS-WS_FS command to dfi_wck_en = ENABLED |
| 7:0 | dfi_twck_dis | QD1,4 | WCK cycles | Last command opportunity to de-assertion of dfi_wck_en and dfi_wck_toggle_en (no command being sent) |

### DFITMG5_FREQ0 — 0x0594 — reset 0x00000000
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 31:24 | dfi_twck_fast_toggle | QD1,4 | WCK cycles | dfi_wck TOGGLE to FAST_TOGGLE; only when WCK goes slow→fast toggle, otherwise must be 0 |
| 23:16 | dfi_twck_toggle | QD1,4 | WCK cycles | dfi_wck_en assertion to dfi_wck_toggle_en assertion |
| 15:8 | dfi_twck_toggle_cs | QD1,4 | WCK cycles | read/write command to dfi_wck_cs stable |
| 7:0 | dfi_twck_toggle_post | QD1,4 | WCK cycles | time after burst completion that WCK must stay in current toggle state |

No formulas are given for DFITMG4/5 (they are DFI 5.0 tWCK* parameters = functions of JEDEC tWCKENL_*/tWCKPRE_* and the PHY). All reset to 0.

### DFILPTMG0_FREQ0 — 0x05A0 — reset 0x00000000 (FREQ0 only)
| Bits | Field | Mode | Encoding |
|---|---|---|---|
| 20:16 | dfi_lp_wakeup_dsm | S | tlp_wakeup driven when DSM entered. 0x0 = 1 cycle, 0x1 = 2, ... value n = 2^n DFI cycles up to 0x12 = 262144; 0x13 = unlimited |
| 12:8 | dfi_lp_wakeup_sr | S | same encoding, for self refresh |
| 4:0 | dfi_lp_wakeup_pd | S | same encoding, for power down |

### DFILPTMG1_FREQ0 — 0x05A4 — reset 0x00000700 (FREQ0 only)
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 12:8 | dfi_tlp_resp | S | DFI | DFI tlp_resp, shared by PD/SR/DSM; "refer to PHY databook" |
| 4:0 | dfi_lp_wakeup_data | S | enum | same 2^n encoding; wakeup for data-bus-idle low power |

### DFIUPDTMG0_FREQ0 — 0x05A8 — reset 0x00400003 (FREQ0 only)
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 25:16 | dfi_t_ctrlup_max | S | DFI | max dfi_ctrlupd_req assertion; minimum legal value 0x40 |
| 9:0 | dfi_t_ctrlup_min | S | DFI | min dfi_ctrlupd_req assertion; if PHY does not answer, req is dropped after min + 2 cycles; minimum legal value 0x1 |

### DFIUPDTMG1_FREQ0 — 0x05AC — reset 0x00010001
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 23:16 | dfi_t_ctrlupd_interval_min_x1024 | S | 1024 DFI | min time between controller-initiated updates; min value 1 **[Note1]** |
| 7:0 | dfi_t_ctrlupd_interval_max_x1024 | S | 1024 DFI | max time between updates; min value 1; must be **greater than** interval_min (reset values 1/1 violate this if auto ctrlupd is left enabled) **[Note1]** |

### DFIMSGTMG0_FREQ0 — 0x05B0 — reset 0x00000004 (FREQ0 only)
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 7:0 | dfi_t_ctrlmsg_resp | S | DFI | max dfi_ctrlmsg_req→ack time; depends on frequency ratio; "refer to PHY databook" |

## REGB_FREQ0: refresh, ZQ, DQS oscillator, derating

### RFSHSET1TMG0_FREQ0 — 0x0600 — reset 0x02100062
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 31 | t_refi_x1_sel | D-ref | — | 0: t_refi_x1_x32 and refresh_to_x1_x32 are in ×32 units; 1: ×1 units. Honoured only when RFSHMOD0.per_bank_refresh = 1; otherwise ×32 is always used. |
| 27:24 | refresh_margin | D-ref | 32 tCK | keep default 0x2; must be < internal t_refi/32 (internal t_refi may be divided by 4 when derating/TCR is on) |
| 21:16 | refresh_to_x1_x32 | D-ref | tCK or 32 tCK (per x1_sel) | idle time before speculative refresh; also used for REFpb bank prioritisation; "program to a tREFI-based value" — no formula; performance only **[Note1]** |
| 11:0 | t_refi_x1_x32 | D-ref | tCK or 32 tCK (per x1_sel) | `RoundDown(tREFI/tCK)`; if x1_sel = 0 divide by 32 and round down. Use tREFIab for all-bank, tREFIpb for per-bank. Constraints: > 0x1; ≤ 0xFFE; internal t_refi (×32 if x1_sel = 0) > t_rfc_min **[Note1]** |

### RFSHSET1TMG1_FREQ0 — 0x0604 — reset 0x0000008C
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 11:0 | t_rfc_min | D-ref | tCK | `RoundUp(tRFCmin/tCK)`; tRFCab for all-bank refresh, tRFCpb for per-bank |

### RFSHSET1TMG2_FREQ0 — 0x0608 — reset 0x8C8C0000
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 31:24 | t_pbr2act | D-ref | not stated (presumably tCK) | LPDDR5: `tpbr2act` (REFpb to ACT on another bank) |
| 23:16 | t_pbr2pbr | D-ref | tCK | `RoundUp(tpbR2pbR/tCK)`. Text labels it LPDDR4 and "valid only in LPDDR4 per-bank refresh mode"; whether LPDDR5 per-bank refresh uses it is not stated. |

### RFSHSET1TMG4_FREQ0 — 0x0610 — reset 0x00000000
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 27:16 | refresh_timer1_start_value_x32 | D-ref | 32 tCK | rank 1 refresh timer start (stagger ranks); performance only **[Note1]** |
| 11:0 | refresh_timer0_start_value_x32 | D-ref | 32 tCK | rank 0 refresh timer start; performance only **[Note1]** |

### ZQSET1TMG0_FREQ0 — 0x0800 — reset 0x00400200
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 25:16 | t_zq_short_nop | S | tCK | `tZQLAT` (NOP time after MPC ZQ Latch) |
| 13:0 | t_zq_long_nop | S | tCK | LPDDR5: `tZQCAL + 10 cycles` (NOP time after MPC ZQ Start) |

### ZQSET1TMG1_FREQ0 — 0x0804 — reset 0x02000100
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 29:20 | t_zq_reset_nop | S | tCK | `tZQReset` |
| 19:0 | t_zq_short_interval_x1024 | S | 1024 tCK | average interval between automatic ZQ calibrations; text says "to LPDDR4 devices"; meaningless when ZQCTL0.dis_auto_zq = 1 **[Note1]** |

### DQSOSCCTL0_FREQ0 — 0x0A80 — reset 0x00000070
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 15:4 | dqsosc_interval | D | per bit 2 | time between two DQS/WCK oscillator sequences; min 1; change only while dqsosc_enable = 0 |
| 2 | dqsosc_interval_unit | D | — | 1: ×2K DFI clock cycles; 0: ×32K DFI clock cycles; change only while dqsosc_enable = 0 |
| 0 | dqsosc_enable | D | — | 1 enables the DQS/WCK oscillator sequence. Leave 0 for bring-up. |

### DERATEINT_FREQ0 — 0x0B00 — reset 0x00800000
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 31:0 | mr4_read_interval | S | tCK | interval between MR4 reads for derating; must not be 0 |

### DERATEVAL0_FREQ0 — 0x0B04 — reset 0x050F0504
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 31:24 | derated_t_rcd | QD2,4 | tCK | RU of `tRCD + TBD ns` (TRM literally says TBD for LPDDR5) |
| 23:16 | derated_t_ras_min | QD2,4 | tCK | RU of `tRAS + TBD ns` |
| 14:8 | derated_t_rp | QD2,4 | tCK | RU of `tRP + TBD ns` |
| 5:0 | derated_t_rrd | QD2,4 | tCK | RU of `tRRD + TBD ns` |

### DERATEVAL1_FREQ0 — 0x0B08 — reset 0x00000014
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 7:0 | derated_t_rc | QD2,4 | tCK | RU of `tRC + TBD ns` |

Only used when DERATECTL0.derate_enable = 1.

## REGB_FREQ0: low power, scheduler, ratio, rank timing

### HWLPTMG0_FREQ0 — 0x0B80 — reset 0x00000000
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 27:16 | hw_lp_idle_x32 | S | 32 tCK | idle time before cactive_ddrc goes low; 0 disables. Illegal: 1 in "1:2 mode"; 1, 2, 3 in "1:4 mode". Performance only **[Note1]** |

### SCHEDTMG0_FREQ0 — 0x0C00 — reset 0x00000000
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 14:8 | rdwr_idle_gap | S | tCK | idle cycles of preferred store before switching to the other; 0 legal; performance only |
| 7:0 | pageclose_timer | S | tCK | with SCHED0.pageclose = 1: 0 = auto-precharge on last page-hit command; > 0 = per-bank timer, explicit precharge on expiry |

### PERFHPR1_FREQ0 — 0x0C80 — reset 0x0F000001
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 31:24 | hpr_xact_run_length | QD3 | transactions | performance only |
| 15:0 | hpr_max_starve | QD3 | tCK | min functional 1; 0 disables starvation (not for normal operation) |

### PERFLPR1_FREQ0 — 0x0C84 — reset 0x0F00007F
| 31:24 lpr_xact_run_length (QD3, transactions) | 15:0 lpr_max_starve (QD3, tCK; min 1, 0 disables) |
|---|---|

### PERFWR1_FREQ0 — 0x0C88 — reset 0x0F00007F
| 31:24 w_xact_run_length (QD3, transactions) | 15:0 w_max_starve (QD3, tCK; min 1, 0 disables; recommended > 0 when SCHED0.opt_wrcam_fill_level = 1) |
|---|---|

### TMGCFG_FREQ0 — 0x0D00 — reset 0x00000000
| Bits | Field | Mode | Rule |
|---|---|---|---|
| 9:8 | dfi_freq_fsp | D | driven straight onto the dfi_freq_fsp pin |
| 0 | frequency_ratio | QD2 | LPDDR5: 0 = 1:1:2 mode, 1 = 1:1:4 mode. (LPDDR4: 0 = 1:2, 1 = 1:4.) |

### RANKTMG0_FREQ0 — 0x0D04 — reset 0x00000606
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 15:8 | diff_rank_wr_gap | QD2 | tCK | "JEDEC formula + tphy_wckcsgap + board delay" (the JEDEC formula is not spelled out; tphy_wckcsgap from PHY databook). General rule: larger of PHY requirement (tphy_wrcsgap) and ODT requirement; may need increasing after training. |
| 7:0 | diff_rank_rd_gap | QD2 | tCK | "JEDEC formula + tphy_wckcsgap + board delay"; larger of PHY requirement (tphy_rdcsgap) and ODT requirement; may need increasing after training |

### RANKTMG1_FREQ0 — 0x0D08 — reset 0x00000F0F
| Bits | Field | Mode | Unit | LPDDR5 rule |
|---|---|---|---|---|
| 15:8 | rd2wr_dr | QD1,2,4 | tCK | read→write, different rank: "JEDEC formula + tphy_wckcsgap + board delay"; must be ≥ DRAMSET1TMG2.rd2wr |
| 7:0 | wr2rd_dr | QD1,2,4 | tCK | write→read, different rank: "JEDEC formula + tphy_wckcsgap + board delay" |

### PWRTMG_FREQ0 — 0x0D0C — reset 0x00400010
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 25:16 | selfref_to_x32 | QD4 | 32 tCK | idle time before automatic self refresh (needs PWRCTL.selfref_en) **[Note1]** |
| 6:0 | powerdown_to_x32 | QD4 | 32 tCK | idle time before automatic power-down (needs PWRCTL.powerdown_en) **[Note1]** |

---

## REGB_DDRC_CH0 (0x10000 block): global control

### MSTR0 — 0x10000 — reset 0x03040000
| Bits | Field | Mode | Rule |
|---|---|---|---|
| 25:24 | active_ranks | S | 0b01 = one rank, 0b11 = two ranks; others reserved |
| 20:16 | burst_rdwr | S | 0b00100 = BL8, 0b01000 = BL16. LPDDR4/5 must use BL16 = **0x08** (TRM prints "0x01000", meaning 5'b01000). Reset is BL8 → must be changed. |
| 13:12 | data_bus_width | S | 0 = full DQ width, 1 = half, 2 = quarter (quarter needs a build option). See Open questions for what "full" is on this SoC. |
| 3 | lpddr5 | S | 1 = LPDDR5 |
| 1 | lpddr4 | S | 1 = LPDDR4 (0 for LPDDR5) |

### MSTR2 — 0x10008 — reset 0x00000000
| 1:0 | target_frequency | QD2 | selects active register set: 0 = FREQ0 … 3 = FREQ3 |
|---|---|---|---|

### MSTR4 — 0x10010 — reset 0x00000000
| 0 | wck_on | QD2 | 1 = WCK always-on mode (multi-rank: controller issues CAS-WS_FS to all ranks together). Must agree with DRAM MR18 OP[4] and the PHY WCK_MODE_APB/CAS_EN_APB settings (7.6.3 step 42, 7.6.5). |
|---|---|---|---|

### STAT — 0x10014 — read-only
| Bits | Field | Values |
|---|---|---|
| 16 | selfref_cam_not_empty | 1 = SR entered with CAMs not drained |
| 14:12 | selfref_state | 0 = not in SR, 1 = Self refresh 1, 2 = Self refresh power down, 3 = Self refresh 2, 4 = Deep Sleep Mode |
| 5:4 | selfref_type | 0 = not in SR-PD; 3 = SR-PD caused by automatic self refresh only; 2 = SR-PD not solely automatic (HW LP interface and/or PWRCTL.selfref_sw); 1 = self refresh caused by PHY master request |
| 2:0 | operating_mode | 0 = Init, 1 = Normal, 2 = Power-down, 3 = Self refresh / Self refresh power-down |

### MRCTRL0 — 0x10080 — reset 0x00000030
| Bits | Field | Mode | Rule |
|---|---|---|---|
| 31 | mr_wr | D | write 1 to trigger the MRW/MRR; self-clears when done. Must be set in a **separate** write after the other fields. Not recommended in Init / DPD / MPSM operating modes. |
| 24 | mrr_done_clr | D | write 1 to clear MRSTAT.mrr_done |
| 15:12 | mr_addr | D | don't care for LPDDR4/5 (address goes in MRCTRL1) |
| 5:4 | mr_rank | D | one bit per rank; 0b01 = rank 0, 0b10 = rank 1, 0b11 = both (reset) |
| 3 | sw_init_int | D | 1 = software MR access allowed before the automatic SDRAM init routine; must be cleared to 0 afterwards or the init routine will not (re)start |
| 0 | mr_type | D | 0 = write, 1 = read |

### MRCTRL1 — 0x10084 — reset 0x00000000
| 17:0 | mr_data | D | LPDDR4/5: bits [15:8] = MR address, bits [7:0] = MR data for write (don't care for read). Field is printed 18 bits wide; only 16 are used. |
|---|---|---|---|

### MRSTAT — 0x10090 — read-only
| 16 | mrr_done | set when MRR data triggered by mr_wr has been received; cleared by MRCTRL0.mrr_done_clr |
|---|---|---|
| 0 | mr_wr_busy | 1 from the clock after the request is accepted until the command is issued to the SDRAM; start a new MR op only when 0 |

### MRRDATA0 — 0x10094 / MRRDATA1 — 0x10098 — read-only
MRRDATA0.mrr_data_lwr = MRR data on DQ[31:0]; MRRDATA1.mrr_data_upr = DQ[63:32]. Updated when a software-triggered MRR completes.

### DERATECTL0 — 0x10100 — reset 0x00000018
| Bits | Field | Mode | Rule |
|---|---|---|---|
| 4 | dis_trefi_x0125 | S | 1 = treat 0.125× tREFI as 0.25×. Must be 1 if per_bank_refresh = 1 and derate_enable = 1. Reset 1. |
| 3 | dis_trefi_x6x8 | D-ref | 1 = treat 6×/8× tREFI as 4×. **Must be 1 for LPDDR5.** Reset 1. |
| 2 | derate_mr4_pause_fc | D | 1 pauses automatic MR4 reads |
| 1 | lpddr4_refresh_mode | S | LP4-only; keep 0 (1 is unsupported) |
| 0 | derate_enable | D | 1 = derate timings from MR4; once set must stay set |

### DERATECTL1 — 0x10104 / DERATECTL2 — 0x10108 — reset 0
| 3:0 | active_derate_byte_rank0 (CTL1) / _rank1 (CTL2) | S | bit n = DQ[8n+7:8n] carries valid MRR data for derating; all-zero illegal when derate_enable = 1. Valid width = MEMC_DRAM_DATA_WIDTH/8 (value not given). |
|---|---|---|---|

### DERATECTL5 — 0x10114 — reset 0x00000001
| 2 derate_temp_limit_intr_force (D, self-clearing) | 1 derate_temp_limit_intr_clr (D, self-clearing) | 0 derate_temp_limit_intr_en (D, reset 1) |
|---|---|---|

### DERATECTL6 — 0x10118 — reset 0x00000000
| 0 | derate_mr4_tuf_dis | QD2,4 | 1 = ignore MR4 TUF flag (MR4[7]); TRM recommends 1 |
|---|---|---|---|

### DERATESTAT0 — 0x1011C (RO), DERATEDBGCTL — 0x10124, DERATEDBGSTAT — 0x10128 (RO)
DERATESTAT0[0] derate_temp_limit_intr: LPDDR5 sets it when MR4[4:0] is 0b00000, 0b11111 or invalid. (TRM says it is cleared via "DERATECTL1.derate_temp_limit_intr_clr"; the bit is actually in DERATECTL5.) DERATEDBGCTL: [5:4] dbg_mr4_rank_sel (S), [2:0] dbg_mr4_grp_sel (S). DERATEDBGSTAT: four bytes of the last automatic MR4 read (only updated when derating is enabled).

### PWRCTL — 0x10180 — reset 0x00000000
| Bits | Field | Mode | Rule |
|---|---|---|---|
| 18 | dsm_en | D | 1 = enter Deep Sleep Mode immediately; 0 = exit |
| 17 | lpddr4_sr_allowed | D | 1 allows SR-PD → SR → SR-PD; do not change while selfref_sw = 1 |
| 16 | dis_cam_drain_selfref | D | must be 0 (1 unsupported) |
| 15 | stay_in_selfref | D | 1 = stay in Self refresh state (do not go on to SR power-down / do not leave) |
| 11 | selfref_sw | D | 1 = software self-refresh entry (not from Init/DPD/MPSM); 0 = exit |
| 9 | en_dfi_dram_clk_disable | D | 1 allows dfi_dram_clk_disable assertion (SR-PD, PD, clock stop); 0 = never |
| 4 | powerdown_en | D | 1 = automatic power-down after PWRTMG.powerdown_to_x32 (LPDDR4/5 use only bit 4) |
| 0 | selfref_en | D | 1 = automatic self refresh after PWRTMG.selfref_to_x32 (LPDDR4/5 use only bit 0) |

### HWLPCTL — 0x10184 — reset 0x00000003
| 1 hw_lp_exit_idle_en (S): cactive_in_ddrc may exit automatic clock-stop/PD/SR | 0 hw_lp_en (QD2): enable hardware low-power interface. Both reset to 1. |
|---|---|

### CLKGATECTL — 0x1018C — reset 0x0000003F
| 5:0 | bsm_clk_on | S | per-state bsm_clk_en keep-on mask: [0] unpopulated rank control, [1] controller init (until dfi_init_start/complete handshake), [2] SR, [3] SR-PD, [4] PD, [5] DSM. 0x3F = clock never gated (reset; safe for bring-up); 0 = max power saving. |
|---|---|---|---|

### RFSHMOD0 — 0x10200 — reset 0x00000000
| Bits | Field | Mode | Rule |
|---|---|---|---|
| 8 | per_bank_refresh | S | 1 = per-bank, 0 = all-bank |
| 5:0 | refresh_burst | D-ref | value + 1 = refreshes allowed to accumulate before being forced (0 = single). With PHY-initiated updates, make sure tRFCmax (TRM's term) is not violated. |

### RFSHCTL0 — 0x10208 — reset 0x00000000
| Bits | Field | Mode | Rule |
|---|---|---|---|
| 4 | refresh_update_level | D | toggle (0→1 or 1→0) to latch updated refresh registers; do not toggle while core_ddrc_rstn = 0 (registers are latched automatically on reset exit) |
| 0 | dis_auto_refresh | D-ref | 1 = controller issues no refreshes (software uses OPREFCTRL0); on 0→1 pending refreshes are issued immediately |

### ZQCTL0 — 0x10280 — reset 0x00000000
| 31 | dis_auto_zq | D | 1 = no periodic ZQ calibration (use OPCTRLCMD.zq_calib_short) |
|---|---|---|---|
| 29 | zq_resistor_shared | S | must be 0 for LPDDR5 |

### ZQCTL1 — 0x10284: [0] zq_reset (D, self-clearing; not in Init/SR-PD/DSM). ZQSTAT — 0x1028C (RO): [0] zq_reset_busy.

### ZQCTL2 — 0x10288 — reset 0x00000000
| 0 | dis_srx_zqcl | QD2,4 | 1 = no ZQ calibration at SR / SR-PD exit |
|---|---|---|---|

### DQSOSCRUNTIME — 0x10300 — reset 0x00400040
| Bits | Field | Mode | Rule |
|---|---|---|---|
| 23:16 | wck2dqo_runtime | QD2 | LPDDR5 WCK2DQO interval timer run time as programmed in MR40; non-zero. 0x01..0x3F = n × 16 clocks; 0x40..0x7F = 2048; 0x80..0xBF = 4096; 0xC0..0xFF = 8192. |
| 7:0 | dqsosc_runtime | QD2 | LPDDR5 WCK2DQI interval timer run time as programmed in MR37; same encoding; non-zero |

### DQSOSCSTAT0 — 0x10304 (RO): [5:4] dqsosc_per_rank_stat, [2:0] dqsosc_state. DQSOSCCFG0 — 0x10308: [0] dis_dqsosc_srx (QD2), 1 = no DQSOSC sequence at SR exit.

### SCHED0 — 0x10380 — reset 0x8001201C
| Bits | Field | Mode | Rule |
|---|---|---|---|
| 31 | opt_vprw_sch | S | performance |
| 30 | dis_speculative_act | S | must be 0 |
| 16 | lpddr5_opt_act_timing | S | keep 1 (0 is debug only). Lets ACT-1 be issued "tRRD-2" after previous ACT-2. (TRM lists both enum values as 1'b0 — typo.) |
| 15 | lpddr4_opt_act_timing | S | LP4-only, ignored for LPDDR5 |
| 13:8 | lpr_num_entries | S | LPR store entries = value + 1; rest go to HPR. MEMC_NO_OF_ENTRY is not given. |
| 6 | dis_opt_ntt_by_pre | S | must be 0 |
| 5 | dis_opt_ntt_by_act | S | must be 0 |
| 4 | opt_wrcam_fill_level | S | performance |
| 3 | rdwr_switch_policy_sel | S | 1 = enhanced, 0 = original |
| 2 | pageclose | QD3 | 1 = close page when no more page hits (see SCHEDTMG0.pageclose_timer); 0 = open-page policy |
| 1 | prefer_write | S | debug only |

### SCHED1 — 0x10384 (reset 0x00002000), SCHED3 — 0x1038C (reset 0x04040208), SCHED4 — 0x10390 (reset 0x08400810)
Scheduler tuning only; leave at reset. SCHED1 (all S): [31] opt_hit_gt_hpr, [30:28] page_hit_limit_rd, [26:24] page_hit_limit_wr, [22:20] visible_window_limit_rd, [18:16] visible_window_limit_wr, [15:12] delay_switch_write (n → 2n cycles). SCHED3: [29:24] rd_pghit_num_thresh (QD3), [21:16] wr_pghit_num_thresh (QD3), [13:8] wrcam_highthresh (S; must be < wrcam_lowthresh), [5:0] wrcam_lowthresh (S). SCHED4 (all QD3, cycles): [31:24] wr_page_exp_cycles, [23:16] rd_page_exp_cycles, [15:8] wr_act_idle_gap, [7:0] rd_act_idle_gap.

### DFILPCFG0 — 0x10500 — reset 0x00100000
| Bits | Field | Mode | Rule |
|---|---|---|---|
| 20 | dfi_lp_data_req_en | S | 1 = DFI data low-power interface enabled (reset 1) |
| 16 | dfi_lp_en_data | S | LP handshake during data-bus idle |
| 8 | dfi_lp_en_dsm | S | LP handshake at DSM entry/exit |
| 4 | dfi_lp_en_sr | S | LP handshake at SR entry/exit |
| 0 | dfi_lp_en_pd | S | LP handshake at PD entry/exit |

### DFIUPD0 — 0x10508 — reset 0x00008000
| Bits | Field | Mode | Rule |
|---|---|---|---|
| 31 | dis_auto_ctrlupd | QD3 | 1 = no periodic dfi_ctrlupd_req (use OPCTRLCMD.ctrlupd). 7.6.4 says the controller should not assert dfi_ctrlupd_req during training. |
| 30 | dis_auto_ctrlupd_srx | S | 1 = no ctrlupd at self-refresh exit |
| 29 | ctrlupd_pre_srx | S | 0 = ctrlupd after SRX, 1 = before |
| 15 | dfi_phyupd_en | S | 1 = acknowledge PHY-initiated updates (reset 1) |

### DFIMISC — 0x10510 — reset 0x00000001
| Bits | Field | Mode | Rule |
|---|---|---|---|
| 17:16 | dfi_channel_mode | S | must be 0 |
| 12:8 | dfi_frequency | QD1 | value on the DFI dfi_frequency signal; meaning defined by the PHY |
| 7 | lp_optimized_write | QD3 | LP4 masked-write detail |
| 5 | dfi_init_start | QD3 | drives the PHY init-start request |
| 2 | dfi_data_cs_polarity | S | 0 = dfi_wrdata_cs/dfi_rddata_cs active low, 1 = active high (PHY-dependent; not specified) |
| 1 | phy_dbi_mode | S | 0 = controller does DBI, 1 = PHY does DBI ("present only for LPDDR4 designs") |
| 0 | dfi_init_complete_en | QD3 | 1 = dfi_init_complete may trigger SDRAM initialisation (reset 1) |

### DFISTAT — 0x10514 (RO)
[2] dfi_lp_data_ack_stat, [1] dfi_lp_ctrl_ack_stat, [0] dfi_init_complete.

### DFIPHYMSTR — 0x10518 — reset 0x80000001
| 31:24 | dfi_phymstr_blk_ref_x32 | S | ×32 DFI cycles allowed to flush pending refreshes before SR entry for PHY master; keep default 0x80 |
|---|---|---|---|
| 0 | dfi_phymstr_en | S | 1 = PHY master interface enabled (reset 1). Needed for PHY periodic/DVFS training (7.6.5.5). |

### DFI0MSGCTL0 — 0x10520, DFI0MSGSTAT0 — 0x10524 (RO)
MSGCTL0 (all D): [31] dfi0_ctrlmsg_req (self-clearing; write separately after other fields; needs dfi_phymstr_en = 1), [24] dfi0_ctrlmsg_tout_clr, [23:16] dfi0_ctrlmsg_cmd, [15:0] dfi0_ctrlmsg_data. MSGSTAT0: [16] dfi0_ctrlmsg_resp_tout, [0] dfi0_ctrlmsg_req_busy.

### POISONCFG — 0x10580 (reset 0x00110011), POISONSTAT — 0x10584 (RO)
All D: [24] rd_poison_intr_clr, [20] rd_poison_intr_en, [16] rd_poison_slverr_en, [8] wr_poison_intr_clr, [4] wr_poison_intr_en, [0] wr_poison_slverr_en. POISONSTAT: [20:16] rd_poison_intr_4..0, [4:0] wr_poison_intr_4..0. (What makes a transaction "poisoned" is not described.)

### OPCTRL0 — 0x10B80 — reset 0
All S, debug: [7] dis_max_rank_wr_opt (must be 0), [6] dis_max_rank_rd_opt (must be 0), [4] dis_collision_page_opt, [0] dis_wc.

### OPCTRL1 — 0x10B84 — reset 0
| 1 | dis_hif | D | 1 = stall HIF command input |
|---|---|---|---|
| 0 | dis_dq | D | 1 = no transactions de-queued from the CAM (no reads/writes to SDRAM); then poll OPCTRLCAM.wr/rd_data_pipeline_empty |

### OPCTRLCAM — 0x10B88 (RO)
[29] wr_data_pipeline_empty, [28] rd_data_pipeline_empty (poll at least twice after setting dis_dq), [26] dbg_wr_q_empty, [25] dbg_rd_q_empty, [24] dbg_stall, [22:16] dbg_w_q_depth, [14:8] dbg_lpr_q_depth, [6:0] dbg_hpr_q_depth.

### OPCTRLCMD — 0x10B8C, OPCTRLSTAT — 0x10B90 (RO)
OPCTRLCMD (D, self-clearing): [17] ctrlupd (only when DFIUPD0.dis_auto_ctrlupd = 1), [16] zq_calib_short (only when ZQCTL0.dis_auto_zq = 1; not in Init/SR-PD/DSM). OPCTRLSTAT: [17] ctrlupd_busy, [16] zq_calib_short_busy.

### OPREFCTRL0 — 0x10B98, OPREFSTAT0 — 0x10BA0 (RO)
OPREFCTRL0 (D): [1] rank1_refresh, [0] rank0_refresh — issue one refresh; only when RFSHCTL0.dis_auto_refresh = 1; not in Init. OPREFSTAT0: [1] rank1_refresh_busy, [0] rank0_refresh_busy (wait for 0 before the next).

### SWCTL — 0x10C80 (reset 1), SWSTAT — 0x10C84 (RO, reset 1)
SWCTL[0] sw_done (D): 0 opens quasi-dynamic programming, 1 closes it. SWSTAT[0] sw_done_ack echoes sw_done.

### RANKCTL — 0x10C90 — reset 0x0000000F
| 15:12 max_rank_wr (S): max consecutive writes to one rank before a diff_rank_wr_gap is forced; 0 = disabled | 3:0 max_rank_rd (S): same for reads; reset 0xF |
|---|---|

### DBICTL — 0x10C94 — reset 0x00000001
| Bits | Field | Mode | Rule |
|---|---|---|---|
| 2 | rd_dbi_en | QD1 | must equal DRAM MR3[6] |
| 1 | wr_dbi_en | QD1 | must equal DRAM MR3[7] |
| 0 | dm_en | S | "inverted value of MR13[5]" (i.e. 1 = data mask enabled). TRM writes this for "LPDDR4/LPDDR5" together. |

### ODTMAP — 0x10C9C — reset 0x00002211
All S; one bit per rank (LSB = rank 0), 1 = turn that rank's ODT on: [13:12] rank1_rd_odt, [9:8] rank1_wr_odt, [5:4] rank0_rd_odt, [1:0] rank0_wr_odt. (No LPDDR5-specific guidance; LPDDR5 has no ODT pin.)

### DATACTL0 — 0x10CA0 — reset 0
[18] wr_data_x_en, [17] wr_data_copy_en, [16] rd_data_copy_en — all QD2, all "not supported at present": keep 0.

### SWCTLSTATIC — 0x10CA4 — reset 0
[0] sw_static_unlock (D): 1 allows static registers to be written outside reset; set back to 0 afterwards. No further conditions are described.

### INITTMG0 — 0x10D00 — reset 0x0002004E
| Bits | Field | Mode | Unit | Rule |
|---|---|---|---|---|
| 31:30 | skip_dram_init | QD2 | — | 0b00 = run SDRAM init routine after power-up; 0b01 = skip it, start in Normal mode; 0b11 = skip it, start in Self-refresh mode; 0b10 reserved |
| 25:16 | post_cke_x1024 | S | 1024 tCK | wait after driving CKE ("CS in LPDDR5") high before starting the init sequence. Only an LPDDR4 hint given (2 µs). **[Note1]** |
| 12:0 | pre_cke_x1024 | S | 1024 tCK | wait after reset before driving CKE ("CS in LPDDR5") high. Only an LPDDR4 hint given (tINIT3 = 2 ms min). **[Note1]** |

### INITTMG1 — 0x10D04 — reset 0x00000000
| 25:16 | dram_rstn_x1024 | S | 1024 tCK | cycles SDRAM reset is asserted during init; "minimum 1 with a Synopsys PHY" (this SoC's PHY is not that PHY; no value given) **[Note1]** |
|---|---|---|---|---|

### DDRCTL_VER_NUMBER — 0x10FF8 (RO, 0x3130312A = ASCII "101*"), DDRCTL_VER_TYPE — 0x10FFC (RO, 0x6C633031 = ASCII "lc01")

---

## REGB_ARB_PORTn (0x20000 block): AXI ports

Port n (0..4) registers at PORT0 offset + 0x1000 × n, except PCCFG and PSTAT.

| Register | Offset (port 0) | Reset | Fields |
|---|---|---|---|
| PCCFG | 0x20000 | 0 | [4] pagematch_limit (S), [0] go2critical_en (S) |
| PCFGR | 0x20004 | 0x0000501F | [16] rdwr_ordered_en (S), [14] rd_port_pagematch_en (S), [13] rd_port_urgent_en (S), [12] rd_port_aging_en (S), [9:0] rd_port_priority (S; two LSBs tied to 0) |
| PCFGW | 0x20008 | 0x0000501F | [14] wr_port_pagematch_en, [13] wr_port_urgent_en, [12] wr_port_aging_en, [9:0] wr_port_priority (all S) |
| PCTRL | 0x20090 | 0 | [0] port_en (D) — **reset 0: the port is closed until set** |
| PCFGQOS0 | 0x20094 | 0 | [21:20] rqos_map_region1, [17:16] rqos_map_region0 (0 = LPR, 1 = VPR, 2 = HPR), [3:0] rqos_map_level1 (all QD3) |
| PCFGQOS1 | 0x20098 | 0 | [26:16] rqos_map_timeoutr, [10:0] rqos_map_timeoutb (QD3) |
| PCFGWQOS0 | 0x2009C | 0x00000E00 | [25:24]/[21:20]/[17:16] wqos_map_region2/1/0 (0 = NPW, 1 = VPW), [11:8] wqos_map_level2, [3:0] wqos_map_level1 (QD3) |
| PCFGWQOS1 | 0x200A0 | 0 | [26:16] wqos_map_timeout2, [10:0] wqos_map_timeout1 (QD3) |
| PSTAT | 0x20114 | RO | [20:16] wr_port_busy_4..0, [4:0] rd_port_busy_4..0 |

For bring-up only PCTRL.port_en matters (7.6.3 step 21 enables all five).

---

## REGB_ADDR_MAP0 (0x30000 block)

See section 2 below for the encoding. All fields are static, all reset to 0.

| Register | Offset | Fields (bits: name, internal base, valid range, "unused" code) |
|---|---|---|
| ADDRMAP1 | 0x30004 | 5:0 addrmap_cs_bit0, base 6, 0..33, unused = 63 |
| ADDRMAP3 | 0x3000C | 21:16 addrmap_bank_b2, base 5, 0..34, unused = 63 · 13:8 addrmap_bank_b1, base 4, 0..35, unused = 63 · 5:0 addrmap_bank_b0, base 3, 0..36 ("and 63" listed in the range, but no unused rule stated) |
| ADDRMAP4 | 0x30010 | 13:8 addrmap_bg_b1, base 4, 0..35, unused = 63 · 5:0 addrmap_bg_b0, base 3, 0..36, unused = 63 |
| ADDRMAP5 | 0x30014 | 28:24 addrmap_col_b10, base 10 · 20:16 addrmap_col_b9, base 9 · 12:8 addrmap_col_b8, base 8 · 4:0 addrmap_col_b7, base 7 — each 0..7, unused = 31 |
| ADDRMAP6 | 0x30018 | 27:24 addrmap_col_b6, base 6, 0..7, unused = 15 · 19:16 addrmap_col_b5, base 5, 0..7, unused = 15 · 11:8 addrmap_col_b4, base 4, 0..7, unused = 15 · 3:0 addrmap_col_b3, base 3, 0..7, **must be 0 for LPDDR4/5** |
| ADDRMAP7 | 0x3001C | 28:24 row_b17, base 23 · 20:16 row_b16, base 22 · 12:8 row_b15, base 21 · 4:0 row_b14, base 20 — each 0..16, unused = 31 |
| ADDRMAP8 | 0x30020 | 28:24 row_b13, base 19, 0..16, unused = 31 · 20:16 row_b12, base 18, 0..16, unused = 31 · 12:8 row_b11, base 17, 0..16 · 4:0 row_b10, base 16, 0..16 |
| ADDRMAP9 | 0x30024 | 28:24 row_b9, base 15 · 20:16 row_b8, base 14 · 12:8 row_b7, base 13 · 4:0 row_b6, base 12 — each 0..16 |
| ADDRMAP10 | 0x30028 | 28:24 row_b5, base 11 · 20:16 row_b4, base 10 · 12:8 row_b3, base 9 · 4:0 row_b2, base 8 — each 0..16 |
| ADDRMAP11 | 0x3002C | 12:8 row_b1, base 7 · 4:0 row_b0, base 6 — each 0..16 |
| ADDRMAP12 | 0x30030 | 2:0 nonbinary_device_density: 0 = all addresses valid; 1..5 = addresses with row[13:12] / [14:13] / [15:14] / [16:15] / [17:16] == 0b11 are invalid (for 3/6/12 Gb-style densities). Text prints "Value After Reset: 0xf0" but the summary and silicon say 0. |

There is no ADDRMAP0, ADDRMAP2, no cs_bit1, no bank_b3, and no col_b0..b2 field in this TRM.

---

# 1. Frequency ratio

What the TRM states:

- 7.1: the frequency ratio is set by software: 1:2:2 for LPDDR4/4X, 1:1:2 or 1:1:4 for LPDDR5. 7.6.3 step 11 names the order as **CLK_DFI : CK : WCK**. So in both LPDDR5 modes DFI clock = CK; only WCK differs (2× or 4× CK).
- `TMGCFG_FREQn.frequency_ratio` (bit 0, QD group 2 or reset): LPDDR5 0 = 1:1:2, 1 = 1:1:4. For the PHY in 1:1:4 (DDRPHY_CLKMODE_CON.ctrl_phy_mode = 4) set **frequency_ratio = 1** in every FREQn set that will be used.
- No MSTR field takes part in the ratio. MSTR0 only selects lpddr5, burst_rdwr (BL16 = 0x08), data_bus_width, active_ranks. MSTR4.wck_on selects WCK always-on. MSTR2.target_frequency selects which FREQn set (and therefore which TMGCFG) is live.
- clk_dfi is produced by the PHY and is the controller's core clock (core_ddrc_core_clk, aclk_i, bsm_clk) — 7.6.3 step 13.
- `TMGCFG.dfi_freq_fsp` is passed straight to a dfi_freq_fsp pin; `DFIMISC.dfi_frequency` is passed to the PHY; the TRM's DDRCTL chapter does not say what values the PHY wants.

Units as written in the field descriptions:

| Unit as written | Fields |
|---|---|
| "DRAM clock cycles" (= CK, tCK) — no divide-by-ratio instruction anywhere | all DRAMSET1TMGn fields, RFSHSET1TMGn (×1 or ×32), ZQSET1TMGn (×1 / ×1024), DERATEINT, DERATEVALn, HWLPTMG0 (×32), SCHEDTMG0, PERF*1 max_starve, RANKTMG0/1, PWRTMG (×32), INITTMG0/1 (×1024), DQSOSCRUNTIME |
| "DFI clock cycles" | DFITMG0.dfi_t_ctrl_delay; DFITMG1.dfi_t_dram_clk_enable/disable; DFITMG1.dfi_t_wrdata_delay (after dividing by 2 or 4 per frequency_ratio and rounding up); DFILPTMG0/1; DFIUPDTMG0/1 (×1 / ×1024); DFIMSGTMG0; DFIPHYMSTR (×32); DQSOSCCTL0.dqsosc_interval (×2K / ×32K) |
| "DRAM data clock cycles" (undefined term) | DFITMG0.dfi_t_rddata_en, dfi_tphy_wrdata, dfi_tphy_wrlat; DFITMG2.dfi_tphy_rdcslat, dfi_tphy_wrcslat (Unit line) |
| "DFI PHY clock cycles" (undefined term) | DFITMG2.dfi_twck_delay; DFITMG2 rdcslat/wrcslat (description text) |
| "WCK cycles" | all of DFITMG4, DFITMG5 |

Consequences and caveats:

- Since DFI clock = CK for LPDDR5 on this SoC, "DRAM clock cycles" and "DFI clock cycles" are the same number; the JEDEC-derived fields are plain RU(t/tCK) values with no ratio scaling.
- The one explicit ratio adjustment is dfi_t_wrdata_delay: compute `twck_delay + BL/n_max - BL/n_min`, then ÷4 round-up in 1:1:4. That division only makes sense if the undivided quantity is in WCK-rate units, which suggests "DFI PHY clock" = WCK-rate clock in the TRM's vocabulary — an inference, not a statement.
- Whether "DRAM data clock cycles" (trddata_en, tphy_wrlat, tphy_wrdata, rdcslat, wrcslat) means CK cycles or WCK cycles for LPDDR5 is not defined. The DFI 5.0 standard would have to be consulted; the TRM only says "refer to PHY specification". (Cross-check hint inside the TRM: 7.6.5 tells the PHY side to use `DDRPHY_SCHD_TIME_CON0.phy_t_rddata_en = 6` and WL "to match DRAM WL" — see the PHY spec for its units.)
- HWLPTMG0 speaks of "1:2 mode" and "1:4 mode" (hw_lp_idle_x32 = 1, 2, 3 illegal in 1:4). Presumably that maps to frequency_ratio = 0/1 for LPDDR5 as well; simplest is to keep 0 (disabled) or ≥ 4.

# 2. Address map

Encoding (identical for every field): the field value selects which **HIF address bit** feeds a given SDRAM address bit: `HIF bit = internal base + field value`. Writing the field's all-ones code (63, 31 or 15 depending on field width) marks the SDRAM bit unused (driven 0), where the TRM allows that.

| SDRAM bit | Register.field | Internal base | Value range | Unused code |
|---|---|---|---|---|
| CS (rank) bit 0 | ADDRMAP1.addrmap_cs_bit0 | 6 | 0..33 | 63 |
| bank b0 / b1 / b2 | ADDRMAP3.addrmap_bank_b0 / b1 / b2 | 3 / 4 / 5 | 0..36 / 0..35 / 0..34 | 63 (b1, b2; b0 has no stated unused rule) |
| bank group b0 / b1 | ADDRMAP4.addrmap_bg_b0 / b1 | 3 / 4 | 0..36 / 0..35 | 63 |
| column b3 | ADDRMAP6.addrmap_col_b3 | 3 | must be 0 (LPDDR4/5) | — |
| column b4 / b5 / b6 | ADDRMAP6.addrmap_col_b4 / b5 / b6 | 4 / 5 / 6 | 0..7 | 15 |
| column b7 / b8 / b9 / b10 | ADDRMAP5.addrmap_col_b7..b10 | 7 / 8 / 9 / 10 | 0..7 | 31 |
| row b0..b17 | ADDRMAP11 (b0,b1), ADDRMAP10 (b2..b5), ADDRMAP9 (b6..b9), ADDRMAP8 (b10..b13), ADDRMAP7 (b14..b17) | 6 + row bit number | 0..16 | 31 (only b12..b17 may be unused) |

Facts and gaps relevant to the target configuration (16-bit channel, 2 ranks, 16 rows, LPDDR5):

- **Column bits 0..2 have no register.** The bases (col_b3 base 3, forced to value 0) imply column bits 0..3 are hard-wired to HIF bits 0..3; the TRM does not say so explicitly.
- **Column width expected by the controller is not stated.** The TRM offers fields up to column bit 10 and lets b4..b10 be marked unused, but never says how many column bits an LPDDR5 device presents (JEDEC LPDDR5 has C0..C5 on the command plus a 16-beat burst = 4 more address bits, i.e. the same 10 bits as LPDDR4's C0..C9). Working assumption to be verified on hardware: 10 column bits, col_b3..b9 = 0 (identity onto HIF 3..9), col_b10 = 31 (unused). If instead the controller wants only 6 column bits for LPDDR5, col_b6..b10 would all be "unused" and the bank/row values below shift down by 4. An address-aliasing test after training distinguishes the two.
- With column on HIF[9:0] the contiguous layout is: bank/BG bits next, then rows, then CS on top. Each field value = (HIF bit) − (internal base).
  - **BG mode** (bank_org = 0, "4 banks / 4 bank groups"): bank_b0 → HIF10 (value 7), bank_b1 → HIF11 (value 7), bg_b0 → HIF12 (value 9), bg_b1 → HIF13 (value 9), bank_b2 = 63. Row b(i) → HIF14+i: value = 14 + i − (6 + i) = **8** for all rows b0..b15; row_b16 = row_b17 = 31. CS bit0 → HIF30: value 30 − 6 = **24**.
  - **16-bank mode** (bank_org = 2): four bank bits are needed, but the TRM has only bank_b0..b2 and bg_b0..b1 and does not say which field carries bank bit 3 (bank_b0..b2 + bg_b0? or bank_b0..b1 + bg_b0..b1 as in BG mode?). Open question. If the BG-mode field assignment is reused, the values above are unchanged.
  - **8-bank mode** (bank_org = 1): bank_b0..b2 → HIF10..12 (values 7, 7, 7), bg_b0 = bg_b1 = 63, rows value 7, CS value 29 − 6 = 23.
  - Whether bank or bank-group bits should be the lower HIF bits (which affects only performance, not correctness, provided the DRAM MR and bank_org agree) is not discussed.
- Single-rank operation: cs_bit0 = 63 and MSTR0.active_ranks = 0b01.
- **What a "HIF address" is, is not defined.** The DDRCTL converts AXI addresses to HIF addresses in the AXI2HIF block ("data bus size conversion and memory burst alignment"), and AXI addresses are 34 bits (araddr[33:0]), but the TRM gives no AXI→HIF formula. With a 16-bit DQ channel and BL16, one column-address step is 2 bytes, so the natural guess is HIF = AXI byte address >> 1 (for a full-width 16-bit bus); with data_bus_width = half the column mapping shifts by one bit (ADDRMAP6.addrmap_col_b4 note: in half-bus mode that field selects column bit 5, in quarter-bus mode bit 6). Must be confirmed experimentally.
- The valid ranges cap things at: CS HIF bit ≤ 39, bank ≤ HIF 39, row b(i) ≤ HIF 22 + i. All values above are in range.
- Total HIF bits for the example (BG or 16B, 2 ranks): 10 col + 4 bank + 16 row + 1 CS = 31 bits.
- 7.1 says "up to 10 kinds of address mapping" and 2-channel interleaving; how the SoC interconnect splits system addresses between DDRCTL0 and DDRCTL1 is outside the DDRCTL registers (not covered here).
- nonbinary_device_density (ADDRMAP12) = 0 for power-of-two densities. For 3/6/12 Gb-per-die style parts pick the code whose two row bits are the top two row bits in use.

# 3. Init and mode register access

## Reset-time sequence relevant to the controller (7.6.3, LPDDR5)

Numbers are the TRM's step numbers.

- 14–16: release presetn, write all DDRCTL registers ("Set DDRCTL registers") while core_ddrc_rstn/aresetn are asserted, then release core_ddrc_rstn and aresetn_i.
- 17: RFSHCTL0.dis_auto_refresh = 1, PWRCTL.powerdown_en = 0, PWRCTL.selfref_en = 0, PWRCTL.en_dfi_dram_clk_disable = 0.
- 18–20: sw_done = 0; DFIMISC.dfi_init_complete_en = 0; sw_done = 1.
- 21: PCTRL.port_en = 1 for ports 0..4.
- 22–24: PHY register setup, IO settings, DLL force for < 100 MHz.
- 25: "Start DFI initialization": PHY ctrl_dll_on = 0; "DDRCTL should assert dfi_init_start from low to high" and wait for dfi_init_complete low→high. The DFIMISC writes for this step are not spelled out; by analogy with step 34 it is: sw_done = 0, DFIMISC.dfi_init_start = 1, sw_done = 1 (wait sw_done_ack), poll DFISTAT.dfi_init_complete = 1.
- 26: **MRCTRL0 = 0x00000008** (sw_init_int = 1; note this also writes mr_rank = 0).
- 27: sw_done = 0; DFIMISC.dfi_init_start = 0 and dfi_init_complete_en = 1; sw_done = 1.
- 28: wait a time "according to INITTMG1.dram_rstn_x1024", then pulse the LPDDR5 CS pins asynchronously through DDR_GRF (CHA/CHB_CON2[7:0] = 0xFF then 0x00) to exit power-down.
- 29: the controller starts the memory initialization with MRW commands (the step names no mode register).
- 30: wait for STAT.operating_mode = Normal (1).
- 31–33: PHY vref/ODT/ZQ. 34: frequency change through the dfi_init_start handshake (sequence under "DFIMISC" below). 35–42: PHY DLL, training, WCK mode.

What the TRM leaves unsaid about steps 26–30: which MRWs to send, that mr_rank must be set to the target ranks first (step 26 zeroes it), when sw_init_int is cleared (its field description says it must be cleared after the software operation "otherwise SDRAM initialization routine will not re-start"), and what the automatic init routine itself sends for LPDDR5 (INITMRn are documented for LPDDR4 only). A consistent reading: with sw_init_int = 1 the controller holds off its init routine after dfi_init_complete; software issues its MRWs with MRCTRL0/1; software then clears sw_init_int; the routine runs and operating_mode goes to Normal.

## INITTMG0 / INITTMG1 / skip_dram_init

- skip_dram_init (INITTMG0[31:30]): 00 run init routine after power-up; 01 skip, come up in Normal; 11 skip, come up in Self-refresh; 10 reserved. Quasi-dynamic group 2 (or program in reset). The 7.6.3 flow does not mention it, i.e. leaves 00.
- pre_cke_x1024 (INITTMG0[12:0]): wait from reset to CKE ("CS in LPDDR5") high, in 1024 tCK. post_cke_x1024 (INITTMG0[25:16]): wait after that before the init sequence, in 1024 tCK. Only LPDDR4 numbers are suggested (2 ms / 2 µs). Presumably the LPDDR5 equivalents are tINIT3 and tINIT5 — the TRM does not say.
- dram_rstn_x1024 (INITTMG1[25:16]): length of the SDRAM reset pulse during init, 1024 tCK. Reset value 0. Step 28's software delay is tied to it.
- All three are static and carry the missing "Note 1". At the 24 MHz bring-up clock (clk_phy2x = 24 MHz; the resulting CK is whatever the PHY divides to), 1024 tCK is long — compute from the real CK period.

## MRCTRL0 / MRCTRL1 / MRSTAT / MRRDATA

MRW (LPDDR5):
1. Wait MRSTAT.mr_wr_busy = 0.
2. Write MRCTRL0 with mr_type = 0, mr_rank = rank mask (0b01, 0b10 or 0b11), sw_init_int kept at its current value, mr_wr = 0.
3. Write MRCTRL1.mr_data = (MR address << 8) | OP[7:0].
4. Write MRCTRL0 again with the same fields plus mr_wr = 1 (bit 31) — a separate APB write, as required.
5. Wait for mr_wr to self-clear / MRSTAT.mr_wr_busy = 0 (busy drops when the command has been issued to the SDRAM; the tMRW/tMRD wait is covered by DRAMSET1TMG3.t_mr for following controller commands).

MRR (LPDDR5):
1. Wait mr_wr_busy = 0. Clear a stale flag: write MRCTRL0.mrr_done_clr = 1 (bit 24).
2. Write MRCTRL0 with mr_type = 1, mr_rank = **one** rank, mr_wr = 0.
3. Write MRCTRL1.mr_data = MR address << 8 (low byte ignored).
4. Write MRCTRL0 with mr_wr = 1.
5. Poll MRSTAT.mrr_done = 1 (bit 16).
6. Read MRRDATA0 (DQ[31:0]); MRRDATA1 holds DQ[63:32].
7. Clear mrr_done with mrr_done_clr.

Details and limits:
- MRCTRL0.mr_addr is ignored for LPDDR4/5; the address is MRCTRL1[15:8]. The 8-bit address field covers LPDDR5's MR numbers.
- mr_wr is "recommended NOT" to be set in Init (and DPD/MPSM) operating mode — the exception is the sw_init_int window, which exists precisely to allow MR access before the init routine.
- How the returned byte is laid out is only given as "MRR data for DQ[31:0]". Expect the MR byte on DQ[7:0] of each populated byte-lane group per JEDEC; with a 16-bit channel that is MRRDATA0[7:0] (and possibly a copy/second die at [15:8] or [23:16]). Whether DBI/byte-swap by the PHY affects it is not stated. Whether MRRDATA holds one beat or more is not stated.
- STAT.selfref_state is described as being used "for frequency change and MRR/MRW access during self refresh", implying MR access is possible in self-refresh (state 1 or 3, not SR-PD); no procedure is given.
- MRR needs working read capture in the PHY (gate/RL settings); at init before training the result may be unreliable — nothing in the TRM addresses this.

## DFIMISC

- dfi_init_complete_en (bit 0, reset 1): when 1, the PHY's dfi_init_complete is allowed to trigger SDRAM initialisation. The flow clears it right after reset (steps 18–20) so the controller does not start early, and sets it at step 27.
- dfi_init_start (bit 5): drives the PHY's init-start request. Result is read from DFISTAT.dfi_init_complete (bit 0).
- Both are quasi-dynamic group 3; the application note simply wraps each change in sw_done = 0 … sw_done = 1 (the controller is idle/empty at that point).
- Frequency change handshake (step 34): sw_done = 0; dfi_init_complete_en = 0; dfi_init_start = 1; sw_done = 1 → poll DFISTAT.dfi_init_complete = **0** → gate PHY 2x clock, assert div_rst_n (LPDDR5), switch PLL mux and PCLK, de-assert div_rst_n, un-gate → sw_done = 0; dfi_init_start = 0; sw_done = 1 → poll dfi_init_complete = **1** → sw_done = 0; dfi_init_complete_en = 1; sw_done = 1. (TMGCFG/target-frequency handling for this change is not described; if only FREQ0 is used its timing registers must already describe the target frequency or be rewritten — rewriting needs group 2/4 conditions.)
- Step 35: before turning the PHY master DLL on, DDR_GRF overrides dfi_init_complete to the controller, because ctrl_dll_on = 1 pulls dfi_init_complete low "which will cause DDRCTL abnormal".
- dfi_frequency (12:8, QD1): PHY-defined frequency code; value not given. dfi_channel_mode must be 0. dfi_data_cs_polarity and phy_dbi_mode: PHY-dependent, not specified.

## SWCTL / SWSTAT protocol

1. Establish the group's precondition (see section 4).
2. Write SWCTL.sw_done = 0. The flowchart then checks SWSTAT.sw_done_ack == 0 (loop until it is).
3. Write the quasi-dynamic register(s).
4. Write SWCTL.sw_done = 1.
5. Poll SWSTAT.sw_done_ack == 1 — this confirms the values reached the destination clock domains.
6. Undo the precondition (dis_dq = 0, selfref_sw = 0 + poll operating_mode, dis_hif = 0 / port_en = 1).

Both bits reset to 1. While core_ddrc_rstn is asserted no handshake is needed. Since sw_done_ack is synchronised through the core clock, clk_dfi must be running for the ack to move.

SWCTLSTATIC.sw_static_unlock = 1 is a separate door for **static** registers outside reset (set, write, clear); the TRM gives no preconditions or caveats for it.

## STAT.operating_mode

0 = Init, 1 = Normal, 2 = Power-down, 3 = Self refresh / Self refresh power-down (LPDDR4/5 encoding; 3 bits wide, other values not listed — Deep Sleep is reported through selfref_state = 4). Refine state 3 with selfref_state (1 = SR1, 2 = SR-PD, 3 = SR2, 4 = DSM) and selfref_type (who caused it).

## PWRCTL

- Bring-up (step 17): selfref_en = 0, powerdown_en = 0, en_dfi_dram_clk_disable = 0, i.e. PWRCTL = 0.
- Software self-refresh: selfref_sw = 1 → poll STAT.operating_mode = 3 (and selfref_type = 2); selfref_sw = 0 → poll operating_mode = 1. Does nothing in Init. This is the gate for quasi-dynamic group 2.
- stay_in_selfref = 1 keeps the device in the intermediate Self refresh state instead of proceeding to SR power-down (needed if the clock/MRs are to be touched in SR). lpddr4_sr_allowed permits SR-PD → SR → SR-PD (don't change while selfref_sw = 1). dis_cam_drain_selfref must stay 0. dsm_en enters/exits Deep Sleep.
- Automatic modes use PWRTMG_FREQn.selfref_to_x32 / powerdown_to_x32 as idle timers; en_dfi_dram_clk_disable additionally allows stopping CK (timing via DFITMG1.dfi_t_dram_clk_enable/disable and DRAMSET1TMG5/6).

# 4. Quasi-dynamic groups (7.6.1)

Register classes: **static** (only in reset, or via SWCTLSTATIC), **dynamic** (any time), **quasi-dynamic** (in reset, or outside reset under a group condition **and** inside a sw_done = 0 … sw_done = 1 / sw_done_ack window). A field tagged with several groups can be written under any one of them.

| Group | Precondition | How to reach it | How to leave |
|---|---|---|---|
| 1 | No read/write traffic on the DFI | OPCTRL1.dis_dq = 1; poll OPCTRLCAM.wr_data_pipeline_empty = 1 and rd_data_pipeline_empty = 1 (register note: poll at least twice) | OPCTRL1.dis_dq = 0 |
| 2 | Controller in software self-refresh (DFI bus idle) | PWRCTL.selfref_sw = 1; wait for self refresh (STAT.operating_mode = 3) | PWRCTL.selfref_sw = 0; poll STAT.operating_mode |
| 3 | Controller empty | PCTRL_PORTi.port_en = 0 for all ports; poll PSTAT = 0; OPCTRL1.dis_hif = 1; poll OPCTRLCAM dbg_wr_q_empty = 1, dbg_rd_q_empty = 1, wr_data_pipeline_empty = 1, rd_data_pipeline_empty = 1 | dis_hif = 0, port_en = 1 |
| 4 | The register belongs to a FREQn block that is not the active one | MSTR2.target_frequency ≠ n (e.g. with target_frequency = 1 it is safe to write FREQ0, FREQ2, FREQ3) | — |

Which fields are in which group (FREQ0 names; the same applies to FREQ1..3):

- **Group 1 (also 2, 4):** DRAMSET1TMG0.wr2pre; TMG1.rd2pre; TMG2 (all four); TMG4.t_rcd; TMG9.wr2rd_s; TMG24 (all); TMG25 (all); RANKTMG1 (both).
- **Group 1 (also 4):** INITMR0.mr; INITMR2.mr5; DFITMG0.dfi_t_rddata_en; DFITMG4 (all); DFITMG5 (all).
- **Group 1 only:** DBICTL.rd_dbi_en, wr_dbi_en; DFIMISC.dfi_frequency.
- **Group 2 (also 4):** all remaining DRAMSET1TMG0/1/3/4/5/6/7/9/12/13/14/30 fields; INITMR1.emr3; INITMR2.mr4; DFITMG0.dfi_tphy_wrlat; DFITMG2 (all); DERATEVAL0/1; DERATECTL6; ZQCTL2.
- **Group 2 only:** TMGCFG.frequency_ratio; RANKTMG0 (both); MSTR2.target_frequency; MSTR4.wck_on; HWLPCTL.hw_lp_en; DQSOSCRUNTIME; DQSOSCCFG0; DATACTL0; INITTMG0.skip_dram_init.
- **Group 3:** PERFHPR1/PERFLPR1/PERFWR1; SCHED0.pageclose; SCHED3.rd/wr_pghit_num_thresh; SCHED4; DFIUPD0.dis_auto_ctrlupd; DFIMISC.dfi_init_start, dfi_init_complete_en, lp_optimized_write; PCFGQOS0/1, PCFGWQOS0/1.
- **Group 4 only:** INITMR0.emr; INITMR1.emr2; INITMR3 (both); DFITMG0.dfi_t_ctrl_delay, dfi_tphy_wrdata; DFITMG1 (all); PWRTMG (both).
- **"Dynamic - Refresh Related":** RFSHSET1TMG0/1/2/4, DRAMSET1TMG23, RFSHMOD0.refresh_burst, RFSHCTL0.dis_auto_refresh, DERATECTL0.dis_trefi_x6x8 — writable any time; new values are taken when RFSHCTL0.refresh_update_level is toggled (never toggle it in reset).
- **Static** (reset or SWCTLSTATIC): MSTR0; all ADDRMAPn; ZQSET1TMG0/1; DFILPTMG0/1; DFIUPDTMG0/1; DFIMSGTMG0; DERATEINT; HWLPTMG0; SCHEDTMG0; INITTMG0 pre/post_cke; INITTMG1; RFSHMOD0.per_bank_refresh; ZQCTL0.zq_resistor_shared; DFILPCFG0; DFIPHYMSTR; DFIUPD0[30:29,15]; DFIMISC[17:16,2,1]; CLKGATECTL; RANKCTL; ODTMAP; DBICTL.dm_en; DERATECTL0[4,1]; DERATECTL1/2; most of SCHED0/1/3; OPCTRL0; PCCFG/PCFGR/PCFGW.

Practical consequences:
- Changing RL/WL-dependent timings (TMG2, DFITMG0.dfi_t_rddata_en, …) after the initial low-frequency init needs group 1 (dis_dq) or group 2 (self-refresh); DFITMG0.dfi_tphy_wrlat and DFITMG2 need group 2; **DFITMG1, DFITMG0.dfi_t_ctrl_delay/dfi_tphy_wrdata and PWRTMG can only be changed for a non-active FREQ set (group 4) or in reset.** So a frequency switch that keeps using FREQ0 cannot retime those fields live; either pre-load another FREQn and switch target_frequency (itself group 2), or choose values valid for both speeds, or re-assert core_ddrc_rstn.
- The application note changes DFIMISC (group 3) with only the sw_done bracket, at points where no traffic exists.
- The TRM footnote marker after rd_data_pipeline_empty ("…empty1") has no footnote text.

# 5. Open questions

Missing or ambiguous in the TRM; when this was written each needed another document (JEDEC JESD209-5, DFI 5.0 spec) or an experiment.

The list is as written on 2026-12-25. The study of Rockchip's trainer answered what the working init depends on:

- 2: the trainer does not write INITMR0..3 for LPDDR5 (`blob/2-ctl-phy-config.md` section 3.3).
- 3, 18: the init sequence, the mode register writes, the point where `sw_init_int` is cleared and the mode register read are in `blob-sequence.md` and `blob/1-main-detect.md` sections 7 and 10.
- 4 to 9: `blob/2-ctl-phy-config.md` sections 3.3 and 3.4 have the formula the trainer uses for every per-frequency register, with BL/n, the DFI and WCK timings and the rank gaps.
- 11: `blob/2-ctl-phy-config.md` section 3.5 (what the trainer writes to MSTR0).
- 12, 13: `blob/1-main-detect.md` section 7 (address map step) and `blob/5-scan-handover-data.md` section 4; the open trainer's version is `ctl_addrmap()` in `src/lp5init.c`.
- 15: `blob/2-ctl-phy-config.md` section 3.6 (refresh timing by rank size, with tpbR2pbR).
- 19: `blob/4-freq-change.md` (the trainer uses all four register sets, one per set point).
- 1, 10, 14, 16, 17 and 20 were not followed up.

1. **"Note 1 / Notes on Timing Registers" is not in the TRM.** It governs how every `_x32` / `_x1024` field must be rounded or offset (INITTMG0/1, PWRTMG, RFSHSET1TMG0/4, ZQSET1TMG1, DFIUPDTMG1, HWLPTMG0, DRAMSET1TMG23). Until known: round up for minimum-type times, round down for tREFI, and avoid values of 0/1.
2. **INITMR0..3 for LPDDR5.** Described for LPDDR4 only (MR1, MR2, MR3, MR13, MR11, MR12, MR22, MR14). Which LPDDR5 MRs (MR1? MR2? MR3? MR16/18?) the automatic init routine writes from them, or whether it writes anything, is unknown. Safest: rely on software MRWs in the sw_init_int window and after Normal mode; treat INITMR content as unknown-effect and check by MRR.
3. **What the automatic LPDDR5 init routine does** (reset pulse, CS/power-down exit, MRWs, ZQ) and exactly when sw_init_int must be cleared relative to step 29/30. Also why CS must be pulsed from DDR_GRF (step 28) and how long to wait.
4. **`BL/n`, `BL/n_min`, `BL/n_max` are undefined in the TRM** (JEDEC effective burst length in CK for the WCK:CK ratio and BG/16B mode). All read/write turnaround fields depend on them.
5. **wr2pre for LPDDR5**: only `WL + BL/2 + tWR` (+1) is given; LPDDR5 rows elsewhere use BL/n and nWR. Likely intended `WL + BL/n_max(or n) + nWR + 1`-like; unconfirmed. t_rcd "tRCD − tAL" and t_rp (pb vs ab) are similarly generic.
6. **"DRAM data clock cycles" and "DFI PHY clock cycles"** (DFITMG0 trddata_en / tphy_wrlat / tphy_wrdata, DFITMG2) are undefined — CK or WCK units in 1:1:4? And no formulas tie them to RL/WL; they come from the PHY (DFI tphy_wrlat/trddata_en as functions of WL/RL), which the DDRCTL chapter does not give.
7. **DFITMG4/5 WCK timings** (dfi_twck_en_rd/wr/fs, dfi_twck_dis, dfi_twck_toggle, _toggle_cs, _toggle_post, _fast_toggle): no formulas at all; reset 0. Need DFI 5.0 + JEDEC tWCKENL_RD/WR/FS, tWCKPRE_Static, tWCKPRE_Toggle_RD/WR, tWCKPST and PHY offsets.
8. **dfi_t_ctrl_delay, dfi_t_dram_clk_enable/disable, dfi_t_wrdata_delay (twck_delay), dfi_tlp_resp, dfi_t_ctrlmsg_resp, tphy_wckcsgap / tphy_wrcsgap / tphy_rdcsgap, DFIMISC.dfi_frequency, dfi_data_cs_polarity, TMGCFG.dfi_freq_fsp**: all "see PHY databook". Must come from the DDRPHY chapter or stay at reset.
9. **"JEDEC formula + tphy_wckcsgap + board delay"** for RANKTMG0/1: the JEDEC formula is not written out.
10. **MRR2* delays (DRAMSET1TMG30), t_pdn, t_xsr_dsm_x1024, refresh_to_x1_x32**: no formulas. **DERATEVAL**: LPDDR5 derating adders are literally "TBD".
11. **Controller native data width and MSTR0.data_bus_width.** The TRM never states MEMC_DRAM_DATA_WIDTH. 7.1 says "32-bit DDR data bus width for 2-channel interleaving" (suggesting 16 bits per channel/controller), but active_derate_byte is 4 bits wide and MRRDATA covers 64 DQ. If each DDRCTL is natively 16-bit, data_bus_width = 0; if natively 32-bit with a 16-bit DRAM, it must be 1 (half). This also changes the column/HIF mapping.
12. **HIF address definition** (AXI address → HIF address shift) is not given; needed to place ADDRMAP fields relative to system byte addresses.
13. **LPDDR5 column width and column bits 0..2**: not stated (see section 2). **Bank bit 3 in 16-bank mode**: no field named for it; relation between bank_b*, bg_b* and bank_org unspecified.
14. **Static-register rule vs. practice**: "static = only in reset" yet SWCTLSTATIC exists; which reset (core_ddrc_rstn asserted with presetn released, per step 14–16) and whether any static field is latched only at reset exit is not described.
15. **Refresh for LPDDR5**: whether t_pbr2pbr applies; RFSHMOD0 "tRFCmax" reference; no mention of LPDDR5 refresh-management (RFM) or of how refresh rate follows MR4 without derate_enable.
16. **ZQ**: t_zq_short_interval text speaks of LPDDR4; LPDDR5 background-ZQ vs command-based ZQ handling by the controller is not described. ZQCTL0.zq_resistor_shared must be 0 for LPDDR5 with no explanation of multi-rank ZQ.
17. **ODTMAP / DBICTL.dm_en for LPDDR5**: ODTMAP semantics with no ODT pin; dm_en refers to MR13[5] for both LPDDR4 and LPDDR5.
18. **MRR data layout** in MRRDATA0/1 (which byte lanes, per-rank behaviour with mr_rank = 0b11) and whether MRR is valid before read training.
19. **Frequency change with a single FREQ set**: the step-34 handshake changes the clock but says nothing about reprogramming FREQ0 timings or TMGCFG/MSTR2; group restrictions (section 4) make some fields unreachable live.
20. Minor text errors to keep in mind: DERATESTAT0 clear bit is in DERATECTL5; RANKCTL text refers to RANKCTL.diff_rank_*_gap (they are in RANKTMG0); DERATECTL1/2 refer to a non-existent MSTR0.device_config; SCHED0.lpddr5_opt_act_timing lists both values as 1'b0; ADDRMAP12 "Value After Reset 0xf0"; MSTR0.burst_rdwr "0x01000"; STAT.selfref_type "LPDDR54"; DFITMG4.dfi_twck_en_wr is titled "WCK Enable Read Timing".

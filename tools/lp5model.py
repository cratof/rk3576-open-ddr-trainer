#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""LPDDR5 timing model for the RK3576 memory controller (DDRCTL) and the command scheduler of its PHY.

calc(freq, bytemode) returns, for a WCK frequency in MHz (half the data rate) and a die width,
  R  the per-frequency controller registers and the PHY's SCHD_TIME_CON0..2, keyed by the TRM register name
     without the DDRCTL_ / DDRPHY_ prefix and the _FREQ0 suffix (`tools/trm.py show NAME` prints the fields),
  d  what else follows from the frequency: RL, WL, nWR, MR1, MR2, the clock ratio, the frequency band's PHY
     settings and WCK2CK synchronisation row, whether WCK is always on and whether the memory terminates.
tools/gen_point.py adds the PLL, PHY and mode register values and writes build/lp5_point.h from both.

Where the numbers come from:
- The formulas are the ones Rockchip's trainer ddr-v1.15 computes. research/blob/2-ctl-phy-config.md describes
  them; the comments here name its sections. The times in them (tRCD, tRAS and so on) carry their JEDEC names
  where they are used.
- BANDS: RL, WL, nWR and the tWCKENL values are those of the latency tables of JEDEC JESD209-5, as the memory
  datasheet restates them (research/lpddr5-params.md, sections 3.1 to 3.3). The MR1 column holds the values
  Rockchip's trainer uses, read from its data.
- PHY_FIELDS, WCK_SYNC and BOARD hold values Rockchip's trainer uses, read from its data.
The tables hold only what is used at the points this project supports: WCK:CK 2:1 up to 3200 Mbps and 4:1 from
there to 6400 Mbps, without data bus inversion and link ECC. Field names in the comments are the TRM's (Part 2,
7.4.3 DDRCTL, 7.4.6 DDRPHY).

The results are compared with register writes of the Rockchip trainer recorded on hardware, at five
frequencies and both die widths: python3 tools/gen_point.py check
To print the values of some points: python3 tools/lp5model.py [FREQ[x8] ...]    (default: 528 2736 2736x8)
"""
import collections, sys

# Settings of the PHY per frequency band: one column for WCK frequencies up to 533, 800, 1600 and 2133 MHz and
# one for everything above. The values are the ones Rockchip's trainer uses, read from its data (section 1.8 of
# the research note). A field is named after the register field it is written to (TRM names, without the ctrl_
# prefix); gen_point.py puts the fields into the registers.
PHY_BAND_MAX = (533, 800, 1600, 2133)           # WCK MHz; the last column is for everything above
PHY_FIELDS = (
    # up to MHz:       533  800  1600 2133 above
    ('half',           1,   1,   0,   0,   0),      # MDLL_CON0[0] ctrl_half: low-speed mode of the master DLL
    ('rodt_disable',   0,   0,   0,   0,   0),      # CAL_CON2[30]: 1 turns the PHY's read termination off
    ('gateadj',        0xa, 0xa, 0xa, 0xa, 0xa),    # CAL_CON2[23:20]: start of the read gate
    ('gateduradj',     3,   3,   5,   5,   5),      # CAL_CON2[27:24]: length of the read gate
    ('cmosrcv',        0,   0,   0,   0,   0),      # GNR_CON0[6]: CMOS receivers, for low speed
    ('shgate',         0,   0,   0,   0,   0),      # CAL_CON2[29]: 1 shortens the gate signal
    ('rpre_opt',       0,   0,   0,   1,   1),      # CAL_CON2[31] and MR10 OP[5:4]: read preamble, 1 = 2 tWCK
                                                    # static + 2 tWCK toggling
    ('twpre',          0,   0,   0,   0,   0),      # GNR_CON0[15]: write preamble length
    ('pulld_dqs',      0,   0,   0,   0,   0),      # ORed into LP_CON0 (its low bits are ctrl_pulld_dqs)
    # readadj and readduradj: start and length of the PHY's read termination window. readadj is in sign and
    # magnitude (bit 3 = subtract). Both also enter the read/write turnaround, see calc()
    ('readadj',        0xc, 0xc, 0xc, 0xc, 0xb),    # CAL_CON2[15:12]
    ('readduradj',     5,   5,   7,   7,   7),      # CAL_CON2[19:16]
    ('dfdqs',          0,   0,   0,   1,   1),      # GNR_CON0[26]: differential DQS receiver
    ('auto_dqs_clean', 0,   0,   0,   1,   1),      # CAL_CON3[11]
    ('testircv',       0,   0,   0,   3,   3),      # TESTIRCV_CON0[3:0], [7:4]: receiver test mode of both DQS
    ('dll_2x',         1,   1,   1,   0,   0),      # CLKMODE_CON[4] ctrl_phy_dll_2x: the DLL runs from the 2x clock
    ('rpost_opt',      0,   0,   0,   2,   2),      # CAL_CON1[15:14] and MR10 OP[7:6]: read postamble, 0 = 0.5 tWCK,
                                                    # 1 = 2.5, 2 = 4.5
    ('rdqs_pst_mode',  0,   0,   0,   1,   1),      # MR10 OP[0]: RDQS postamble mode
)
PhyRec = collections.namedtuple('PhyRec', [f[0] for f in PHY_FIELDS])
PHY_REC = [PhyRec(*(f[1 + band] for f in PHY_FIELDS)) for band in range(len(PHY_BAND_MAX) + 1)]

# Board parameters that enter the timing: from which frequency on the memory terminates DQ, and with what. They
# are the values Rockchip's trainer uses on the 8 GB board, read from the LPDDR5 parameter block of its build
# for that board (section 1.7 of the research note). The register values that belong to the same two
# termination settings are BOARD_NO_ODT and BOARD_ODT in gen_point.py: a port to a board with other termination
# changes both places.
BOARD = dict(
    odt_above=800,              # the memory's termination is on above this WCK frequency in MHz
    dq_odt_ohm=40,              # the memory's DQ termination when it is on
)

# The WCK postamble, the same at every point: the code of MR10 OP[3:2], 2 = 6.5 tWCK. It enters the timing
# here, and gen_point.py puts it into MR10.
WCK_PST = 2

# WCK2CK synchronisation per data rate: the first row whose limit in Mbps is not below the data rate. The other
# columns are the fields of the PHY's WCK2CKSYNC_CON1 (TRM names without ctrl_). The values are the ones
# Rockchip's trainer uses, read from its data (section 2.3 of the research note): those for WCK:CK 2:1 up to
# 3200 Mbps and those for 4:1 above. The fifth limit is 2667 Mbps, where the latency bands below have 2750.
# rwck_adj = 0 means that WCK runs all the time (MR18 OP[4], MSTR4.wck_on), which makes the other values
# irrelevant. That is the case up to 1067 Mbps, the rates for which the TRM wants WCK always on during the PHY's
# training (7.6.5).
WckRow = collections.namedtuple('WckRow', 'limit rwck_adj rwckdur_adj wck_adj wckdur_adj wck2ck_static')
WCK_SYNC = [WckRow(*r) for r in (
    (533, 0x0, 0x0, 0x0, 0x0, 0x1),             # WCK:CK 2:1
    (1067, 0x0, 0x0, 0x0, 0x0, 0x2),
    (1600, 0x10, 0x26, 0x8, 0x1e, 0x2),
    (2133, 0x10, 0x2e, 0x8, 0x20, 0x3),
    (2667, 0x14, 0x30, 0x8, 0x20, 0x4),
    (3200, 0x14, 0x38, 0x8, 0x24, 0x4),
    (3733, 0x5, 0x3c, 0x2, 0x28, 0x3),          # WCK:CK 4:1
    (4267, 0x6, 0x44, 0x2, 0x28, 0x3),
    (4800, 0x6, 0x48, 0x2, 0x2c, 0x3),
    (5500, 0x6, 0x4c, 0x2, 0x30, 0x4),
    (6000, 0x7, 0x54, 0x2, 0x34, 0x4),
    (6400, 0x7, 0x58, 0x2, 0x34, 0x4),
)]
MAX_FREQ = WCK_SYNC[-1].limit // 2              # 3200 MHz: the tables end at 6400 Mbps

# LPDDR5 latencies per data rate band: the first band whose limit in Mbps is not below the data rate. The
# number of a band, 0 to 11, is its code in MR2: OP[3:0] for RL and nRBTP, OP[7:4] for nWR. Bands 0 to 5 are
# used with WCK:CK 2:1 and bands 6 to 11 with 4:1, and the values are in CK cycles of that ratio. A pair is for
# 16-bit dies and for byte-mode dies, in this order.
#   rl          RL: RL set 0 for 16-bit dies, RL set 1 for byte-mode dies (both without data bus inversion)
#   wl          WL, set A
#   nwr         nWR
#   wckenl_rd   tWCKENL_RD, for the same two RL sets
#   wckenl_wr   tWCKENL_WR, for WL set A
#   wckenl_fs   tWCKENL_FS
#   mr1         the value of MR1; OP[7:4] is the WL code
# All but mr1 are the values of JEDEC JESD209-5, as the memory datasheet restates them (research/lpddr5-params.md,
# section 3). mr1 is what Rockchip's trainer uses, read from its data (section 2.1 of the research note). In
# the bands 1, 4, 7 and 11 its WL code is that of the band below, which has the same WL, and not the number of
# the band as in the JEDEC table: at the detection point (1056 Mbps) MR1 is 0x00 and not 0x10.
Band = collections.namedtuple('Band', 'limit rl wl nwr wckenl_rd wckenl_wr wckenl_fs mr1')
BANDS = [Band(*r) for r in (
    # Mbps  RL        WL  nWR       tWCKENL_RD _WR _FS MR1
    (533,   (6, 6),   4,  (5, 5),   (0, 0),    1,  0,  0x00),       # WCK:CK 2:1
    (1067,  (8, 8),   4,  (10, 10), (0, 0),    0,  0,  0x00),
    (1600,  (10, 10), 6,  (14, 15), (1, 1),    1,  1,  0x20),
    (2133,  (12, 14), 8,  (19, 20), (2, 4),    2,  1,  0x30),
    (2750,  (16, 16), 8,  (24, 25), (3, 3),    1,  1,  0x30),
    (3200,  (18, 20), 10, (28, 29), (5, 7),    3,  2,  0x50),
    (3733,  (10, 11), 6,  (16, 17), (3, 4),    2,  1,  0x60),       # WCK:CK 4:1
    (4267,  (12, 13), 6,  (19, 20), (4, 5),    2,  1,  0x60),
    (4800,  (13, 14), 7,  (21, 22), (5, 6),    3,  2,  0x80),
    (5500,  (15, 16), 8,  (24, 25), (6, 7),    3,  2,  0x90),
    (6000,  (16, 17), 9,  (26, 28), (6, 7),    4,  2,  0xa0),
    (6400,  (17, 18), 9,  (28, 29), (7, 8),    4,  2,  0xa0),
)]


def calc(freq, bytemode):
    """Timing registers of one operating point: (R, d) as described at the top of the file.

    freq      WCK frequency in MHz, 2..3200
    bytemode  1 for byte-mode dies (two 8-bit dies per 16 data lines), 0 for 16-bit dies

    The model covers what src/lp5init.c sets the controller up for: no data bus inversion, no link ECC, burst
    length 16, per-bank refresh and temperature derating, 16 banks with WCK:CK 2:1 and four banks in four bank
    groups with 4:1, no non-target ODT.
    The refresh timings are those of the largest density class (tRFCab 380 ns), because these registers are
    computed before the size of the memory is known; set_refresh() in src/train.c writes the refresh registers
    for the detected size afterwards.
    """
    if not 2 <= freq <= MAX_FREQ:
        raise ValueError('WCK frequency %s MHz is outside 2..%d MHz' % (freq, MAX_FREQ))
    rate = 2 * freq                                             # data rate in Mbps

    # ---- What the frequency band decides
    rec = PHY_REC[sum(freq > m for m in PHY_BAND_MAX)]
    odt_en = freq > BOARD['odt_above']
    dq_odt = BOARD['dq_odt_ohm'] if odt_en else 0
    rdqs_pst = rec.rpost_opt                                    # RDQS postamble code, MR10 OP[7:6]
    # WCK:CK ratio and bank organisation go together: 2:1 with 16 banks (MR3 OP[4:3] = 2) up to 1600 MHz,
    # above that 4:1 with 4 banks in 4 bank groups ("BG mode", MR3 OP[4:3] = 0)
    ckr = 2 if freq <= 1600 else 4
    bank16 = ckr == 2
    wck_row = next(r for r in WCK_SYNC if rate <= r.limit)
    wck_on = 1 if wck_row.rwck_adj == 0 else 0                  # WCK always on
    ck = freq // ckr                                            # CK frequency in MHz

    def cyc(ns, part=0):
        """ns nanoseconds in CK cycles, rounded up. part adds a fraction of a nanosecond in integers: ck // 2
        for 0.5 ns, ck // 4 for 0.25 ns."""
        return (ns * ck + part + 999) // 1000
    c75 = cyc(7, ck // 2)                                       # 7.5 ns

    # ---- Latencies from the table
    code = next(k for k, b in enumerate(BANDS) if rate <= b.limit)      # 0..5 with WCK:CK 2:1, 6..11 with 4:1
    band = BANDS[code]
    die = 1 if bytemode else 0
    RL, WL, nWR = band.rl[die], band.wl, band.nwr[die]
    wckenl_rd, wckenl_wr, wckenl_fs = band.wckenl_rd[die], band.wckenl_wr, band.wckenl_fs
    d = dict(RL=RL, WL=WL, nWR=nWR, MR1=band.mr1, MR2=code << 4 | code,
             ckr=ckr, bank16=bank16, wck_on=wck_on, odt_en=odt_en, rec=rec, wck_row=wck_row)

    # ---- Burst length 16 in CK cycles: the JEDEC terms BL/n, BL/n_min and BL/n_max. BL/n and BL/n_max are 4
    # in both modes (bl); BL/n_min (bl_min) is smaller in BG mode only.
    bl = 4
    if bank16:
        bl_min, tccd_s = 4, 0
    else:
        bl_min, tccd_s = 2, 2

    # ---- Preamble and postamble terms in CK cycles
    if ckr == 2:
        nrbtp = max(c75, 4) - 4
        rdqs_pst_ck = rdqs_pst                                  # RD(tRPST/tCK)
        wck_pst_ck = WCK_PST + 1
        tmrr = 8
        # three terms of the rank-to-rank gaps, named after what they depend on (no JEDEC names known)
        gap_rdqs_pst = rdqs_pst
        gap_rd = 4 if rdqs_pst == 3 else 2
        gap_wck_pst = WCK_PST + 1
    else:
        nrbtp = max(c75, 2) - 2
        rdqs_pst_ck = 1 if rdqs_pst == 2 else 0
        wck_pst_ck = 1 if WCK_PST else 0
        tmrr = 4
        gap_rdqs_pst = 1 if rdqs_pst else 0
        gap_rd = (1 if rdqs_pst == 3 else 0) + 1
        gap_wck_pst = 2 if WCK_PST == 2 else 1
    rd2pre = bl_min + nrbtp

    # ---- Core timings (JEDEC name and time; a minimum in cycles where JEDEC gives one)
    trefi = 3900 * ck // 1000                                   # tREFI 3.9 us, rounded down
    rfcab, pbr2pbr = 380, 90                                    # tRFCab and tpbR2pbR in ns, largest density class
    tpbr2act = c75                                              # tpbR2act 7.5 ns
    trcd = trp = max(cyc(18), 2)                                # tRCD, tRPpb 18 ns
    trpab = max(cyc(21), 2)                                     # tRPab 21 ns
    tras_max = min(70200 * ck // 1000, 9 * trefi)               # tRAS(max) 70.2 us
    tras = max(cyc(42), 3)                                      # tRAS(min) 42 ns
    trc = trp + tras
    trc_ab = trpab + tras
    twr = max(cyc(36 if bytemode else 34), 3)                   # tWR 34 ns, byte mode 36 ns
    trrd = max(cyc(5), 2)                                       # tRRD 5 ns
    tfaw = cyc(20)                                              # tFAW 20 ns
    twtr = max(cyc(14 if bytemode else 12), 4)                  # tWTR (16 banks) or tWTR_L (BG): 12 ns, byte mode 14 ns
    twtr_s = max(cyc(8 if bytemode and not bank16 else 6, ck // 4), 4)   # tWTR_S 6.25 ns, byte mode in BG mode 8.25 ns
    tmrw = max(cyc(10), 5)                                      # tMRW 10 ns
    tmrd = max(cyc(14), 5)                                      # tMRD 14 ns
    tcspd = cyc(10) + 1                                         # tCSPD 10 ns + 1 CK
    txsr = max(c75, 2) + cyc(rfcab)                             # tXSR = tRFCab + 7.5 ns
    tsr = max(cyc(15), 2)                                       # tSR 15 ns
    tcslck = max(cyc(5), 3)                                     # tCSLCK 5 ns
    txp = max(cyc(7), 3)                                        # tXP 7 ns
    tcsh = cyc(3)                                               # tCSH 3 ns
    wckdqo = (ck * (19 if rate <= 3200 else 16) + 9999) // 10000    # tWCK2DQO(max) 1.9 ns, 1.6 ns above 3200 Mbps
    tpdn = cyc(10) + 1                                          # shortest deep sleep, 10 ns + 1 CK
    t200us = cyc(200000)                                        # deep sleep exit to self-refresh exit, 200 us
    tzq = cyc(3000)                                             # tZQCAL: 3 us (the Rockchip trainer's value)
    tzqlat = max(cyc(30), 4)                                    # tZQLAT 30 ns

    # ---- ODT latencies of the memory
    odton_rd = (ck + ck // 2) // 1000                           # tODTon(min) 1.5 ns, rounded down
    odtoff_ru = cyc(3, ck // 2)                                 # tODToff(max) 3.5 ns
    if ckr == 4: odtlon = WL - (2 if rate <= 3733 else 3)
    else:        odtlon = WL - (1 if rate <= 533 else 2 if rate <= 1600 else 3 if rate <= 2750 else 4)
    odtloff = WL + (5 if bank16 else 3)

    # ---- Read to write on the same rank (TRM DRAMSET1TMG2.rd2wr; the two forms are for DQ ODT on and off)
    if dq_odt:
        rd2wr = RL + bl + wckdqo + rdqs_pst_ck - odtlon - odton_rd + 1
    else:
        rd2wr = RL + bl + wckdqo - WL
    rd2wr_s = rd2wr + bl_min - bl

    # ---- Gaps between accesses to different ranks (section 3.4)
    if wck_on:
        rd_gap = 4 // ckr + gap_rd + bl_min + 1
        if dq_odt:
            wr_gap = odtloff + odtoff_ru - odtlon
            rd2wr_dr = RL + wckdqo - (odtlon + odton_rd) + 1
            wr2rd_dr = odtloff + odtoff_ru - RL
        else:
            wr_gap = bl_min + 1
            rd2wr_dr = wckdqo - WL + bl_min + RL + gap_rdqs_pst
            wr2rd_dr = 1 - RL + bl_min + WL
    else:
        rd_end = bl + RL + gap_wck_pst
        wr_end = bl + WL + (max(odtoff_ru, gap_wck_pst) if dq_odt else gap_wck_pst)
        rd_gap = rd_end - wckenl_rd
        wr_gap = wr_end - wckenl_wr
        rd2wr_dr = rd_end - (min(odtlon + odton_rd, wckenl_wr) if dq_odt else wckenl_wr)
        wr2rd_dr = wr_end - wckenl_rd
    # What the PHY's read path adds: its read termination window (readadj, readduradj) must be over before a
    # write and must not start during one. These two bound the read/write turnaround from below.
    adj = rec.readadj
    if adj > 7:
        adj = -(adj & 7)                                        # sign and magnitude: 0xc is -4
    x = rec.readduradj + adj + 7
    if ckr == 2:
        g = x >> 1
        h = -((2 - adj) // 2) if adj < 0 else 0
    else:
        g = x >> 2
        h = -((6 - adj) // 4) if adj < 0 else 0
    phy_rd2wr = g - WL + RL + bl
    phy_wr2rd = max(WL + bl_min - RL + 1 - h, 0)

    # ---- Controller registers, in the field layout of the TRM (highest field first)
    R = {}
    R['TMGCFG'] = 0 if ckr == 2 else 1                          # frequency_ratio: 0 = 1:1:2, 1 = 1:1:4
    # wr2pre | t_faw | t_ras_max (in 1024 CK) | t_ras_min
    R['DRAMSET1TMG0'] = (WL + bl_min + twr + 1) << 24 | tfaw << 16 | (tras_max >> 10) << 8 | tras
    # t_xp | rd2pre | t_rc
    R['DRAMSET1TMG1'] = txp << 16 | rd2pre << 8 | trc
    # write_latency | read_latency | rd2wr | wr2rd
    R['DRAMSET1TMG2'] = WL << 24 | RL << 16 | max(rd2wr, phy_rd2wr) << 8 | (WL + bl + twtr)
    # t_mr | rd2mr | wr2mr
    m = max(c75, 4)
    R['DRAMSET1TMG3'] = tmrd << 16 | (RL + wckdqo + bl + nrbtp + m) << 8 | (m + twr + bl + WL)
    # t_rcd | t_ccd | t_rrd | t_rp
    R['DRAMSET1TMG4'] = trcd << 24 | bl << 16 | trrd << 8 | trp
    # t_cksrx (tCKCSH, at least 8) | t_cksre (tCSLCK) | t_ckesr (tSR) | t_cke (tCSPD)
    R['DRAMSET1TMG5'] = 8 << 24 | tcslck << 16 | tsr << 8 | tcspd
    R['DRAMSET1TMG6'] = txp + 2                                 # t_ckcsx
    R['DRAMSET1TMG7'] = tcsh                                    # t_csh
    # t_ccd_s | t_rrd_s (4, its reset value) | wr2rd_s
    R['DRAMSET1TMG9'] = tccd_s << 16 | 0x400 | (WL + bl_min + twtr_s)
    # odtloff | t_ccd_mw | t_ppd (2)
    R['DRAMSET1TMG13'] = odtloff << 24 | (bl * 4) << 16 | 2
    # t_osco (8) | t_xsr
    R['DRAMSET1TMG14'] = 0x80000 | txsr
    # t_xsr_dsm_x1024 | t_pdn
    R['DRAMSET1TMG23'] = (((t200us + 0x3ff) >> 10) + 1) << 16 | tpdn
    # bank_org (2 = 16 banks, 0 = BG) | rd2wr_s | max_rd_sync | max_wr_sync
    R['DRAMSET1TMG24'] = (2 if bank16 else 0) << 24 | max(rd2wr_s, phy_rd2wr) << 16 | (bl + RL + wck_pst_ck) << 8 | (bl + WL + wck_pst_ck)
    # wra2pre | rda2pre
    R['DRAMSET1TMG25'] = (bl_min + WL + nWR + 1) << 8 | (bl_min + nrbtp)
    # t_refi_x1_sel | refresh_margin | refresh_to_x1_x32 (0x10) | t_refi_x1_x32: per-bank refresh comes eight
    # times as often, counted in single CK cycles. The margin is the form for temperature derating
    t = trefi >> 3
    margin = (t + 0xff) >> 8
    if margin:
        margin -= 1
    R['RFSHSET1TMG0'] = 0x80100000 | min(margin, 2) << 24 | t
    R['RFSHSET1TMG1'] = cyc(rfcab)                              # t_rfc_min
    R['RFSHSET1TMG2'] = tpbr2act << 24 | cyc(pbr2pbr) << 16     # t_pbr2act | t_pbr2pbr
    # dfi_t_ctrl_delay (7) | dfi_t_rddata_en | dfi_tphy_wrdata | dfi_tphy_wrlat, the last three in cycles of the
    # data clock (WCK), ckr of them per CK
    R['DFITMG0'] = 0x07000000 | (ckr * RL) << 16 | ckr << 8 | (ckr * WL - 2)
    R['DFITMG2'] = 2 << 8 | (WL - 2)                            # dfi_tphy_rdcslat | dfi_tphy_wrcslat
    # dfi_twck_en_rd | dfi_twck_en_wr | dfi_twck_en_fs | dfi_twck_dis (0), in WCK cycles too
    R['DFITMG4'] = (ckr * wckenl_rd) << 24 | (ckr * wckenl_wr) << 16 | (ckr * wckenl_fs) << 8
    # t_zq_short_nop (tZQLAT) | t_zq_long_nop (tZQCAL + 10)
    R['ZQSET1TMG0'] = tzqlat << 16 | (tzq + 10)
    # Derated timings: 1.875 ns more for tRCD, tRAS, tRP and tRRD and 3.75 ns more for tRC. These two additions
    # are converted with the WCK frequency, not the CK frequency: the values the Rockchip trainer writes.
    extra = (freq + 999 + (freq * 7 >> 3)) // 1000
    # derated_t_rcd | derated_t_ras_min | derated_t_rp | derated_t_rrd
    R['DERATEVAL0'] = (trcd + extra) << 24 | (tras + extra) << 16 | (trpab + extra) << 8 | (trrd + extra)
    R['DERATEVAL1'] = (3 * freq + 999 + (3 * freq >> 2)) // 1000 + trc_ab     # derated_t_rc
    R['DERATEINT'] = freq * 167000                              # mr4_read_interval: 167 ms of WCK cycles
    R['RANKTMG0'] = (wr_gap - 1) << 8 | (rd_gap - 1)            # diff_rank_wr_gap | diff_rank_rd_gap
    # rd2wr_dr | wr2rd_dr
    R['RANKTMG1'] = max(rd2wr, rd2wr_dr, phy_rd2wr) << 8 | max(wr2rd_dr, phy_wr2rd)

    # ---- Command timing of the PHY's own scheduler (section 4.3)
    # tMRW | tMRR | phy_t_rddata_en | WL. The TRM's guide (7.6.5) sets phy_t_rddata_en to 6; the Rockchip trainer
    # writes 6.117 ns in CK cycles, which is 2 at 528 MHz and 5 at 2736 MHz
    R['SCHD_TIME_CON0'] = tmrw << 18 | tmrr << 14 | cyc(6, ck * 117 // 1000) << 6 | WL
    # tNOP (6) | tWTR (0x1f) | tRCD | tRTP | tCCD. The TRM's guide (7.6.5) gives tCCD = 8 for LPDDR5; the
    # Rockchip trainer writes BL/n = 4 at every point
    R['SCHD_TIME_CON1'] = 0x67c00000 | trcd << 14 | rd2pre << 8 | bl
    # tURTW (0x1e) | tRP | tMRD
    R['SCHD_TIME_CON2'] = 0x03c00000 | trpab << 13 | tmrd << 6
    return R, d


def main():
    points = []
    for a in sys.argv[1:] or ['528', '2736', '2736x8']:
        num = a[:-2] if a.endswith(('x8', 'X8')) else a
        if not num.isdigit() or not 2 <= int(num) <= MAX_FREQ:
            raise SystemExit('lp5model.py: %s is not a point: give the WCK frequency in MHz, 2..%d, with x8 for\n'
                             'byte-mode dies, for example: python3 tools/lp5model.py 528 2736 2736x8' % (a, MAX_FREQ))
        points.append((int(num), 1 if num != a else 0))
    res = [calc(f, bm) for f, bm in points]
    row = lambda name, cells: print('%-16s' % name + ''.join('%14s' % c for c in cells))
    row('WCK MHz, die', ['%d %s' % (f, 'x8' if bm else 'x16') for f, bm in points])
    for k in ('RL', 'WL', 'nWR'):
        row(k, [d[k] for R, d in res])
    for k in ('MR1', 'MR2'):
        row(k, ['%02x' % d[k] for R, d in res])
    for k in res[0][0]:
        row(k, ['%08x' % R[k] for R, d in res])


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Generate build/lp5_point.h: the register values of the operating points, for src/lp5init.c and src/train.c.

  gen_point.py OUT.h FREQ [--untested]   write the header; FREQ is the WCK frequency in MHz (half the data rate)
  gen_point.py check                     compare the computed values with what Rockchip's trainer wrote on
                                         hardware; exit status 1 on a mismatch. The Makefile runs it before
                                         every build.

The header holds three points: [0] the detection point, 528 MHz with the latencies of 16-bit dies, [1] FREQ for
16-bit dies and [2] FREQ for byte-mode dies. The C code selects one at run time through the pointer `pt`; PT_x
reads value x of it.

Controller timings, latencies and the PHY's scheduler timings come from the model in tools/lp5model.py. This
file adds the PLL dividers, the PHY settings, the mode registers and the board's drive, termination and vref
values (BOARD_NO_ODT and BOARD_ODT).

FREQ must be a frequency the DDR PLL makes exactly (see pll()), not above 3200 MHz, and one the training code
in src/train.c is written for: up to 532 MHz, or 1600 MHz and above. Only 528 and 2736 MHz have run on
hardware; any other frequency gets a note saying so. A frequency from 533 to 1599 MHz is generated only with
--untested, or with POINT_UNTESTED=1 in the environment, which is how it passes through make:
make POINT=1320 POINT_UNTESTED=1.
"""
import os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import lp5model

DETECT_FREQ = 528               # the point the memory is detected at; the Rockchip trainer starts there too
TESTED = (528, 2736)            # the operating points that have run on hardware
# src/train.c selects its training steps by frequency. Up to TRAIN_LOW_MAX (its FREQ_WR_LOW_MAX) they are the
# steps of 528 MHz, from TRAIN_HIGH_MIN (its FREQ_PRBS_MIN) on those of 2736 MHz; refusal() has the rest.
TRAIN_LOW_MAX = 532
TRAIN_HIGH_MIN = 1600

# Per-frequency controller registers in the order they are written: (offset in the frequency set, TRM name
# without DDRCTL_ and _FREQ0). The values come from lp5model.calc() or, for six of them, from CTL_FIXED.
CTL_FREQ = [
    (0xd00, 'TMGCFG'), (0x000, 'DRAMSET1TMG0'), (0x018, 'DRAMSET1TMG6'), (0x600, 'RFSHSET1TMG0'),
    (0x604, 'RFSHSET1TMG1'), (0xb80, 'HWLPTMG0'), (0x588, 'DFITMG2'), (0x5a4, 'DFILPTMG1'), (0x5a8, 'DFIUPDTMG0'),
    (0xb04, 'DERATEVAL0'), (0xb08, 'DERATEVAL1'), (0xb00, 'DERATEINT'), (0xd04, 'RANKTMG0'),
    (0x004, 'DRAMSET1TMG1'), (0x008, 'DRAMSET1TMG2'), (0xd08, 'RANKTMG1'), (0x00c, 'DRAMSET1TMG3'),
    (0x010, 'DRAMSET1TMG4'), (0x014, 'DRAMSET1TMG5'), (0x01c, 'DRAMSET1TMG7'), (0x024, 'DRAMSET1TMG9'),
    (0x030, 'DRAMSET1TMG12'), (0x034, 'DRAMSET1TMG13'), (0x038, 'DRAMSET1TMG14'), (0x05c, 'DRAMSET1TMG23'),
    (0x060, 'DRAMSET1TMG24'), (0x064, 'DRAMSET1TMG25'), (0x078, 'DRAMSET1TMG30'), (0x608, 'RFSHSET1TMG2'),
    (0x580, 'DFITMG0'), (0x590, 'DFITMG4'), (0x800, 'ZQSET1TMG0'), (0xd0c, 'PWRTMG'),
]

# Controller registers with the same value at every point: what the Rockchip trainer writes at 528 and at
# 2736 MHz (research/blob/2-ctl-phy-config.md, section 3.3).
CTL_FIXED = dict(
    # hw_lp_idle_x32 = 2: after 64 CK without a command the controller signals that its clock may be stopped.
    # The TRM's field description calls 1, 2 and 3 illegal in 1:4 mode, which is the mode of every point above
    # 1600 MHz. The Rockchip trainer writes 2 there all the same, and no other value was tried.
    HWLPTMG0=0x00020000,
    DFILPTMG1=0x00000801,       # dfi_tlp_resp = 8, dfi_lp_wakeup_data = 1 (2 DFI cycles)
    DFIUPDTMG0=0x00500003,      # dfi_t_ctrlup_max = 0x50, dfi_t_ctrlup_min = 3
    DRAMSET1TMG12=0x00030000,   # t_cmdcke = 3 CK, the larger of tESPD and tCMDPD
    DRAMSET1TMG30=0x000c0c15,   # mrr2mrw = 12, mrr2wr = 12, mrr2rd = 21 CK; not scaled with the frequency
    PWRTMG=0x0000000d,          # powerdown_to_x32 = 13, selfref_to_x32 = 0
)

# Board settings while the memory's DQ, CA and WCK termination is off: up to 800 MHz (lp5model.BOARD has that
# limit). The PHY's own 40 ohm read termination is on at every point. These are the values the Rockchip trainer
# writes on the 8 GB board (traces/blob-v1.15-writes-full.txt, lines 1106-1113 and 1330-1375); how it derives
# them from drive strengths, resistances and vref levels is in research/blob/2-ctl-phy-config.md, section 4.4.
# In short: drive strength 30 ohm (code 7) for CA (ZQ_CON0), CK and DQ (ZQ_CON3), PHY termination 40 ohm (code 6,
# ZQ_CON6), PHY vref 24.1 % of VDDQ (table index 16) for DQ (ZQ_CON9) and DQS (TESTILP5_DQS).
BOARD_NO_ODT = dict(
    ZQ_CON0=0x7f807404, ZQ_CON3=0x003f3f3f, ZQ_CON5=0x073f003f, ZQ_CON6=0x00003131, ZQ_CON9=0x00001010,
    # Not a ZQ value: CAL_CON2's reset value 0x42001300 with ctrl_rodt_disable cleared, which enables the PHY's
    # read termination. src/lp5init.c writes it together with the ZQ registers; PT_CAL_CON2 replaces it later.
    CAL_CON2_ZQ=0x02001300,
    TESTILP5_DQS=0x000141e0,
    PDDS=6,                     # MR3 OP[2:0]: the memory's pull-down drive strength, 40 ohm
    MR11=0x00,                  # DQ and CA termination off
    VREF_CA=0x50, VREF_DQ=0x50, # MR12 and MR14/MR15: 50 % of VDDQ (10 % + 0.5 % x code)
    MR17=0x16,                  # OP[2:0] SoC ODT code 6 (40 ohm); OP[4] ODTD-CS: no CS termination (the Rockchip
                                # trainer sets it whenever the CA termination is off)
    MR41=0x00,                  # no non-target ODT
)

# The same with termination on, above 800 MHz (trace lines 2165-2172 and 2447-2495): memory DQ ODT 40 ohm and
# CA ODT 80 ohm (MR11), CA vref 36 %, DQ vref 25 %, WCK ODT 80 ohm (MR18 OP[2:0] = 3), which is the value for
# two ranks; mr18() in src/lp5init.c makes it 40 ohm for one. No bit 4 in MR17, since CA is terminated, and bit 7
# for byte-mode dies (phy_point() removes it for 16-bit dies). The PHY's values are the same as without.
BOARD_ODT = dict(BOARD_NO_ODT, MR11=0x36, VREF_CA=0x34, VREF_DQ=0x1e, MR17=0x86, WCK_ODT=3)


def phy_point(freq, bytemode, d):
    """PHY, mode register and controller set-up values of a point. d is the second result of lp5model.calc()."""
    B = BOARD_ODT if d['odt_en'] else BOARD_NO_ODT
    ckr, wck_on, rec, wck = d['ckr'], d['wck_on'], d['rec'], d['wck_row']
    bl = 4                                              # burst length 16: the PHY takes it as 4 at both clock ratios
    P = {}
    # ctrl_phy_clk_2x and ctrl_phy_mode 2 (MC:CK:WCK = 1:1:2) or 4 (1:1:4), plus ctrl_phy_dll_2x from the band's
    # record. The TRM allows dll_2x only in mode 4; the Rockchip trainer sets it in mode 2 (0x1a at 528 MHz).
    P['CLKMODE'] = (0x0a if ckr == 2 else 0x0c) | rec.dll_2x << 4
    P['MSTR4'] = wck_on                                 # controller: WCK always on
    P['CKR'] = ckr
    # The memory is initialised with the PLL bypassed: 24 MHz stands in for FREQ, so the cycle counts of the
    # operating point are divided by FREQ / 24, as the Rockchip trainer does. This takes CK as 24 MHz / ckr. If
    # the PLL's output is twice WCK, as its formula suggests (see pll()), CK is half of that during the
    # initialisation and the waits are twice as long; not measured.
    ck = freq // ckr
    div = freq // 24
    # INITTMG0: post_cke_x1024 = 2 | pre_cke_x1024 for 2 ms; INITTMG1: dram_rstn_x1024 for 200 us
    P['INITTMG0'] = 2 << 16 | (((2000 * ck // div) + 0x3ff) >> 10) + 1
    P['INITTMG1'] = ((((200 * ck // div) + 0x3ff) >> 10) + 1) << 16

    # Mode registers (bit meanings: research/lpddr5-params.md)
    P['MR3'] = (0x10 if d['bank16'] else 0) | B['PDDS']             # OP[4:3] = 2: 16 banks, 0: 4 banks in 4 groups
    # OP[3:2] WCK postamble, OP[5:4] RDQS preamble, OP[7:6] RDQS postamble, OP[0] RDQS postamble mode
    P['MR10'] = lp5model.WCK_PST << 2 | rec.rpre_opt << 4 | rec.rpost_opt << 6 | rec.rdqs_pst_mode
    P['MR11'] = B['MR11']
    P['MR12'] = B['VREF_CA']
    P['MR13'] = 0x50                                    # OP[6] CBT mode 2, OP[4] DMI mode 2: as the Rockchip trainer
                                                        # writes it; why it selects them is not known
    P['MR14'] = P['MR15'] = B['VREF_DQ']
    P['MR16'] = 0                                       # frequency set point 0, VRCG off
    P['MR17_R0'] = B['MR17']
    P['MR17_R1'] = B['MR17'] | 0x28                     # rank 1: OP[3] ODTD-CK and OP[5] ODTD-CA, it does not
                                                        # terminate CK and CA
    if not bytemode:                                    # OP[7:6] exist only in byte mode, where they stop one of
        P['MR17_R0'] &= 0x3f                            # the two dies from terminating CA, CS and CK; the Rockchip
        P['MR17_R1'] &= 0x3f                            # trainer leaves them clear on 16-bit dies
    # OP[7] CKR 2:1, OP[4] WCK always on, OP[3] WCK high-frequency mode above 3200 Mbps, OP[2:0] WCK ODT
    P['MR18'] = (0x80 if ckr == 2 else 0) | (8 if 2 * freq > 3200 else 0) | (0x10 if wck_on else 0) | B.get('WCK_ODT', 0)
    P['MR20'] = 0x02                                    # OP[1:0] = 2: RDQS_t and RDQS_c (differential)
    P['MR25'] = 0xb0                                    # OP[7] optimized refresh; OP[5] and OP[4]: a rank on these
                                                        # CA and CK lines terminates (as the Rockchip trainer writes it)
    P['MR41'] = B['MR41']
    P['BYTEMODE'] = bytemode

    # PHY (field names: TRM 7.4.6)
    # The value GNR_CON0 gets in the PHY's reset sequence, before the clock mode takes effect: its reset value
    # 0x44005011 with ctrl_ddr_mode = 2 (LPDDR5) and wdqs_oen_mode = 1
    P['GNR_CON0_RESET'] = 0x46085011
    # 0x42081000: ctrl_upd_time 1, ctrl_ddr_mode 2, wdqs_oen_mode 1, fixed burst length 16 (ctrl_otf_bl 0,
    # ctrl_bstlen 0x10); then ctrl_dfdqs, ctrl_twpre and ctrl_cmosrcv from the band's record, and
    # ctrl_rdlat_rank0 = RL
    P['GNR_CON0'] = 0x42081000 | rec.dfdqs << 26 | rec.twpre << 15 | rec.cmosrcv << 6 | d['RL']
    P['RANK1_CON0'] = 0x00020800 | d['RL']              # reset value (the two dvfs rdlat fields) with ctrl_rdlat_rank1 = RL
    P['DVFS_CON'] = 0x2000 | freq                       # per_dvfs_train_disable | freq_train: the frequency in MHz
    P['MDLL_CON0'] = 0x2002ef7e | rec.half              # reset value with ctrl_force = 0x2ef; ctrl_half
    # TRM reset value; LP5_16bank_mode. freq_offset_en (bit 23) keeps its reset value 1 in every write of the
    # Rockchip trainer, although the TRM's field text wants 0 while the DLL is off, as it is during the DFI
    # initialisation at 24 MHz.
    P['CAL_CON0'] = 0x789606c0 | d['bank16'] << 15
    P['CAL_CON1'] = 0x20142001 | rec.rpost_opt << 14    # TRM reset value; ctrl_rpost_opt: read postamble
    # ctrl_rpre_opt | ctrl_rodt_disable | ctrl_shgate | ctrl_gateduradj | ctrl_gateadj | ctrl_readduradj |
    # ctrl_readadj. With auto_dqs_clean the TRM asks for gateduradj = 1 and gateadj = 9 or 0; the Rockchip
    # trainer's records have 5 and 10 at the points that set auto_dqs_clean.
    P['CAL_CON2'] = (rec.rpre_opt << 31 | rec.rodt_disable << 30 | rec.shgate << 29 | rec.gateduradj << 24 |
                     rec.gateadj << 20 | rec.readduradj << 16 | rec.readadj << 12)
    P['CAL_CON3'] = 0xfc7f9000 | rec.auto_dqs_clean << 11           # TRM reset value; auto_dqs_clean
    # reset value 0x000c4403 with wck_enable, ctrl_dqs_drv_off and ctrl_scheduler_en set and ctrl_pulld_dqs from
    # the band's record, which is 0 everywhere (the TRM wants the DQS pull-down on when gate training is not used)
    P['LP_CON0'] = 0x000c4740 | rec.pulld_dqs
    P['TESTIRCV_CON0'] = 0x00080000 | rec.testircv | rec.testircv << 4      # reset value; dqs0_testircv, dqs1_testircv
    P['WCK2CKSYNC_CON0'] = wck_on                       # ctrl_WCK_MODE_APB = 1 with WCK always on: the controller drives it
    # ctrl_wck_adj | ctrl_wck2ck_static | ctrl_wckdur_adj | ctrl_rwck_adj | ctrl_rwckdur_adj
    P['WCK2CKSYNC_CON1'] = (wck.wck_adj << 28 | wck.wck2ck_static << 24 | wck.wckdur_adj << 16 |
                            wck.rwck_adj << 8 | wck.rwckdur_adj)
    P['SCHD_CMD_CON0'] = 0 if wck_on else 1             # CAS_EN_APB: the PHY's own commands start with a WCK2CK sync
    P['SCHD_TIME_CON3'] = bl << 4                       # tBL_divn
    for k in ('ZQ_CON0', 'ZQ_CON3', 'ZQ_CON5', 'ZQ_CON6', 'ZQ_CON9', 'CAL_CON2_ZQ', 'TESTILP5_DQS'):
        P[k] = B[k]
    return P


def pll(freq):
    """Dividers (M, S) of the DDR PLL for a WCK frequency in MHz, or None if it cannot be made exactly.

    TRM Part 1, 2.13.1.4 and the table in 2.3.3, for the DDRPLL type: Fvco = 2 * 24 MHz * M / P and
    Fout = Fvco / 2^S, with Fvco 3300..6600 MHz, M 64..1023, S 0..6. Here P = 1 and there is no fraction.
    The dividers that work (M = 114, S = 0 for 2736 MHz) put Fout at twice the WCK frequency, so
    FREQ = 24 * M / 2^S. That factor of two is deduced, the TRM does not state it; it fits the PHY's divider
    reset, which src/lp5init.c knows as RST_PHY2XDIV. The result is the S that puts Fvco in range (M is then
    69..137): steps of 24 MHz from 1656 MHz up, of 12 MHz from 828 MHz, of 6 MHz from 414 MHz and so on.
    """
    for s in range(7):
        if 3300 <= 2 * (freq << s) <= 6600:
            m, rest = divmod(freq << s, 24)
            return None if rest else (m, s)
    return None


def point(freq, bm):
    """One operating point: (controller registers by name, the other values of the header by name)."""
    R, d = lp5model.calc(freq=freq, bytemode=bm)
    m, sh = pll(freq)
    # RL and WL are in the header for the reader: no C file uses them (RL is part of GNR_CON0 and RANK1_CON0,
    # WL of the timing registers)
    D = dict(FREQ=freq, PLL_M=m, PLL_S=sh, RL=d['RL'], WL=d['WL'], MR1=d['MR1'], MR2=d['MR2'],
             SCHD_TIME_CON0=R['SCHD_TIME_CON0'], SCHD_TIME_CON1=R['SCHD_TIME_CON1'], SCHD_TIME_CON2=R['SCHD_TIME_CON2'])
    D.update(phy_point(freq, bm, d))
    return dict(R, **CTL_FIXED), D


def refusal(freq, untested):
    """Why no header is generated for freq, or None if one is."""
    if freq > lp5model.MAX_FREQ:
        return '%d MHz is above %d MHz, where the tables of the timing model end' % (freq, lp5model.MAX_FREQ)
    if not pll(freq):
        exact = [f for f in range(26, lp5model.MAX_FREQ + 1) if pll(f)]
        near = sorted({max([f for f in exact if f < freq], default=exact[0]), min([f for f in exact if f > freq], default=exact[-1])})
        return 'the DDR PLL cannot make %d MHz exactly (24 MHz x M / 2^S); nearest: %s' % (freq, ' and '.join(map(str, near)))
    if TRAIN_LOW_MAX < freq < TRAIN_HIGH_MIN and not untested:
        return ('%d MHz: src/train.c has the training for up to %d MHz and for %d MHz and above. For 533 to\n'
                '1065 MHz the TRM gives a write training of its own (7.6.5.4), which is not implemented, and the\n'
                'steps the code takes from 1066 to 1599 MHz have never run.\n'
                '--untested (or POINT_UNTESTED=1 with make) generates the header all the same.'
                % (freq, TRAIN_LOW_MAX, TRAIN_HIGH_MIN))
    return None


def header(freq):
    """The text of lp5_point.h for the operating frequency freq."""
    pts = [point(DETECT_FREQ, 0), point(freq, 0), point(freq, 1)]
    keys = list(pts[0][1].keys())
    L = ['/* Generated by tools/gen_point.py: detection point and WCK %d MHz for 16-bit and byte-mode dies. Do not edit. */' % freq]
    L.append('#define PT_NCTL %d' % len(CTL_FREQ))
    L.append('struct point {\n\tuint32_t ctl[PT_NCTL];\t/* per-frequency controller registers, offsets in pt_ctl_off */')
    L.append('\tuint32_t ' + ', '.join('v_' + k for k in keys) + ';\n};')
    L.append('extern const struct point *pt;')
    for k in keys:
        L.append('#define PT_%s\t(pt->v_%s)' % (k, k))
    L.append('#ifdef PT_TABLES')
    L.append('static const uint16_t pt_ctl_off[PT_NCTL] = { ' + ', '.join('0x%03x' % off for off, name in CTL_FREQ) + ' };')
    L.append('static const struct point points[3] = {')
    for R, D in pts:
        L.append('\t{ { ' + ', '.join('0x%08x' % R[name] for off, name in CTL_FREQ) + ' },')
        L.append('\t  ' + ', '.join('0x%x' % D[k] for k in keys) + ' },')
    L.append('};\n#endif')
    return '\n'.join(L) + '\n'


# ---- gen_point.py check: reference values from hardware
#
# PHY, mode register, PLL and set-up values that Rockchip's trainer ddr-v1.15 wrote, read off the recordings
# in traces/ (traces/README.md describes them). Mode register values are the data of its mode register writes
# (MRCTRL1), PLL_M and PLL_S the fields of its writes to the PLL's CON0 and CON1.
# The detection pass at 528 MHz with the latencies of 16-bit dies (blob-v1.15-writes-full.txt, lines 1024-1398):
TRACED_528 = dict(
    PLL_M=88, PLL_S=2, CLKMODE=0x1a, MSTR4=1, INITTMG0=0x00020019, INITTMG1=0x00040000,
    MR1=0x00, MR2=0x11, MR3=0x16, MR10=0x08, MR11=0x00, MR12=0x50, MR13=0x50, MR14=0x50, MR15=0x50,
    MR17_R0=0x16, MR17_R1=0x3e, MR18=0x90, MR20=0x02, MR25=0xb0, MR41=0x00,
    GNR_CON0_RESET=0x46085011, GNR_CON0=0x42081008, RANK1_CON0=0x00020808, DVFS_CON=0x2210, MDLL_CON0=0x2002ef7f,
    CAL_CON0=0x789686c0, CAL_CON1=0x20142001, CAL_CON2=0x03a5c000, CAL_CON3=0xfc7f9000,
    LP_CON0=0x000c4740, TESTIRCV_CON0=0x00080000, WCK2CKSYNC_CON0=1, WCK2CKSYNC_CON1=0x02000000,
    SCHD_CMD_CON0=0, SCHD_TIME_CON0=0x00160084, SCHD_TIME_CON1=0x67c14404, SCHD_TIME_CON2=0x03c0c140,
    SCHD_TIME_CON3=0x40)
# 2736 MHz on the 8 GB board: byte-mode dies, two ranks (the same file, lines 2051-2518):
TRACED_2736_X8 = dict(
    PLL_M=114, PLL_S=0, CLKMODE=0x0c, MSTR4=0, INITTMG0=0x0002000d, INITTMG1=0x00030000,
    MR1=0x90, MR2=0x99, MR3=0x06, MR10=0x99, MR11=0x36, MR12=0x34, MR13=0x50, MR14=0x1e, MR15=0x1e,
    MR17_R0=0x86, MR17_R1=0xae, MR18=0x0b, MR20=0x02, MR25=0xb0, MR41=0x00,
    GNR_CON0_RESET=0x46085011, GNR_CON0=0x46081010, RANK1_CON0=0x00020810, DVFS_CON=0x2ab0, MDLL_CON0=0x2002ef7e,
    CAL_CON0=0x789606c0, CAL_CON1=0x2014a001, CAL_CON2=0x85a7b000, CAL_CON3=0xfc7f9800,
    LP_CON0=0x000c4740, TESTIRCV_CON0=0x00080033, WCK2CKSYNC_CON0=0, WCK2CKSYNC_CON1=0x2430064c,
    SCHD_CMD_CON0=1, SCHD_TIME_CON0=0x001d0148, SCHD_TIME_CON1=0x67c34604, SCHD_TIME_CON2=0x03c1e280,
    SCHD_TIME_CON3=0x40)
# 2736 MHz on the Radxa ROCK 4D: 16-bit dies, one rank (blob-v1.15-writes-rock4d.txt, lines 2011-2478). What
# the die width changes: RL (15 in place of 16) and MR17 without the byte-mode bits. Two values are left out
# because the single rank changes them, which src/lp5init.c does at run time: MR18 (0x0e: WCK ODT code 6) and
# CAL_CON0 (0x589606c0: wr_per_rank_en clear).
TRACED_2736_X16 = dict(TRACED_2736_X8, GNR_CON0=0x4608100f, RANK1_CON0=0x0002080f, MR17_R0=0x06, MR17_R1=0x2e)
del TRACED_2736_X16['MR18'], TRACED_2736_X16['CAL_CON0']
TRACED = ((DETECT_FREQ, 0, TRACED_528), (2736, 1, TRACED_2736_X8), (2736, 0, TRACED_2736_X16))

# The per-frequency controller registers are compared with the recordings themselves. In a run the Rockchip
# trainer computes them six times, each time starting with TMGCFG: for detection at 528 MHz (16-bit
# latencies), for 2736 MHz with the die width it found, then for the frequency sets 1 to 3 that it prepares
# for frequency changes at run time (534, 1320 and 1968 MHz; this trainer does not fill them) and once more
# for 2736 MHz. All six are compared with the model and with CTL_FIXED. One register is left out: PWRTMG of
# frequency set 1, where the Rockchip trainer writes 0x0060000d (selfref_to_x32 = 0x60).
TRACE_FREQS = (DETECT_FREQ, 2736, 534, 1320, 1968, 2736)
TRACE_SKIP = {(2, 'PWRTMG')}    # (number of the pass, register)
TRACE_FILES = (('blob-v1.15-writes-full.txt', 1),      # the 8 GB board: byte-mode dies
               ('blob-v1.15-writes-rock4d.txt', 0))    # the ROCK 4D: 16-bit dies
DDRCTL0 = 0x28000000
FREQ_SET = 0x100000             # frequency set n is at DDRCTL + n * FREQ_SET
TMGCFG = 0xd00


def trace_passes(path):
    """Per-frequency register values of every pass in a recording: [{offset: value}], controller 0 only.

    A pass starts at a write to TMGCFG of one of the four frequency sets and holds the first value written
    to each register of that set before the next pass starts.
    """
    passes, base = [], None
    with open(path) as f:
        for line in f:
            p = line.split()
            if len(p) != 4 or p[1] != 'W32':
                continue                                # console output and marks
            addr, value = int(p[2], 16), int(p[3], 16)
            if addr in [DDRCTL0 + n * FREQ_SET + TMGCFG for n in range(4)]:
                base = addr - TMGCFG
                passes.append({})
            if base is not None and base <= addr < base + 0x1000:
                passes[-1].setdefault(addr - base, value)
    return passes


def check():
    """Compare the model with the reference values. Returns the number of mismatches."""
    bad = 0
    done = []
    for freq, bm, traced in TRACED:
        D = point(freq, bm)[1]
        for k, v in traced.items():
            if D[k] != v:
                bad += 1
                print('MISMATCH %d MHz %s: %s computed %x, traced %x' % (freq, 'x8' if bm else 'x16', k, D[k], v))
        done.append('%d MHz %s %d' % (freq, 'x8' if bm else 'x16', len(traced)))
    print('PHY, mode register and PLL values: ' + ', '.join(done))
    for name, bm in TRACE_FILES:
        path = os.path.join(HERE, '..', 'traces', name)
        try:
            passes = trace_passes(path)
        except OSError as e:
            print('cannot read the recording %s: %s' % (os.path.normpath(path), e))
            return bad + 1
        if len(passes) != len(TRACE_FREQS):
            print('%s: %d passes found, %d expected' % (name, len(passes), len(TRACE_FREQS)))
            return bad + 1
        done = []
        for n, (freq, seen) in enumerate(zip(TRACE_FREQS, passes)):
            width = 0 if n == 0 else bm                 # the detection pass runs with 16-bit latencies
            R = point(freq, width)[0]
            regs = [(off, k) for off, k in CTL_FREQ if (n, k) not in TRACE_SKIP]
            for off, k in regs:
                if seen.get(off) != R[k]:
                    bad += 1
                    print('MISMATCH %s, pass %d, %d MHz %s: %s computed %08x, traced %s' % (
                        name, n, freq, 'x8' if width else 'x16', k, R[k], '%08x' % seen[off] if off in seen else 'nothing'))
            done.append('%d MHz %s %d' % (freq, 'x8' if width else 'x16', len(regs)))
        print('controller registers in %s: %s' % (name, ', '.join(done)))
    return bad


def main():
    a = [x for x in sys.argv[1:] if x != '--untested']
    untested = len(a) != len(sys.argv) - 1 or os.environ.get('POINT_UNTESTED', '0') not in ('', '0')
    if a == ['check']:
        bad = check()
        print('check failed: %d mismatches' % bad if bad else 'check passed')
        sys.exit(1 if bad else 0)
    if len(a) != 2 or not a[1].isdigit():
        raise SystemExit(__doc__)
    out, freq = a[0], int(a[1])
    why = refusal(freq, untested)
    if why:
        raise SystemExit('gen_point.py: ' + why)
    if freq not in TESTED:
        print('gen_point.py: note: %d MHz has not been run on hardware (only %s have)' % (freq, ' and '.join(map(str, TESTED))),
              file=sys.stderr)
    text = header(freq)
    if not os.path.exists(out) or open(out).read() != text:     # keep the file's date if nothing changed
        with open(out, 'w') as f:
            f.write(text)


if __name__ == '__main__':
    main()

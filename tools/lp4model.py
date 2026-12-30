#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""LPDDR4X timing model for the RK3576 memory controller (DDRCTL) and the command scheduler of its PHY.

calc(freq, bytemode) returns, for a CK frequency in MHz (half the data rate) and a die width,
  R  the per-frequency controller registers and the PHY's SCHD_TIME_CON1 and SCHD_TIME_CON2, keyed by the TRM
     register name without the DDRCTL_ / DDRPHY_ prefix and the _FREQ0 suffix (`tools/trm.py show NAME` prints
     the fields),
  d  what else follows from the frequency: RL, WL, nWR, nRTP, MR1, MR2 and whether the memory terminates.

  python3 tools/lp4model.py check            compare the model with the recorded values (below)
  python3 tools/lp4model.py header OUT.h     write the points of src/lp4init.c (the Makefile does this)
  python3 tools/lp4model.py [FREQ[x8] ...]   print the values of some points (default: all recorded ones)

Where the numbers come from. The model was fitted to register values that Rockchip's trainer ddr-v1.15 wrote
on two boards, and `check` compares it with all of them:
- traces/blob-v1.15-writes-sige5.txt, a recording of every register write on a board with byte-mode dies: the
  detection pass at 528 MHz with the latencies of 16-bit dies, the pass at 2112 MHz, and the three other
  frequency sets it fills at the end (528, 1068 and 1560 MHz),
- traces/blob-v1.15-regs-unknown-board.txt, the four frequency sets as they were after the trainer on a board with
  16-bit dies (2112, 528, 1068 and 1560 MHz), with the PHY's scheduler timing of three of them.
The times in the formulas (tRCD, tRAS and so on) are those of JEDEC JESD209-4 and carry their JEDEC names where
they are used; LATENCY is its latency table. Where tools/lp5model.py has a form for the same register field
(the derated timings, tRAS(max), the refresh interval), that form is used here and fits. Where a formula is
not the plain JEDEC time, the comment says so: those forms are what makes the recorded values come out, and
why the vendor chose them is not known.

Limits:
- Only the four recorded frequencies are accepted. One term of the read-to-write time (RD2WR_EXTRA) is known
  as a number at each of them and not as a formula, and the settings that go with a frequency (termination,
  read preamble) are known at these four only.
- The PHY and mode register settings of a point (PHY_POINT) are known for 528 and 2112 MHz only, the two
  frequencies the vendor trainer initialises the memory at. `header` writes points for these two.
- The refresh timings are those of the largest density class (tRFCab 380 ns): set_refresh() in src/train.c
  writes the refresh registers for the detected size afterwards.
Field names in the comments are the TRM's (Part 2, 7.4.3 DDRCTL, 7.4.6 DDRPHY).
"""
import collections, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))

# LPDDR4 latencies per data rate band (JESD209-4, the table of MR2): the first band whose limit in Mbps is not
# below the data rate. The number of a band, 0 to 7, is its code in MR1 OP[6:4] (nWR) and in MR2 OP[2:0] (RL) and
# OP[5:3] (WL). A pair is for 16-bit dies and for byte-mode dies, in this order.
#   rl      read latency without data bus inversion
#   wl      write latency, set A
#   nwr     write recovery for auto precharge
#   nrtp    read to precharge
# 1068 MHz is 2136 Mbps, just above the limit of band 3: the vendor trainer uses band 4 there, as the table says.
Band = collections.namedtuple('Band', 'limit rl wl nwr nrtp')
LATENCY = [Band(*r) for r in (
    # Mbps  RL        WL  nWR       nRTP
    (533,   (6, 6),   4,  (6, 6),   8),
    (1067,  (10, 10), 6,  (10, 12), 8),
    (1600,  (14, 16), 8,  (16, 16), 8),
    (2133,  (20, 22), 10, (20, 22), 8),
    (2667,  (24, 26), 12, (24, 28), 10),
    (3200,  (28, 32), 14, (30, 32), 12),
    (3733,  (32, 36), 16, (34, 38), 14),
    (4267,  (36, 40), 18, (40, 44), 16),
)]

# What goes with a frequency, at the four recorded ones:
#   odt       the memory terminates the data lines (MR11 is not 0)
#   rd_pre    MR1 OP[3]: read preamble, 0 static, 1 toggling
#   rd2wr     read to write on the same rank, beyond RL - WL. A recorded number: at 528 MHz it is 8 (the burst)
#             + 12, and 12 is what lp5model.py's formula for the end of the PHY's read termination window gives
#             for this PHY setting (readduradj 5 + 7); for the three points with termination no formula was
#             found that is more than a fit to three numbers
Freq = collections.namedtuple('Freq', 'odt rd_pre rd2wr')
FREQS = {
    528:  Freq(0, 0, 20),
    1068: Freq(1, 1, 27),
    1560: Freq(1, 1, 26),
    2112: Freq(1, 1, 27),
}

# The per-frequency controller registers in the order the vendor trainer writes them (offset in a frequency
# set, TRM name). src/lp4init.c writes them in this order from the ctl[] array of a point.
CTL_FREQ = (
    (0x000, 'DRAMSET1TMG0'), (0x018, 'DRAMSET1TMG6'), (0x600, 'RFSHSET1TMG0'), (0x604, 'RFSHSET1TMG1'),
    (0xb80, 'HWLPTMG0'), (0x588, 'DFITMG2'), (0x5a4, 'DFILPTMG1'), (0x5a8, 'DFIUPDTMG0'), (0xb04, 'DERATEVAL0'),
    (0xb08, 'DERATEVAL1'), (0xb00, 'DERATEINT'), (0xd04, 'RANKTMG0'), (0x004, 'DRAMSET1TMG1'),
    (0x008, 'DRAMSET1TMG2'), (0xd08, 'RANKTMG1'), (0x00c, 'DRAMSET1TMG3'), (0x010, 'DRAMSET1TMG4'),
    (0x014, 'DRAMSET1TMG5'), (0x030, 'DRAMSET1TMG12'), (0x034, 'DRAMSET1TMG13'), (0x038, 'DRAMSET1TMG14'),
    (0x064, 'DRAMSET1TMG25'), (0x608, 'RFSHSET1TMG2'), (0x500, 'INITMR0'), (0x504, 'INITMR1'), (0x508, 'INITMR2'),
    (0x50c, 'INITMR3'), (0x580, 'DFITMG0'), (0x800, 'ZQSET1TMG0'), (0xd0c, 'PWRTMG'),
)

# PHY, PLL and mode register settings of the two frequencies the memory is initialised at: the values the vendor
# trainer writes there (traces/blob-v1.15-writes-sige5.txt, the passes that start at lines 59 and 1049).
#   PLL_S           post divider of the PLL (its M is 88 at both: 24 MHz x 88 / 2^S)
#   MR11            OP[2:0] termination of the data lines, OP[6:4] that of the command lines
#   MR12, MR14      reference voltage of the command and of the data receivers (MR14 is tuned later)
#   GNR_CON0        without the read latency in its low bits; bit 26 is the differential DQS receiver
#   rddata_en       start value of SCHD_TIME_CON0.phy_t_rddata_en; the read sweep of src/train.c replaces it
#   the others      PHY registers by their TRM names
PHY_POINT = {
    528:  dict(PLL_S=2, MR11=0x00, MR12=0x5c, MR14=0x5c, GNR_CON0=0x40005000, rddata_en=5, DVFS_CON=0x00002210,
               MDLL_CON0=0x2002ef7f, CAL_CON2=0x04050300, CAL_CON3=0xfc7f9000, CAL_CON4=0x0083806f,
               TESTIRCV_CON0=0x00080000),
    2112: dict(PLL_S=0, MR11=0x36, MR12=0x24, MR14=0x0d, GNR_CON0=0x44005000, rddata_en=17, DVFS_CON=0x00002840,
               MDLL_CON0=0x2002ef7e, CAL_CON2=0x84070300, CAL_CON3=0xfc7f9800, CAL_CON4=0x00c3806f,
               TESTIRCV_CON0=0x00080033),
}
MR3 = 0x31              # pull-up calibration VDDQ/3, write postamble 0.5 tCK, driver RZQ/6, no data bus inversion
# MR22: OP[2:0] the termination of the SoC side as the memory is to assume it; OP[7:6] is 2 for byte-mode dies
MR22 = (0x06, 0x86)


def calc(freq, bytemode):
    """Timing registers of one operating point: (R, d) as described at the top of the file.

    freq      CK frequency in MHz: 528, 1068, 1560 or 2112
    bytemode  1 for byte-mode dies (two 8-bit dies per 16 data lines), 0 for 16-bit dies

    The model covers what src/lp4init.c sets the controller up for: clock ratio 1:2 with all times in CK cycles,
    no data bus inversion, burst length 16, per-bank refresh and temperature derating.
    """
    if freq not in FREQS:
        raise ValueError('CK frequency %s MHz is not one of the recorded ones: %s' % (
            freq, ', '.join(str(f) for f in sorted(FREQS))))
    ck = freq
    fr = FREQS[freq]

    def cyc(ns, part=0):
        """ns nanoseconds in CK cycles, rounded up. part adds a fraction of a nanosecond in integers: ck // 2
        for 0.5 ns, 3 * ck // 4 for 0.75 ns."""
        return (ns * ck + part + 999) // 1000
    c75 = cyc(7, ck // 2)                                       # 7.5 ns

    # ---- Latencies from the table
    code = next(k for k, b in enumerate(LATENCY) if 2 * freq <= b.limit)
    band = LATENCY[code]
    die = 1 if bytemode else 0
    RL, WL, nWR, nRTP = band.rl[die], band.wl, band.nwr[die], band.nrtp
    # MR1: OP[2] write preamble of 2 tCK, OP[3] read preamble, OP[6:4] nWR code. MR2: OP[2:0] RL, OP[5:3] WL code
    d = dict(RL=RL, WL=WL, nWR=nWR, nRTP=nRTP, MR1=code << 4 | fr.rd_pre << 3 | 0x04, MR2=code << 3 | code,
             odt_en=fr.odt)
    bl = 8                                                      # burst length 16 in CK cycles

    # ---- Core timings (JEDEC name and time, and the minimum in cycles where it decides at 528 MHz)
    trefi = 3900 * ck // 1000                                   # tREFI 3.9 us, rounded down
    rfcab, pbr2pbr = 380, 90                                    # tRFCab and tpbR2pbR in ns, largest density class
    trcd = trp = cyc(18)                                        # tRCD, tRPpb 18 ns
    trpab = cyc(21)                                             # tRPab 21 ns
    tras = cyc(42)                                              # tRAS(min) 42 ns
    tras_max = min(70200 * ck // 1000, 9 * trefi)               # tRAS(max): 70.2 us or 9 tREFI
    twr = cyc(20 if bytemode else 18)                           # tWR 18 ns, byte mode 20 ns
    twtr = max(cyc(12 if bytemode else 10), 8)                  # tWTR 10 ns, byte mode 12 ns
    trrd = cyc(10)                                              # tRRD 10 ns
    tfaw = cyc(40)                                              # tFAW 40 ns
    tmrd = max(cyc(14), 10)                                     # tMRD 14 ns
    txp = max(c75, 5) + 2                                       # tXP 7.5 ns, and two cycles more
    tcke = max(c75, 4) + 2                                      # tCKE 7.5 ns, and two cycles more
    tsr = cyc(15)                                               # tSR 15 ns
    tcmdcke = max(cyc(1, 3 * ck // 4), 3)                       # tCMDCKE 1.75 ns
    tdqsck = cyc(3, ck // 2)                                    # tDQSCK(max) 3.5 ns
    rtp = max(c75, 8)                                           # tRTP 7.5 ns
    tzqcal = cyc(1000)                                          # tZQCAL 1 us
    tzqlat = cyc(30)                                            # tZQLAT 30 ns
    wr2pre = WL + bl + twr + 1                                  # write to precharge
    wr2rd = WL + bl + twtr + 1                                  # write to read
    rd2wr = RL - WL + fr.rd2wr                                  # read to write, see FREQS

    # ---- Controller registers, in the field layout of the TRM (highest field first)
    R = {}
    # wr2pre | t_faw | t_ras_max (in 1024 CK) | t_ras_min
    R['DRAMSET1TMG0'] = wr2pre << 24 | tfaw << 16 | (tras_max >> 10) << 8 | tras
    # t_xp | rd2pre | t_rc
    R['DRAMSET1TMG1'] = txp << 16 | nRTP << 8 | (tras + trp)
    # write_latency | read_latency | rd2wr | wr2rd
    R['DRAMSET1TMG2'] = WL << 24 | RL << 16 | rd2wr << 8 | wr2rd
    # t_mr | rd2mr | wr2mr
    R['DRAMSET1TMG3'] = tmrd << 16 | (RL + tdqsck + nRTP + rtp) << 8 | (wr2pre + rtp)
    # t_rcd | t_ccd (8) | t_rrd | t_rp
    R['DRAMSET1TMG4'] = trcd << 24 | bl << 16 | trrd << 8 | trp
    # t_cksrx (8) | t_cksre (the value of t_xp) | t_ckesr (tSR) | t_cke
    R['DRAMSET1TMG5'] = 8 << 24 | txp << 16 | tsr << 8 | tcke
    R['DRAMSET1TMG6'] = txp + 2                                 # t_ckcsx
    R['DRAMSET1TMG12'] = tcmdcke << 16                          # t_cmdcke
    # odtloff | t_ccd_mw (tCCDMW 32) | t_ppd (tPPD 4). odtloff is WL + 10 where the memory terminates: two less
    # than ODTLoff of the JEDEC table at these three points
    R['DRAMSET1TMG13'] = (WL + 10 if fr.odt else 0) << 24 | 32 << 16 | 4
    # t_osco (tOSCO 40 ns) | t_xsr (tRFCab + 7.5 ns)
    R['DRAMSET1TMG14'] = cyc(40) << 16 | cyc(rfcab + 7, ck // 2)
    # [18:16] 4 | wra2pre (the value of wr2pre: with tWR in cycles, not nWR) | rda2pre
    R['DRAMSET1TMG25'] = 4 << 16 | wr2pre << 8 | nRTP
    # t_refi_x1_sel | refresh_margin (2) | refresh_to_x1_x32 (0x10) | t_refi_x1_x32: per-bank refresh comes eight
    # times as often, counted in single CK cycles
    R['RFSHSET1TMG0'] = 0x82100000 | trefi >> 3
    R['RFSHSET1TMG1'] = cyc(rfcab)                              # t_rfc_min
    R['RFSHSET1TMG2'] = cyc(pbr2pbr) << 16                      # t_pbr2pbr
    # dfi_t_ctrl_delay (7) | dfi_t_rddata_en | dfi_tphy_wrdata (2) | dfi_tphy_wrlat. dfi_t_rddata_en is a start
    # value: the read sweep of src/train.c sets it
    R['DFITMG0'] = 0x07000000 | (RL + 15) << 16 | 2 << 8 | (WL - 2)
    R['DFITMG2'] = 2 << 8 | (WL - 2)                            # dfi_tphy_rdcslat | dfi_tphy_wrcslat
    R['DFILPTMG1'] = 0x00000801                                 # the same at every point, as are the next three
    R['DFIUPDTMG0'] = 0x00500003
    R['HWLPTMG0'] = 0x00020000
    R['PWRTMG'] = 0x0000000d
    # t_zq_short_nop (tZQLAT) | t_zq_long_nop (tZQCAL)
    R['ZQSET1TMG0'] = tzqlat << 16 | tzqcal
    # Derated timings: 1.875 ns more for tRCD, tRAS, tRP and tRRD and 3.75 ns more for tRC, in the integer forms
    # of lp5model.py
    extra = (ck + 999 + (ck * 7 >> 3)) // 1000
    # derated_t_rcd | derated_t_ras_min | derated_t_rp (from tRPab) | derated_t_rrd
    R['DERATEVAL0'] = (trcd + extra) << 24 | (tras + extra) << 16 | (trpab + extra) << 8 | (trrd + extra)
    R['DERATEVAL1'] = (3 * ck + 999 + (3 * ck >> 2)) // 1000 + trpab + tras     # derated_t_rc
    R['DERATEINT'] = ck * 167000                                # mr4_read_interval: 167 ms of CK cycles
    R['RANKTMG0'] = 8 << 8 | 8                                  # diff_rank_wr_gap | diff_rank_rd_gap
    # rd2wr_dr | wr2rd_dr: eight cycles more than on the same rank
    R['RANKTMG1'] = (rd2wr + 8) << 8 | (wr2rd + 8)
    R['INITMR0'] = d['MR1'] << 16 | d['MR2']

    # ---- Command timing of the PHY's own scheduler
    # tNOP (6) | tWTR (0x1f) | tRCD | tRTP | tCCD
    R['SCHD_TIME_CON1'] = 0x67c00000 | trcd << 14 | nRTP << 8 | bl
    # [26:21] read to write: RL - WL + the burst | tRP | tMRD
    R['SCHD_TIME_CON2'] = (RL - WL + bl) << 21 | trpab << 13 | tmrd << 6
    return R, d


def point(freq, bytemode):
    """A point of src/lp4init.c: (R, D). R as calc() gives it, with INITMR1 to INITMR3; D the other fields of
    struct point that differ between the points. Only for the frequencies of PHY_POINT."""
    R, d = calc(freq, bytemode)
    p = PHY_POINT[freq]
    R['INITMR1'] = MR3 << 16                                    # MR3 | MR13
    R['INITMR2'] = p['MR11'] << 16 | p['MR12']
    R['INITMR3'] = MR22[bytemode] << 16 | p['MR14']
    D = dict(FREQ=freq, PLL_S=p['PLL_S'], RL=d['RL'], WL=d['WL'], BYTEMODE=bytemode, MR1=d['MR1'], MR2=d['MR2'],
             MR11=p['MR11'], MR12=p['MR12'], MR14=p['MR14'], GNR_CON0=p['GNR_CON0'] | d['RL'],
             RANK1_CON0=0x00020800 | d['RL'],
             # tMRR (8) | phy_t_rddata_en | WL
             SCHD_TIME_CON0=8 << 14 | p['rddata_en'] << 6 | d['WL'],
             SCHD_TIME_CON1=R['SCHD_TIME_CON1'], SCHD_TIME_CON2=R['SCHD_TIME_CON2'], DVFS_CON=p['DVFS_CON'],
             MDLL_CON0=p['MDLL_CON0'], CAL_CON2=p['CAL_CON2'], CAL_CON3=p['CAL_CON3'],
             TESTIRCV_CON0=p['TESTIRCV_CON0'])
    return R, D


# The points of src/lp4init.c, in the order of its enum: (name, frequency, byte mode)
POINTS = (('LP4_POINT_16BIT', 528, 0), ('LP4_POINT_BYTEMODE', 528, 1),
          ('LP4_POINT_16BIT_2112', 2112, 0), ('LP4_POINT_BYTEMODE_2112', 2112, 1))


def header():
    """The text of build/lp4_point.h."""
    L = ['/* Generated by tools/lp4model.py: the LPDDR4X points of src/lp4init.c. Do not edit. */',
         '#define LP4_NCTL %d' % len(CTL_FREQ),
         '/* The per-frequency controller registers of timing set 0, in the order of the ctl[] arrays: */',
         '/* ' + ', '.join(name for off, name in CTL_FREQ) + ' */',
         'static const uint16_t lp4_ctl_off[LP4_NCTL] = { '
         + ', '.join('0x%03x' % off for off, name in CTL_FREQ) + ' };',
         'enum { ' + ', '.join(name for name, f, bm in POINTS) + ', LP4_NPOINTS };',
         '/* common: the fields that are the same at every point (LP4_POINT_COMMON in src/lp4init.c) */',
         '#define LP4_POINTS(common) \\']
    for name, freq, bm in POINTS:
        R, D = point(freq, bm)
        L.append('\t{\t/* CK %d MHz, %s dies: read latency %d, write latency %d */ \\' % (
            freq, 'byte-mode' if bm else '16-bit', D['RL'], D['WL']))
        L.append('\t\t.ctl = { ' + ', '.join('0x%08x' % R[n] for off, n in CTL_FREQ) + ' }, \\')
        L.append('\t\tcommon, ' + ', '.join('.v_%s = 0x%x' % kv for kv in D.items()) + ', \\')
        L.append('\t}, \\')
    L.append('')
    L.append('/* CAL_CON4 of each point, written with the other PHY registers: at 2112 MHz with glitch_removal_en'
             ' (bit 22) */')
    L.append('static const uint32_t lp4_cal_con4[LP4_NPOINTS] = { ' + ', '.join(
        '0x%08x' % PHY_POINT[f]['CAL_CON4'] for name, f, bm in POINTS) + ' };')
    return '\n'.join(L) + '\n'


# ---- lp4model.py check: the recorded values
#
# Fields of the frequency sets that the vendor trainer changes after it has written the computed value, and
# which are therefore not compared in a dump taken after it (register: mask of what is compared):
#   DRAMSET1TMG14   t_xsr [11:0] gets the refresh time of the detected density in its low byte
#   RFSHSET1TMG1    the refresh time of the detected density (set_refresh() in src/train.c)
#   INITMR2/3       mode register values: MR14 is a tuning result (the others are compared through PHY_POINT)
#   DFITMG0         dfi_t_rddata_en [22:16] is the result of the read sweep
DUMP_MASK = {'DRAMSET1TMG14': 0xfffff000, 'RFSHSET1TMG1': 0, 'INITMR1': 0, 'INITMR2': 0, 'INITMR3': 0,
             'DFITMG0': 0xff80ffff}
DDRCTL0, FREQ_SET = 0x28000000, 0x100000
# SCHD_TIME_CON1 and SCHD_TIME_CON2 of PHY 0, and their two copies for other frequency sets (DVFS0_, DVFS1_)
PHY_SCHD = {0x2a020a30 + n * 0x10 + k * 4: 'SCHD_TIME_CON%d' % (k + 1) for n in range(3) for k in range(2)}
# The passes of traces/blob-v1.15-writes-sige5.txt: each starts at a write to DRAMSET1TMG0 of a frequency set.
# (frequency, byte mode) in the order of the file; the detection pass runs with the latencies of 16-bit dies,
# and the last pass writes the 2112 MHz values again.
SIGE5_PASSES = ((528, 0), (2112, 1), (528, 1), (1068, 1), (1560, 1), (2112, 1))
# In the frequency sets the vendor trainer fills at the end, the mode register values are written in parts and
# PWRTMG and DFILPTMG1 get other values than in the set the memory is initialised with (0x0060000d at 528 MHz,
# 0x00100801): not compared there.
SET_SKIP = ('INITMR1', 'INITMR2', 'INITMR3', 'PWRTMG', 'DFILPTMG1')
# The frequency of each set in traces/blob-v1.15-regs-unknown-board.txt (16-bit dies)
DUMP_SETS = {0: 2112, 1: 528, 2: 1068, 3: 1560}


def trace_passes(path):
    """[{offset: value}] for every pass of a write recording, controller 0 only: the first value written to
    each register of the frequency set, and under their names the first values written to the PHY's
    SCHD_TIME_CON1 and SCHD_TIME_CON2 or their copies. INITMR1 to INITMR3 are written in several steps: for
    them it is the value they have when the pass writes its first mode register by software (MRCTRL1)."""
    initmr, mrctrl1 = (0x504, 0x508, 0x50c), DDRCTL0 + 0x10084
    passes, base, steps = [], None, False
    with open(path) as f:
        for line in f:
            p = line.split()
            if len(p) != 4 or p[1] != 'W32':
                continue                                # console output and marks
            addr, value = int(p[2], 16), int(p[3], 16)
            if addr in [DDRCTL0 + n * FREQ_SET for n in range(4)]:
                base, steps = addr, True
                passes.append({})
            if addr == mrctrl1:
                steps = False
            if base is not None and addr in PHY_SCHD:
                passes[-1].setdefault(PHY_SCHD[addr], value)
            if base is not None and base <= addr < base + 0x1000:
                if addr - base in initmr and steps:
                    passes[-1][addr - base] = value
                passes[-1].setdefault(addr - base, value)
    return passes


def check():
    """Compare the model with the recorded values. Returns the number of mismatches."""
    bad = 0

    def cmp(where, freq, bm, name, got, mask=0xffffffff):
        nonlocal bad
        if freq in PHY_POINT:
            want = dict(point(freq, bm)[0], **point(freq, bm)[1])[name]
        else:
            want = calc(freq, bm)[0][name]
        if got is None or (got ^ want) & mask:
            bad += 1
            print('MISMATCH %s, %d MHz %s: %s computed %08x, recorded %s' % (
                where, freq, 'x8' if bm else 'x16', name, want, 'nothing' if got is None else '%08x' % got))

    name = 'blob-v1.15-writes-sige5.txt'
    try:
        passes = trace_passes(os.path.join(HERE, '..', 'traces', name))
    except OSError as e:
        print('cannot read the recording %s: %s' % (name, e))
        return 1
    if len(passes) != len(SIGE5_PASSES):
        print('%s: %d passes found, %d expected' % (name, len(passes), len(SIGE5_PASSES)))
        return 1
    done = []
    for n, ((freq, bm), seen) in enumerate(zip(SIGE5_PASSES, passes)):
        regs = [(off, k) for off, k in CTL_FREQ if n < 2 or k not in SET_SKIP]
        regs += [(k, k) for k in ('SCHD_TIME_CON1', 'SCHD_TIME_CON2')]
        for off, k in regs:
            cmp('%s, pass %d' % (name, n), freq, bm, k, seen.get(off))
        done.append('%d MHz %s %d' % (freq, 'x8' if bm else 'x16', len(regs)))
    print('registers in %s: %s' % (name, ', '.join(done)))

    name = 'blob-v1.15-regs-unknown-board.txt'
    done = collections.Counter()
    try:
        with open(os.path.join(HERE, '..', 'traces', name)) as f:
            for line in f:
                p = line.split()
                if len(p) != 3 or line.startswith('#'):
                    continue
                freq = DUMP_SETS[int(p[0])]
                if int(p[0]) and p[1] in SET_SKIP:
                    continue
                if p[1] in DUMP_MASK and not DUMP_MASK[p[1]]:
                    continue
                cmp(name, freq, 0, p[1], int(p[2], 16), DUMP_MASK.get(p[1], 0xffffffff))
                done[freq] += 1
    except OSError as e:
        print('cannot read %s: %s' % (name, e))
        return bad + 1
    print('registers in %s: %s' % (name, ', '.join('%d MHz x16 %d' % kv for kv in sorted(done.items()))))
    return bad


def main():
    a = sys.argv[1:]
    if a == ['check']:
        bad = check()
        print('lp4model.py check: %s' % ('%d MISMATCHES' % bad if bad else 'the model matches the recorded values'))
        sys.exit(1 if bad else 0)
    if len(a) == 2 and a[0] == 'header':
        with open(a[1], 'w') as f:
            f.write(header())
        return
    points = []
    for x in a or ['528', '528x8', '1068', '1068x8', '1560', '1560x8', '2112', '2112x8']:
        num = x[:-2] if x.endswith(('x8', 'X8')) else x
        if not num.isdigit() or int(num) not in FREQS:
            raise SystemExit('lp4model.py: %s is not a point: give a CK frequency in MHz (%s), with x8 for\n'
                             'byte-mode dies, or: check, header OUT.h' % (x, ', '.join(str(f) for f in sorted(FREQS))))
        points.append((int(num), 1 if num != x else 0))
    res = [calc(f, bm) for f, bm in points]
    row = lambda name, cells: print('%-16s' % name + ''.join('%11s' % c for c in cells))
    row('CK MHz, die', ['%d %s' % (f, 'x8' if bm else 'x16') for f, bm in points])
    for k in ('RL', 'WL', 'nWR', 'nRTP'):
        row(k, [d[k] for R, d in res])
    for k in ('MR1', 'MR2'):
        row(k, ['%02x' % d[k] for R, d in res])
    for k in res[0][0]:
        row(k, ['%08x' % R[k] for R, d in res])


if __name__ == '__main__':
    main()

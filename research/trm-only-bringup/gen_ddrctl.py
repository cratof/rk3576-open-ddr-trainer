#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Compute the DDRCTL register values for one operating point and write a C table.

  gen_ddrctl.py POINT OUT.inc      POINT: p24 (CK 24 MHz, the bring-up point)

Part of the TRM-only bring-up kept here for reference (see README.md): it is not run by the
Makefile and not maintained. The table it writes, ddrctl_p24.inc, is the one ddrctl.c in this
folder includes. The live trainer takes its controller values from tools/gen_point.py.

Field rules: research/ddrctl-fields.md (from the RK3576 TRM). Memory timings:
research/lpddr5-params.md (from the memory datasheet). Where its values for byte-mode 8 Gb
dies and for 16-bit 16 Gb dies differ, the slower value is used, so one table serves both.
The table assumes two ranks per channel and leaves automatic ZQ calibration and controller
updates off.
"""
import math, sys

def ru(ns, tck): return math.ceil(ns / tck - 1e-9)
def tmax(ns, nck, tck): return max(ru(ns, tck), nck)

class Point:
    def __init__(s, name, ck_mhz, RL, WL, nWR, nRBTP, bl_n):
        s.name, s.tck, s.RL, s.WL, s.nWR, s.nRBTP = name, 1000.0 / ck_mhz, RL, WL, nWR, nRBTP
        s.bl_n = bl_n                       # effective burst length in CK: 16-bank mode, BL16
    def values(s):
        t, RL, WL, nWR, bl = s.tck, s.RL, s.WL, s.nWR, s.bl_n
        tRCD, tRPab, tRPpb = tmax(18, 2, t), tmax(21, 2, t), tmax(18, 2, t)
        tRAS = tmax(42, 3, t); tRC = tRAS + tRPab
        tWR = tmax(36, 3, t); tRRD = tmax(5, 2, t); tFAW = max(ru(20, t), 1)
        tWTR = tmax(14, 4, t); tPPD = 2; tRBTP = max(tmax(7.5, 2, t) - 2, 0)
        tRFCab = ru(280, t)                 # 16 Gb die; the 8 Gb die needs 210 ns
        tXSR = ru(280 + max(7.5, 2 * t), t)
        tXP = tmax(7.5, 3, t); tCSH = ru(3, t)
        tMR = max(4, tmax(10, 5, t), tmax(14, 6, t), tmax(14, 5, t))    # tMRR, tMRW, tMRWPD, tMRD
        wck2dqo = ru(1.9, t)
        tREFI = int(3906 / t)               # 3.906 us, rounded down
        ras_max = max(int(min(9 * 3906, 70200) / t / 1024), 1)
        pd = max(ru(7.5, t), 4)
        r = {}
        r[0x0000] = (WL + bl + tWR + 1) << 24 | tFAW << 16 | ras_max << 8 | tRAS        # DRAMSET1TMG0
        r[0x0004] = (tXP + tCSH) << 16 | (bl + tRBTP) << 8 | tRC                         # TMG1
        rd2wr = RL + bl + wck2dqo - WL
        wr2rd = WL + bl + tWTR
        r[0x0008] = WL << 24 | RL << 16 | rd2wr << 8 | wr2rd                             # TMG2
        rd2mr = RL + wck2dqo + bl + pd + s.nRBTP
        r[0x000c] = tMR << 16 | rd2mr << 8 | (WL + bl + pd + nWR)                        # TMG3
        r[0x0010] = tRCD << 24 | bl << 16 | tRRD << 8 | tRPpb                            # TMG4
        r[0x0014] = 2 << 24 | tmax(5, 3, t) << 16 | tmax(15, 2, t) << 8 | (ru(10, t) + 1)  # TMG5
        r[0x0018] = tXP + 2                                                              # TMG6
        r[0x001c] = tCSH                                                                 # TMG7
        r[0x0024] = bl << 16 | tRRD << 8 | wr2rd                                         # TMG9
        r[0x0030] = 3 << 16                                                              # TMG12
        r[0x0034] = 0x1c << 24 | (4 * bl) << 16 | tPPD                                   # TMG13
        r[0x0038] = tmax(40, 8, t) << 16 | tXSR                                          # TMG14
        r[0x0060] = 2 << 24 | rd2wr << 16 | (RL + bl + 1) << 8 | (WL + bl)               # TMG24: 16-bank mode
        r[0x0064] = (WL + bl + nWR + 1) << 8 | (bl + s.nRBTP)                            # TMG25
        r[0x0078] = rd2mr << 16 | rd2mr << 8 | rd2mr                                     # TMG30 (no rule in the TRM)
        refi32 = max(tREFI // 32, 2)
        r[0x0600] = 1 << 24 | 1 << 16 | refi32                                           # RFSHSET1TMG0
        r[0x0604] = tRFCab                                                               # RFSHSET1TMG1
        r[0x0800] = tmax(30, 4, t) << 16 | (ru(3000, t) + 10)                            # ZQSET1TMG0
        r[0x0804] = tmax(50, 3, t) << 20 | 0x100                                         # ZQSET1TMG1
        r[0x0d00] = 1                                                                    # TMGCFG: 1:1:4
        # global control
        r[0x10000] = 3 << 24 | 0x08 << 16 | 1 << 3                                       # MSTR0: 2 ranks, BL16, LPDDR5
        r[0x10118] = 1                                                                   # DERATECTL6: ignore MR4 TUF
        r[0x10184] = 0                                                                   # HWLPCTL: off for bring-up
        r[0x10280] = 1 << 31                                                             # ZQCTL0: no automatic ZQ yet
        r[0x10508] = 1 << 31 | 1 << 15                                                   # DFIUPD0: no automatic ctrlupd yet
        r[0x10d00] = 2 << 16 | (ru(2e6, t) // 1024 + 2)                                  # INITTMG0: tINIT3 2 ms
        r[0x10d04] = (ru(200e3, t) // 1024 + 2) << 16                                    # INITTMG1: tINIT1 200 us
        # address map: 10 column bits, bank on HIF 10..13, 16 rows on HIF 14..29, rank on HIF 30
        r[0x30004] = 24
        r[0x3000c] = 63 << 16 | 7 << 8 | 7
        r[0x30010] = 9 << 8 | 9
        r[0x30014] = 31 << 24
        r[0x30018] = 0
        r[0x3001c] = 31 << 24 | 31 << 16 | 8 << 8 | 8
        r[0x30020] = r[0x30024] = r[0x30028] = 0x08080808
        r[0x3002c] = 0x0808
        return r

POINTS = {'p24': Point('p24', 24.0, RL=3, WL=2, nWR=3, nRBTP=0, bl_n=2)}

if __name__ == '__main__':
    p = POINTS[sys.argv[1]]; v = p.values()
    with open(sys.argv[2], 'w') as f:
        f.write('/* Generated by gen_ddrctl.py %s: CK %.1f MHz, RL %d, WL %d, nWR %d. Do not edit. */\n'
                % (p.name, 1000 / p.tck, p.RL, p.WL, p.nWR))
        for off in sorted(v):
            assert 0 <= v[off] < 1 << 32
            f.write('{ 0x%05x, 0x%08x },\n' % (off, v[off]))
    print('%s: %d registers' % (sys.argv[2], len(v)))

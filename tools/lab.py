# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Interactive register experiments over SWD on a core halted after a payload.

Start with:  python3 tools/run.py build/open-ddr-loader.bin --keep
Then:        python3 -i tools/lab.py      (or `import lab` from a script)
Stop with:   stop()                       (lab.stop() from a script)

Importing the file connects to the OpenOCD that run.py left running. Registers are named as in the TRM,
without the block prefix: ctl(0, 'MSTR0'), phy(1, 'CAL_CON0', value). The names come from tools/trm.py, which
needs a text copy of the TRM in ref/. Channel 0 is the TRM's channel A, channel 1 is channel B.
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bench, trm

o = bench.Ocd(attach=True)      # o('command') runs any OpenOCD command; o.rd(addr) and o.wr(addr, value) too

# Block base addresses (TRM part 1, address mapping): DDRCTL0/1, DDRPHY0/1 and DDR_GRF
CTL = [0x28000000, 0x29000000]
PHY = [0x2a020000, 0x2a030000]
GRF = 0x26012000
_regs = {}


def _offset(blk, name):
    """Offset of a register by its TRM name. The table is read from the TRM text at the first use, so that o,
    grf() and stop() also work on a host without that text."""
    if blk not in _regs:
        _regs[blk] = {r['name'].split('_', 1)[1]: r['offset'] for r in trm.load(blk)}
    return _regs[blk][name]


def ctl(ch, name, v=None):
    """Read a controller register of channel ch, or write it when v is given."""
    a = CTL[ch] + _offset('ddrctl', name)
    if v is None:
        return o.rd(a)[0]
    o.wr(a, v)


def phy(ch, name, v=None):
    """Read a PHY register of channel ch, or write it when v is given."""
    a = PHY[ch] + _offset('ddrphy', name)
    if v is None:
        return o.rd(a)[0]
    o.wr(a, v)


def grf(offset, v=None):
    """Read a DDR_GRF register by its offset, or write it when v is given (CON registers: write mask in 31:16)."""
    if v is None:
        return o.rd(GRF + offset)[0]
    o.wr(GRF + offset, v)


def field(cur, hi, lo, val):
    """cur with its bits hi..lo replaced by val."""
    m = ((1 << (hi - lo + 1)) - 1) << lo
    return (cur & ~m) | (val << lo & m)


def sw(ch, name, v):
    """Write a quasi-dynamic controller register: SWCTL.sw_done = 0, the write, sw_done = 1, wait for the ack."""
    ctl(ch, 'SWCTL', 0)
    ctl(ch, name, v)
    ctl(ch, 'SWCTL', 1)
    for _ in range(50):
        if ctl(ch, 'SWSTAT') & 1:
            return
    raise RuntimeError('no sw_done_ack')


def mrw(ch, mr, op, ranks=3):
    """Mode register write through the controller (MRCTRL0, MRCTRL1). ranks is a bit mask: 1, 2, or 3 for both."""
    ctl(ch, 'MRCTRL0', ranks << 4)
    ctl(ch, 'MRCTRL1', mr << 8 | op)
    ctl(ch, 'MRCTRL0', ranks << 4 | 1 << 31)            # mr_wr: start
    for _ in range(50):
        if not ctl(ch, 'MRCTRL0') >> 31 and not ctl(ch, 'MRSTAT') & 1:   # started and mr_wr_busy gone
            return
    raise RuntimeError('MRW stuck')


def mrr(ch, mr, rank=0):
    """Mode register read through the controller. Returns (done, MRRDATA0)."""
    r = 1 << rank
    ctl(ch, 'MRCTRL0', r << 4 | 1 << 24 | 1)            # mr_type = read, mrr_done_clr
    ctl(ch, 'MRCTRL1', mr << 8)
    ctl(ch, 'MRCTRL0', r << 4 | 1 | 1 << 31)            # mr_wr: start
    done = 0
    for _ in range(30):
        if ctl(ch, 'MRSTAT') >> 16 & 1:                 # mrr_done
            done = 1
            break
    return done, ctl(ch, 'MRRDATA0')


def stop():
    """Remove the breakpoints and end the OpenOCD this session is connected to. No other OpenOCD is touched."""
    o('rbp all')
    o.shutdown()

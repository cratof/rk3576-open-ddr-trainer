#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Run a loader until its first stage returns to the boot ROM, then dump whole register blocks over SWD.

  dumpall.py LOADER OUT.txt

Unlike `run.py --dump`, which reads the registers the TRM documents by name, this reads every word of the
blocks listed below, documented or not, and needs no TRM text. OUT.txt has one line "BLOCK OFFSET VALUE" per
word, so two dumps (for example Rockchip's trainer and ours) compare with diff. The OpenOCD log goes to a
folder in runs/.
"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import bench as b

# (name in the output, base address, number of 32-bit words)
BLOCKS = [('phy0', 0x2a020000, 0x400),          # DDRPHY0, the first 4 KB: all its registers
          ('phy1', 0x2a030000, 0x400),          # DDRPHY1
          ('ddrgrf', 0x26012000, 0x180),        # DDR_GRF up to offset 0x600
          ('ctl0f0', 0x28000000, 0x400),        # DDRCTL0: the timing registers of frequency set 0
          ('ctl0', 0x28010000, 0x400),          # DDRCTL0: the registers from MSTR0 on
          ('ctl0p', 0x28020000, 0x1800),        # DDRCTL0: the registers of its bus ports
          ('ctl0a', 0x28030000, 0x40),          # DDRCTL0: the address map
          ('ctl1', 0x29010000, 0x400)]          # DDRCTL1: the registers from MSTR0 on


def main():
    if len(sys.argv) != 3 or not os.path.isfile(sys.argv[1]):
        raise SystemExit(__doc__)
    d = b.run_dir('dumpall')
    o = up = None
    try:
        b.maskrom()
        o = b.Ocd(os.path.join(d, 'openocd.log'))
        if not o.halt():
            raise SystemExit('no halt')
        o('bp %#x 4 hw' % b.ROM_RETURN)
        o('resume')
        up = b.upload(sys.argv[1], d)
        if not o.wait_halt(120):
            raise SystemExit('the first stage did not return in 120 s')
        with open(sys.argv[2], 'w') as f:
            for name, base, words in BLOCKS:
                for i in range(0, words, 64):
                    try:
                        vals = o.rd(base + 4 * i, 64)
                    except Exception:           # a read that faults gives no numbers
                        f.write('%s %04x unreadable\n' % (name, 4 * i))
                        continue
                    for j, v in enumerate(vals):
                        f.write('%s %04x %08x\n' % (name, 4 * (i + j), v))
        print('dumped', sys.argv[2])
    finally:
        if up and up.poll() is None:
            up.terminate()
        if o:
            o.close()


if __name__ == '__main__':
    main()

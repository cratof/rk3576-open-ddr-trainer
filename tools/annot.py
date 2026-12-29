#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Print a register-write trace (a wtrace.py log, such as the files in traces/) with register names.

  annot.py TRACE [FIRST_LINE [LAST_LINE]]

A trace line is "PC W32 ADDRESS VALUE". The output has the line number, the last five digits of the PC, the
address, the value and the TRM name of the register (DDRCTL_, DDRPHY_ dropped, DDR_GRF_ shortened to GRF_), or
"?" for an address outside the DDR blocks. Other lines (console output, comments) are printed as they are.
The names come from the local text copy of the TRM: see trm.py.
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import trm


def names():
    """Address -> short register name, for every instance of every DDR block."""
    tab = {}
    for blk, spec in trm.BLOCKS.items():
        for r in trm.load(blk):
            short = r['name'].replace('DDRCTL_', '').replace('DDRPHY_', '').replace('DDR_GRF_', 'GRF_')
            for inst, base in spec[5]:
                tab[base + r['offset']] = short
    return tab


def main():
    a = sys.argv[1:]
    if not 1 <= len(a) <= 3 or not all(x.isdigit() for x in a[1:]):
        raise SystemExit(__doc__)
    try:
        with open(a[0], errors='replace') as f:
            lines = f.read().splitlines()
    except OSError as e:
        raise SystemExit('annot.py: cannot read %s: %s' % (a[0], e))
    first = max(int(a[1]), 1) if len(a) > 1 else 1
    last = min(int(a[2]), len(lines)) if len(a) > 2 else len(lines)
    tab = names()
    for n in range(first, last + 1):
        l = lines[n - 1]
        p = l.split()
        try:
            addr = int(p[2], 16) if len(p) >= 4 and not l.startswith('#') else None
        except ValueError:
            addr = None
        if addr is None:
            print('%5d %s' % (n, l))
        else:
            print('%5d %s %s %s  %s' % (n, p[0][-5:], p[2], p[3], tab.get(addr, '?')))


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""parse.py CONSOLE.log REGS.json: the output of the register dump stage (main.c) as a register dump file.

REGS.json has the layout of the regs.json that `tools/run.py --dump` writes: {instance: {register: value}}, so
`tools/trm.py diff` compares the two kinds. Needs the TRM text in ref/, as gen.py does. Prints how many
registers the log held and the two hand-over words.
"""
import json, os, re, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import trm


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    insts = [(inst, blk) for blk, spec in trm.BLOCKS.items() for inst, base in spec[5]]
    names = {blk: {r['offset']: r['name'] for r in trm.load(blk)} for blk in trm.BLOCKS}
    out = {inst: {} for inst, blk in insts}
    with open(sys.argv[1], 'rb') as f:
        text = f.read().decode('latin1').replace('\r', '')
    n = 0
    for m in re.finditer(r'^REG (\d+) ([0-9a-f]+) ([0-9a-f]+)$', text, re.M):
        inst, blk = insts[int(m.group(1))]
        out[inst][names[blk][int(m.group(2), 16)]] = int(m.group(3), 16)
        n += 1
    with open(sys.argv[2], 'w') as f:
        json.dump(out, f, indent=0)
    want = sum(len(names[blk]) for inst, blk in insts)
    m = re.search(r'^OSREG (\w+) (\w+)$', text, re.M)
    print('%d of %d registers%s%s' % (n, want, '' if 'REGDUMP done' in text else ', no "REGDUMP done" line',
                                      ', OS_REG2 %s, OS_REG3 %s' % m.groups() if m else ''))
    sys.exit(0 if n == want and 'REGDUMP done' in text else 1)


if __name__ == '__main__':
    main()

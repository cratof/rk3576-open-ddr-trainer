#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Look up DDR registers in a local text copy of the RK3576 TRM, and compare reset values with silicon.

  trm.py show NAME          print the TRM description of a register. NAME is the full name, or the name
                            without its block prefix and _FREQ0 suffix (CAL_CON0, DRAMSET1TMG30), or a
                            regular expression searched in the names ('TMG3.*FREQ0')
  trm.py find WORD          list registers whose description mentions WORD (a regular expression)
  trm.py list BLOCK         list a block's registers: offset, reset value, name
                            (blocks: ddr0cru, ddr1cru, ddrgrf, ddrctl, ddrphy)
  trm.py diff RUN/regs.json [OTHER/regs.json]   registers changed against the TRM reset values
                            or against another dump (dumps come from run.py --dump)
  trm.py check [BLOCK...]   needs the bench: read every register over SWD (device in Maskrom, before any
                            payload ran) and compare with the TRM reset value

The TRM is not in git. The text of both parts of version 1.2, made with `pdftotext -layout`, is expected as
ref/trm/rockchip-rk3576-trm-part1-v1.2.txt and ref/trm/rockchip-rk3576-trm-part2-v1.2.txt;
research/SOURCES.md says where the PDFs come from.

Other tools import this file for the register names: load() and BLOCKS (annot.py, lab.py), dump() (run.py).
"""
import functools, json, os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__))
REF = os.path.join(HERE, '..', 'ref', 'trm')
P1, P2 = 'rockchip-rk3576-trm-part1-v1.2.txt', 'rockchip-rk3576-trm-part2-v1.2.txt'
# block: (file, heading of the register summary, heading of the register descriptions, heading that follows them,
#         prefix of the register names, [(instance, base address)])
BLOCKS = {
    'ddr0cru': (P1, '2.8.2 Registers Summary', '2.8.3 Detail Registers Description', '2.9 DDR1_CRU', 'DDR0CRU_', [('ddr0cru', 0x27228000)]),
    'ddr1cru': (P1, '2.9.2 Registers Summary', '2.9.3 Detail Registers Description', '2.10 ', 'DDR1CRU_', [('ddr1cru', 0x27230000)]),
    'ddrgrf': (P1, '5.9.1 Registers Summary', '5.9.2 Detail Registers Description', '5.10 CENTER_GRF', 'DDR_GRF_', [('ddrgrf', 0x26012000)]),
    'ddrctl': (P2, '7.4.2 Registers Summary For DDRCTL', '7.4.3 Detail Registers Description For DDRCTL', '7.4.4 Internal', 'DDRCTL_', [('ddrctl0', 0x28000000), ('ddrctl1', 0x29000000)]),
    'ddrphy': (P2, '7.4.5 Registers Summary For DDRPHY', '7.4.6 Detail Registers Description For DDRPHY', '7.4.7 Internal', 'DDRPHY_', [('ddrphy0', 0x2a020000), ('ddrphy1', 0x2a030000)]),
}
# Page footer and page header. The header is "RK3576 TRM (Part 2)" in part 2 and mostly a bare "RK3576 TRM" in
# part 1; it follows a form feed, which \s covers.
NOISE = re.compile(r'^\s*(Copyright .*Rockchip.*|RK3576 TRM( \(Part \d\))?)\s*$')


@functools.lru_cache(maxsize=None)
def text_lines(name):
    """The lines of one TRM text file without page headers and footers."""
    path = os.path.join(REF, name)
    try:
        with open(path, errors='replace') as f:
            return [l.rstrip('\n') for l in f if not NOISE.match(l)]
    except OSError:
        raise SystemExit('trm.py: %s is missing.\nMake it with `pdftotext -layout` from the TRM PDF (see research/SOURCES.md).'
                         % os.path.normpath(path))


@functools.lru_cache(maxsize=None)
def load(block):
    """Return the registers of a block in the order of the TRM: [{name, offset, reset, text}].

    The offset and the name come from the detailed descriptions (the name is the last line above each
    "Address: Operational Base + offset" line), the reset value from the summary table (None if it has none).
    The result is shared between callers: do not modify it.
    """
    f, hs, hd, he, prefix, _ = BLOCKS[block]
    lines = text_lines(f)

    def at(h, start=0):
        # the heading also appears in the table of contents: take the last match that starts a line
        idx = [i for i, l in enumerate(lines) if l.startswith(h) and i >= start and '....' not in l]
        if not idx:
            raise SystemExit('trm.py: heading not found in %s: %s' % (f, h))
        return idx[-1] if start == 0 else idx[0]
    s = at(hs)
    d = at(hd, s)
    e = at(he, d)
    resets = {}
    for l in lines[s:d]:
        m = re.search(r'\b(0x[0-9A-Fa-f]{4,6})\s+(?:W|HW|B|DW)\s+(0x[0-9A-Fa-f]{8})\b', l)
        if m:
            resets.setdefault(int(m[1], 16), int(m[2], 16))
    regs = []
    starts = [i for i in range(d, e) if re.match(r'\s*Address: Operational Base.*offset \(0x[0-9A-Fa-f]+\)', lines[i])]
    for n, i in enumerate(starts):
        j = i - 1
        while not lines[j].strip():
            j -= 1
        name = lines[j].strip()
        off = int(re.search(r'offset \((0x[0-9A-Fa-f]+)\)', lines[i])[1], 16)
        end = (starts[n + 1] - 1) if n + 1 < len(starts) else e
        regs.append({'name': name, 'offset': off, 'reset': resets.get(off), 'text': '\n'.join(lines[j:end])})
    # dump() and diff() key registers by name: a line that is not a register name here would lose values silently
    names = [r['name'] for r in regs]
    odd = [n for n in names if not n.startswith(prefix)] + sorted(n for n in set(names) if names.count(n) > 1)
    if odd:
        raise SystemExit('trm.py: %s: not a %s* register name, or a name used twice: %s\n'
                         'The text file does not have the layout this parser expects.' % (block, prefix, ', '.join(odd[:5])))
    return regs


def lookup(name):
    """Registers that NAME stands for, as [(block, register)]: see `show` in the usage text."""
    regs = [(b, r) for b in BLOCKS for r in load(b)]
    want = name.upper()
    hit = [(b, r) for b, r in regs if r['name'].upper() == want]
    if not hit:
        hit = [(b, r) for b, r in regs
               if r['name'].upper() in (BLOCKS[b][4] + want, want + '_FREQ0', BLOCKS[b][4] + want + '_FREQ0')]
    if not hit:
        pat = regex(name)
        hit = [(b, r) for b, r in regs if pat.search(r['name'])]
    return hit


def regex(text):
    try:
        return re.compile(text, re.I)
    except re.error as e:
        raise SystemExit('trm.py: %r is not a valid regular expression: %s' % (text, e))


def dump(o):
    """Read every documented DDR register through an open bench.Ocd: {instance: {name: value or None}}."""
    out = {}
    for blk, spec in BLOCKS.items():
        regs = load(blk)
        for inst, base in spec[5]:
            d = out[inst] = {}
            for r in regs:
                try:
                    d[r['name']] = o.rd(base + r['offset'])[0]
                except (ValueError, IndexError):
                    d[r['name']] = None
    return out


def diff(a, b):
    """Print registers that differ between two dumps; b may be 'reset' for the TRM reset values."""
    def read(path):
        try:
            with open(path) as f:
                return json.load(f)
        except (OSError, ValueError) as e:
            raise SystemExit('trm.py: cannot read the register dump %s: %s' % (path, e))
    A = read(a)
    if b == 'reset':
        B = {inst: {r['name']: r['reset'] for r in load(blk)} for blk, spec in BLOCKS.items() for inst, _ in spec[5]}
    else:
        B = read(b)
    h = lambda v: 'none    ' if v is None else '%08x' % v
    for inst in A:
        for name, v in A[inst].items():
            w = B.get(inst, {}).get(name)
            if v != w:
                print('%-8s %-34s %s -> %s' % (inst, name, h(w), h(v)))


def check(blocks):
    """Compare the reset values in the TRM with the registers of a device in Maskrom, read over SWD."""
    import tempfile
    sys.path.insert(0, HERE)
    import bench
    o = bench.Ocd(os.path.join(tempfile.gettempdir(), 'trm-check-openocd.log'))
    try:
        if not o.halt():
            raise SystemExit('cannot halt core 0')
        total = bad = 0
        for blk in blocks:
            regs = [r for r in load(blk) if r['reset'] is not None]
            for inst, base in BLOCKS[blk][5]:
                wrong = []
                for r in regs:
                    try:
                        v = o.rd(base + r['offset'])[0]
                    except (ValueError, IndexError):
                        wrong.append((r, None))
                        continue
                    if v != r['reset']:
                        wrong.append((r, v))
                total += len(regs)
                bad += len(wrong)
                print('%s: %d registers, %d differ from the TRM reset value' % (inst, len(regs), len(wrong)))
                for r, v in wrong:
                    print('   %#06x %-34s TRM %08x  read %s' % (r['offset'], r['name'], r['reset'], 'FAULT' if v is None else '%08x' % v))
        print('total: %d registers, %d differ' % (total, bad))
        o('resume')
    finally:
        o.close()


def main():
    cmd, args = (sys.argv[1] if len(sys.argv) > 1 else ''), sys.argv[2:]
    unknown = [b for b in args if b not in BLOCKS] if cmd in ('list', 'check') else []
    if unknown:
        raise SystemExit('trm.py: no block %s; blocks: %s' % (unknown[0], ', '.join(BLOCKS)))
    if cmd == 'list' and len(args) == 1:
        for r in load(args[0]):
            print('%#06x %s %s' % (r['offset'], '%08x' % r['reset'] if r['reset'] is not None else '   ?    ', r['name']))
    elif cmd == 'show' and len(args) == 1:
        hit = lookup(args[0])
        for b, r in hit:
            print('[%s]\n%s\n' % (b, r['text']))
        if not hit:
            print('no match')
    elif cmd == 'find' and len(args) == 1:
        pat = regex(args[0])
        hit = [(b, r) for b in BLOCKS for r in load(b) if pat.search(r['text'])]
        for b, r in hit:
            print('%-8s %#06x %s' % (b, r['offset'], r['name']))
        if not hit:
            print('no match')
    elif cmd == 'diff' and len(args) in (1, 2):
        diff(args[0], args[1] if len(args) > 1 else 'reset')
    elif cmd == 'check':
        check(args or list(BLOCKS))
    else:
        raise SystemExit(__doc__)


if __name__ == '__main__':
    main()

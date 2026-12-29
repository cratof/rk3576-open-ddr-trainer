#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Per-line read and write windows of DDR training captures.

  margins.py extract UART.log OUT.txt   cut our trainer's result print out of a console log
  margins.py compare A B                compare group B with group A (values in delay steps)

A and B are each one capture, several separated by commas, or a quoted pattern such as 'runs/margins/open-*.txt'.
A capture is the result print of Rockchip's trainer (print_train_result, read from memory by tools/blob-capture.py)
or the same print of our trainer; a console log that contains our print works too. Captures of one or two
channels with one or two ranks are handled; all captures of a comparison must cover the same channels and ranks.
Each group is averaged per line first, so run-to-run noise is not mistaken for a difference.

A window is the "range" row of the print: the width in delay steps of the passing region of one line (DQ0..DQ7
and DM of each byte). The step length in femtoseconds is the tFS value of the print.
"""
import glob, re, sys

ROWS = ('min', 'mid', 'max', 'range')
LINES = 9                       # DQ0..DQ7 and DM; the write rows have a tenth column that is always 0


def mean(values):
    values = list(values)
    return sum(values) / len(values)


def parse(text, name):
    """One capture -> ({(channel, 'RD' or 'WR', rank, byte, line, row): steps}, {channel: fs per step})."""
    if 'results begin' in text:                 # a console log of our trainer
        text = text[text.index('results begin'):].split('results end')[0]
    r, unit, ch, sec, cs = {}, {}, None, None, 0
    try:
        for l in text.replace('\r', '').split('\n'):
            if 'ch=' in l:
                ch = int(l.split('ch=')[1])
            elif l.startswith('DLL_LOCK'):
                unit[ch] = int(re.search(r'tFS:(\d+)', l)[1])
            elif l.startswith(('RD ', 'WR ')):
                sec, cs = l[:2], 0              # a one-rank print of Rockchip's trainer has no "cs:" line
            elif l.startswith('cs:'):
                cs = int(l[3:])
            elif l[:5].strip() in ROWS and l[5:6] == ':':
                for b, part in enumerate(x for x in l[6:].split(',') if x.strip()):
                    for i, v in enumerate(part.split()[:LINES]):
                        r[ch, sec, cs, b, i, l[:5].strip()] = int(v, 16)
    except (ValueError, TypeError, IndexError):
        raise SystemExit('%s: not a training result print (line %r)' % (name, l))
    # every channel and rank that appears must have all rows of both bytes, for read and for write
    ranks = {k[:1] + k[2:3] for k in r}
    want = {(ch, sec, cs, b, i, row) for ch, cs in ranks for sec in ('RD', 'WR') for b in (0, 1)
            for i in range(LINES) for row in ROWS}
    if not r or set(r) != want or set(unit) != {ch for ch, cs in ranks}:
        raise SystemExit(name + ': incomplete capture')
    return r, unit


def load(path):
    try:
        with open(path, errors='replace') as f:
            return parse(f.read(), path)
    except OSError as e:
        raise SystemExit('margins.py: cannot read %s: %s' % (path, e))


def group(arg):
    """Captures named by arg -> (mean per line, largest minus smallest per line, mean fs per step, count)."""
    paths = []
    for item in arg.split(','):
        found = sorted(glob.glob(item)) if glob.has_magic(item) else [item]
        if not found:
            raise SystemExit('margins.py: no file matches ' + item)
        paths += found
    caps = [load(p) for p in paths]
    keys = caps[0][0].keys()
    for p, c in zip(paths, caps):
        if c[0].keys() != keys:
            raise SystemExit('%s and %s cover different channels or ranks' % (paths[0], p))
    avg = {k: mean(c[0][k] for c in caps) for k in keys}
    spread = {k: max(c[0][k] for c in caps) - min(c[0][k] for c in caps) for k in keys}
    fs = mean(v for c in caps for v in c[1].values())
    return avg, spread, fs, len(caps)


def name(k):
    return 'ch%d %s rank%d byte%d %s' % (k[0], k[1], k[2], k[3], 'DM' if k[4] == 8 else 'DQ%d' % k[4])


def compare(a, b):
    (ma, sa, fa, na), (mb, sb, fb, nb) = group(a), group(b)
    if ma.keys() != mb.keys():
        raise SystemExit('margins.py: group A and group B cover different channels or ranks')
    ks = [k for k in ma if k[5] == 'range']             # the windows
    print('A: %d captures, %.0f fs per step     B: %d captures, %.0f fs per step' % (na, fa, nb, fb))
    print('run-to-run spread of a window inside a group (steps): A mean %.1f max %d, B mean %.1f max %d' % (
        mean(sa[k] for k in ks), max(sa[k] for k in ks), mean(sb[k] for k in ks), max(sb[k] for k in ks)))
    print()
    print('%-22s %8s %8s %8s %10s %10s %14s' % ('windows (steps)', 'A mean', 'B mean', 'B - A', 'A narrow', 'B narrow', 'worst B - A'))

    def row(label, sel):
        wa, wb = [ma[k] for k in sel], [mb[k] for k in sel]
        d = [mb[k] - ma[k] for k in sel]
        print('%-22s %8.1f %8.1f %+8.1f %10.1f %10.1f %+14.1f' % (label, mean(wa), mean(wb), mean(d), min(wa), min(wb), min(d)))
        return wa, wb
    for ch, sec, cs in sorted({k[:3] for k in ks}):
        row('ch%d %s rank%d' % (ch, sec, cs), [k for k in ks if k[:3] == (ch, sec, cs)])
    for sec in ('RD', 'WR'):
        wa, wb = row('all ' + sec, [k for k in ks if k[1] == sec])
        print('%-22s %8.0f %8.0f %+8.0f %10.0f %10.0f   (ps)' % ('', mean(wa) * fa / 1000, mean(wb) * fb / 1000,
              (mean(wb) * fb - mean(wa) * fa) / 1000, min(wa) * fa / 1000, min(wb) * fb / 1000))
    print()
    ka, kb = min(ks, key=lambda k: ma[k]), min(ks, key=lambda k: mb[k])
    print('narrowest line  A: %s, %.1f steps     B: %s, %.1f steps' % (name(ka), ma[ka], name(kb), mb[kb]))
    worse = sorted(ks, key=lambda k: mb[k] - ma[k])[:5]
    print('lines where B is narrowest against A:')
    for k in worse:
        print('  %-28s A %.1f  B %.1f  (%+.1f)' % (name(k), ma[k], mb[k], mb[k] - ma[k]))
    mid = [mb[k] - ma[k] for k in ma if k[5] == 'mid']
    print('window centres, B - A: mean %+.1f, largest %+.1f steps' % (mean(mid), max(mid, key=abs)))


def extract(log, out):
    try:
        with open(log, errors='replace') as f:
            t = f.read().replace('\r', '')
    except OSError as e:
        raise SystemExit('margins.py: cannot read %s: %s' % (log, e))
    m = re.search(r'results begin\n(.*?)results end', t, re.S)
    if not m:
        raise SystemExit('no result print in ' + log)
    parse(m[1], log)                            # refuse an incomplete print before anything is written
    with open(out, 'w') as f:
        f.write('return code: 0\n' + m[1])


def main():
    if len(sys.argv) == 4 and sys.argv[1] == 'extract':
        extract(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 4 and sys.argv[1] == 'compare':
        compare(sys.argv[2], sys.argv[3])
    else:
        raise SystemExit(__doc__)


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Compare two tools/wtrace.py logs of the same program, for example on two boards.

  wtdiff.py A.txt B.txt [-v]

Prints the number of writes in each, the store instructions (code addresses) that write in only one of the
logs, and the register addresses written in only one. With -v also the addresses that both write, but with
different sets of values. tools/wtaddr.py is the comparison for logs of different programs. No hardware is
needed.
"""
import collections, sys


def load(path):
    """The writes of a log as (pc, address, value)."""
    writes = []
    for l in open(path):
        t = l.split()
        if len(t) == 4 and t[1].startswith('W'):        # "PC W32 ADDRESS VALUE"; the rest are comments
            writes.append((int(t[0], 16), int(t[2], 16), int(t[3], 16)))
    return writes


def by_pc(writes):
    d = collections.defaultdict(list)
    for pc, addr, value in writes:
        d[pc].append((addr, value))
    return d


def by_addr(writes):
    d = collections.defaultdict(list)
    for pc, addr, value in writes:
        d[addr].append(value)
    return d


def some(values, limit):
    return ' '.join('%08x' % v for v in sorted(values)[:limit])


def main():
    args = [a for a in sys.argv[1:] if a != '-v']
    if len(args) != 2:
        raise SystemExit(__doc__)
    A, B = load(args[0]), load(args[1])
    print('writes: %d vs %d' % (len(A), len(B)))
    pa, pb = by_pc(A), by_pc(B)
    for name, x, y in (('only in A', pa, pb), ('only in B', pb, pa)):
        print('--- store instructions %s: %d' % (name, len(set(x) - set(y))))
        for pc in sorted(set(x) - set(y)):
            s = x[pc]
            print('  %x  n=%d  first %08x=%08x' % (pc, len(s), s[0][0], s[0][1]))
    aa, ab = by_addr(A), by_addr(B)
    print('--- addresses written only in A: %d, only in B: %d' % (len(set(aa) - set(ab)), len(set(ab) - set(aa))))
    for name, x, y in (('A', aa, ab), ('B', ab, aa)):
        for a in sorted(set(x) - set(y)):
            print('  only %s %08x n=%d vals %s' % (name, a, len(x[a]), some(set(x[a]), 6)))
    if '-v' in sys.argv:
        print('--- addresses with different value sets')
        for a in sorted(set(aa) & set(ab)):
            sa, sb = set(aa[a]), set(ab[a])
            if sa != sb:
                print('  %08x A-only %s | B-only %s' % (a, some(sa - sb, 5), some(sb - sa, 5)))


if __name__ == '__main__':
    main()

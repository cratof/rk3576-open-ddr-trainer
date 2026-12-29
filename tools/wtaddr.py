#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Compare two tools/wtrace.py logs address by address, whatever code did the writing.

  wtaddr.py A.txt B.txt

Prints the addresses written in only one log (with the number of writes and up to eight of the values), and
the addresses where the two logs wrote different sets of values (with the last value of each and the values
only one of them wrote). tools/wtdiff.py compares by code address instead. No hardware is needed.
"""
import collections, sys


def load(path):
    """Address -> list of the values written to it, in the order of the log."""
    writes = collections.OrderedDict()
    for l in open(path):
        t = l.split()
        if len(t) == 4 and t[1].startswith('W'):        # "PC W32 ADDRESS VALUE"; the rest are comments
            writes.setdefault(int(t[2], 16), []).append(int(t[3], 16))
    return writes


def some(values):
    return ' '.join('%08x' % v for v in sorted(values)[:8])


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    A, B = load(sys.argv[1]), load(sys.argv[2])
    for a in sorted(set(A) | set(B)):
        if a not in B:
            print('%08x only A  n=%d  %s' % (a, len(A[a]), some(set(A[a]))))
        elif a not in A:
            print('%08x only B  n=%d  %s' % (a, len(B[a]), some(set(B[a]))))
        elif set(A[a]) != set(B[a]):
            print('%08x last %08x / %08x  A-only: %s | B-only: %s'
                  % (a, A[a][-1], B[a][-1], some(set(A[a]) - set(B[a])), some(set(B[a]) - set(A[a]))))


if __name__ == '__main__':
    main()

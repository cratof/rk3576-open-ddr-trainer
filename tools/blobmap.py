#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Function map of a disassembled first-stage loader, made for studying Rockchip's trainer.

  blobmap.py DDR.S BLOB.bin [TRACE] > map.txt

DDR.S is a disassembly listing with lines "ADDRESS: instruction" (8 hex digits, branch targets as 0x...; the
output of llvm-objdump -d --no-show-raw-insn). BLOB.bin is the binary it was made from. Functions are the
targets of bl instructions, plus the entry. For each one the map gives: address, size in instructions,
callers, callees, the strings it refers to and, with TRACE (a tools/wtrace.py log), how many traced register
writes come from it. No hardware is needed. research/blob/map.txt was made with this.
"""
import bisect, collections, re, sys

BASE = 0x3ff81000       # where the boot ROM loads a 0x471 stage: the address of the first byte of BLOB.bin


def main():
    if len(sys.argv) not in (3, 4):
        raise SystemExit(__doc__)
    with open(sys.argv[2], 'rb') as f:
        blob = f.read()
    ins = []            # (address, instruction text without its comment)
    for l in open(sys.argv[1]):
        m = re.match(r'^([0-9a-f]{8}):\s+(.*)$', l)
        if m:
            ins.append((int(m.group(1), 16), m.group(2).split('//')[0].strip()))
    addrs = {a for a, _ in ins}
    targets = {BASE}
    for a, t in ins:
        m = re.match(r'bl\s+0x([0-9a-f]+)', t)
        if m:
            targets.add(int(m.group(1), 16))
    starts = sorted(t for t in targets if t in addrs)

    def fn(a):
        """Start address of the function that contains address a."""
        i = bisect.bisect_right(starts, a) - 1
        return starts[i] if i >= 0 else None

    def cstr(a):
        """The printable C string at address a, if there is one of 3 to 119 characters."""
        o = a - BASE
        if not 0 <= o < len(blob):
            return None
        s = blob[o:blob.find(b'\0', o)]
        if 3 <= len(s) < 120 and all(32 <= c < 127 or c in (10, 13) for c in s):
            return s.decode().replace('\n', '\\n').replace('\r', '')

    callers = collections.defaultdict(set)
    callees = collections.defaultdict(set)
    strs = collections.defaultdict(list)
    size = collections.Counter()
    adrp = {}           # register -> page address of the last adrp seen
    for a, t in ins:
        f = fn(a)
        size[f] += 1
        m = re.match(r'bl?\s+0x([0-9a-f]+)', t)
        if m:
            d = int(m.group(1), 16)
            # bl is a call; a plain b to the start of another function is a tail call and counts as one too
            if d in targets and (t.startswith('bl') or fn(d) != f):
                callees[f].add(d)
                callers[d].add(f)
        # a string reference is adrp + add of the low 12 bits
        m = re.match(r'adrp\s+(x\d+), 0x([0-9a-f]+)', t)
        if m:
            adrp[m.group(1)] = int(m.group(2), 16)
        m = re.match(r'add\s+(x\d+), (x\d+), #0x([0-9a-f]+)$', t)
        if m and m.group(2) in adrp:
            s = cstr(adrp[m.group(2)] + int(m.group(3), 16))
            if s and s not in strs[f]:
                strs[f].append(s)
    writes = collections.Counter()
    if len(sys.argv) > 3:
        for l in open(sys.argv[3]):
            p = l.split()
            if len(p) >= 4 and not l.startswith('#'):
                writes[fn(int(p[0], 16))] += 1
    for s in starts:
        print('%x  %4d insns  %6d writes  callers: %s'
              % (s, size[s], writes[s], ' '.join('%x' % c for c in sorted(callers[s])) or '-'))
        if callees[s]:
            print('    calls: ' + ' '.join('%x' % c for c in sorted(callees[s])))
        for x in strs[s]:
            print('    "%s"' % x)


if __name__ == '__main__':
    main()

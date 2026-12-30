#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""summary.py DIR: table from the speed logs (blob-speed-N.log, open-speed-N.log) in DIR. Per measurement: median
and range of the vendor trainer and of the open trainer, the difference of the medians and the number of values."""
import glob, re, statistics, sys, collections

d = sys.argv[1]
val = collections.defaultdict(lambda: collections.defaultdict(list))   # metric -> trainer -> values
order = []
for path in sorted(glob.glob(d + '/*-speed-*.log')):
    trainer = re.search(r'(\w+)-speed-\d+\.log', path).group(1)
    txt = open(path, errors='replace').read()
    if '== end' not in txt:
        print('incomplete:', path); continue
    sect = None
    for line in txt.splitlines():
        if re.match(r'== (boot|info|temp|tinymembench|stream|dmesg|end)', line):
            sect = line[3:]; page = ''
            m = re.match(r'stream (.*) run \d', sect)
            sect = 'STREAM ' + m.group(1) if m else sect
            continue
        if sect and sect.startswith('tinymembench'):
            if 'MADV_' in line: page = 'huge pages' if 'MADV_HUGEPAGE' in line else '4K pages'
            m = re.match(r'\s*(.+?)\s+:\s+([\d.]+) MB/s', line)
            if m: key = 'tmb ' + m.group(1)
            else:
                m = re.match(r'\s*(\d+) :\s+([\d.]+) ns\s+/\s+([\d.]+) ns', line)
                if not m or int(m.group(1)) < (1 << 24): continue
                key = 'tmb random read %d MB, %s (ns)' % (int(m.group(1)) >> 20, page)
            v = float(m.group(2))
        elif sect and sect.startswith('STREAM'):
            m = re.match(r'(Copy|Scale|Add|Triad):\s+([\d.]+)', line)
            if not m: continue
            key = '%s %s' % (sect, m.group(1)); v = float(m.group(2))
        else:
            continue
        if key not in order: order.append(key)
        val[key][trainer].append(v)

print('%-58s %10s %17s %10s %17s %7s' % ('metric', 'vendor', 'range', 'open', 'range', 'diff'))
for key in order:
    b, o = val[key].get('blob', []), val[key].get('open', [])
    if not b or not o: continue
    mb, mo = statistics.median(b), statistics.median(o)
    print('%-58s %10.1f %8.1f-%-8.1f %10.1f %8.1f-%-8.1f %+6.2f%%  n=%d/%d' % (
        key, mb, min(b), max(b), mo, min(o), max(o), (mo / mb - 1) * 100, len(b), len(o)))

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Write registers over SWD between the two stages of a loader, then show what the retention check finds.

  xplant.py LOADER [ADDR=VALUE]... [@FILE]...

LOADER has a DDR trainer as first stage and the retention check ret472 (`make ret472`) as second. When the
trainer returns to the boot ROM, the given 32-bit values (hex) are written to the given addresses; a FILE has
one "ADDR VALUE" pair per line, # starts a comment line. Then the boot ROM starts ret472 and its RET472 lines
are printed. This shows whether a set of register values, for example taken from the other trainer, changes
whether the memory keeps its data. The console and OpenOCD logs go to a folder in runs/.
"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import bench as b


def main():
    if len(sys.argv) < 2 or not os.path.isfile(sys.argv[1]):
        raise SystemExit(__doc__)
    pokes = []
    for arg in sys.argv[2:]:
        if arg.startswith('@'):
            with open(arg[1:]) as f:
                for l in f:
                    if l.strip() and not l.startswith('#'):
                        pokes.append((int(l.split()[0], 16), int(l.split()[1], 16)))
        else:
            addr, _, value = arg.partition('=')
            pokes.append((int(addr, 16), int(value, 16)))
    d = b.run_dir('xplant')
    o = up = None
    uart = b.Uart(os.path.join(d, 'uart.log'))
    try:
        b.maskrom(uart)
        o = b.Ocd(os.path.join(d, 'openocd.log'))
        if not o.halt():
            raise SystemExit('no halt')
        o('bp %#x 4 hw' % b.ROM_RETURN)
        o('resume')
        up = b.upload(sys.argv[1], d)
        if not o.wait_halt(120):
            raise SystemExit('the first stage did not return in 120 s')
        for addr, value in pokes:
            o.wr(addr, value)
        print('%d registers written' % len(pokes), flush=True)
        o('rbp %#x' % b.ROM_RETURN)
        o('resume')
        o.close()
        o = None
        uart.wait_for('RET472 done', 90)
        for l in uart.text().splitlines():
            if 'RET472' in l:
                print(l.strip())
    finally:
        if up and up.poll() is None:
            up.terminate()
        if o:
            o.close()
        uart.close()


if __name__ == '__main__':
    main()

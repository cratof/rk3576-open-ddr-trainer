#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Run a loader and log every arrival of core 0 at one code address of its first stage.

  blobhits.py LOADER ADDR [MAX [REG...]]

Made for studying Rockchip's trainer. For each of up to MAX arrivals (default 40) at the hex address ADDR it
prints the link register, the named core registers (default x0 to x4), MSTR0 of DDRCTL0, CLKMODE_CON of
DDRPHY0, and the console text since the previous arrival. Ends when the stage returns to the boot ROM.
The console and OpenOCD logs go to a folder in runs/.
"""
import os, re, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bench as b

MSTR0 = 0x28000000 + 0x10000        # DDRCTL0 MSTR0: memory type, active ranks
CLKMODE_CON = 0x2a020000 + 0x0a94   # DDRPHY0 CLKMODE_CON: clock ratio, which tells the operating point


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    loader, addr = sys.argv[1], int(sys.argv[2], 16)
    limit = int(sys.argv[3]) if len(sys.argv) > 3 else 40
    names = sys.argv[4:] or ['x0', 'x1', 'x2', 'x3', 'x4']
    if not os.path.isfile(loader):
        raise SystemExit('loader not found: ' + loader)
    d = b.run_dir('blobhits')
    uart = b.Uart(os.path.join(d, 'uart.log'))
    o = up = None
    try:
        b.maskrom(uart)
        o = b.Ocd(os.path.join(d, 'openocd.log'))
        if not o.halt():
            raise SystemExit('no halt')
        o('bp %#x 4 hw' % b.ROM_RETURN)
        o('bp %#x 4 hw' % addr)
        o('resume')
        mark = len(uart.buf)
        up = b.upload(loader, d)
        for n in range(1, limit + 1):
            if not o.wait_halt(60):
                print('no halt')
                break
            r = o.regs(['pc', 'x30'] + names)
            time.sleep(.05)
            txt = re.sub(r'[^\x20-\x7e\n]', '', bytes(uart.buf[mark:]).decode('latin1')).strip()
            mark = len(uart.buf)
            if txt:
                print('   uart:', txt.replace('\n', ' | ')[-300:])
            if r['pc'] != addr:
                print('stopped at %#x' % r['pc'])
                break
            print('%3d lr %x %s mstr0 %08x clkmode %x' % (n, r['x30'], ' '.join('%s=%x' % (k, r[k]) for k in names),
                                                       o.rd(MSTR0)[0], o.rd(CLKMODE_CON)[0]))
            o('rbp %#x' % addr)     # step off the breakpoint, set it again, go on
            o('step')
            o('bp %#x 4 hw' % addr)
            o('resume')
    finally:
        if up and up.poll() is None:
            up.terminate()
        if o:
            o.close()
        uart.close()
    print('logs in', os.path.relpath(d))


if __name__ == '__main__':
    main()

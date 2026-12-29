#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Trace the register writes of a payload with hardware watchpoints.

  wtrace.py LOADER.bin OUT.txt [--set all|ddr0|ddr1|soc] [--stop ADDR[:N]] [--mark ADDR]... [--max N]

Core 0 stops on every store into the watched blocks. The tool logs pc, address and value, performs the
store itself over SWD, skips the instruction and resumes. --mark logs arrivals at a code address.
--stop ends the run at the Nth arrival at an address. Slow: about 10 writes a second (a full run of the vendor trainer takes about 40 minutes).

OUT.txt has one line per store: "PC W<bits> ADDRESS VALUE" in hex. Lines that start with # are console output
of the payload and events (marks, the return to the boot ROM). tools/annot.py adds register names,
tools/wtdiff.py and tools/wtaddr.py compare two traces. The console and OpenOCD logs go to a folder in runs/.
"""
import argparse, os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bench as b

# What to watch: up to four (base address, log2 of the size) pairs, one per watchpoint of the core. A base
# must be a multiple of the size. Block names and sizes are from the address map in TRM part 1.
SETS = {
    'all': [(0x28000000, 24),       # DDRCTL0, 16 MB
            (0x29000000, 24),       # DDRCTL1, 16 MB
            (0x26000000, 25),       # 32 MB with all GRF, IOC and CRU blocks and the PMU
            (0x2a020000, 17)],      # DDRPHY0 and DDRPHY1, 64 KB each
    'ddr0': [(0x28000000, 24),      # DDRCTL0
             (0x2a020000, 16),      # DDRPHY0
             (0x26012000, 12),      # DDR_GRF: the first 4 KB of its 8 KB; all documented registers are below 0x600
             (0x27228000, 15)],     # DDR0_CRU, 32 KB
    'ddr1': [(0x29000000, 24),      # DDRCTL1
             (0x2a030000, 16),      # DDRPHY1
             (0x26012000, 12),      # DDR_GRF, as above
             (0x27230000, 15)],     # DDR1_CRU, 32 KB
    'soc': [(0x27200000, 16),       # CRU and PPLL_CRU, 32 KB each
            (0x26024000, 13),       # PMU0_GRF, 8 KB
            (0x26026000, 12),       # PMU1_GRF: the first 4 KB of its 8 KB; all documented registers are below 0x400
            (0x27380000, 16)],      # 64 KB that the TRM's address map leaves out; its PMU entry is 0x27360000
}

# Debug registers of core 0 on the debug bus (target rk.apb of tools/maskrom-core0.cfg). In the Armv8 external
# debug register map, watchpoint n has its address in DBGWVRn_EL1 at 0x800 + 16 n (two words) and its control
# in DBGWCRn_EL1 at 0x808 + 16 n.
DBG = 0x81010000
# DBGWCR fields: MASK [28:24] = number of low address bits to ignore; HMC [13] = 1 with PAC [2:1] = 3: match in
# every exception level; BAS [12:5] = 0xff: all eight bytes; LSC [4:3] = 2: stores only; E [0]: enable.
def wcr(size_bits):
    return size_bits << 24 | 1 << 13 | 0xff << 5 | 2 << 3 | 3 << 1 | 1


def sx(v, bits):
    """Sign-extend a field of the given width."""
    return v - (1 << bits) if v >> (bits - 1) else v


def decode(i):
    """Decode an A64 store instruction.

    Returns (size in bytes, [rt...], rn, kind, imm, rm, ext), or None for anything else. kind is the address
    form: 'off' base + imm, 'pre' the same with write-back, 'post' base, then base += imm, 'reg' base +
    (rm << imm) with rm extended as ext says. Register 31 is sp as rn and the zero register as rt.
    """
    if i & 0x3f000000 == 0x39000000 and (i >> 22) & 3 == 0:          # STR/STRH/STRB, unsigned offset
        sz = 1 << (i >> 30)
        return sz, [i & 31], (i >> 5) & 31, 'off', ((i >> 10) & 0xfff) * sz, None, None
    if i & 0x3f200000 == 0x38000000 and (i >> 22) & 3 == 0:          # STUR, pre-index, post-index
        sz = 1 << (i >> 30)
        kind = {0: 'off', 1: 'post', 3: 'pre'}.get((i >> 10) & 3)
        if kind:
            return sz, [i & 31], (i >> 5) & 31, kind, sx((i >> 12) & 0x1ff, 9), None, None
    if i & 0x3f200c00 == 0x38200800 and (i >> 22) & 3 == 0:          # STR, register offset
        sz = 1 << (i >> 30)
        shift = (i >> 30) if (i >> 12) & 1 else 0
        return sz, [i & 31], (i >> 5) & 31, 'reg', shift, (i >> 16) & 31, (i >> 13) & 7
    if i & 0x7fc00000 in (0x29000000, 0x29800000, 0x28800000):       # STP, 32 or 64 bits
        sz = 8 if i >> 31 else 4
        kind = {0x29000000: 'off', 0x29800000: 'pre', 0x28800000: 'post'}[i & 0x7fc00000]
        return sz, [i & 31, (i >> 10) & 31], (i >> 5) & 31, kind, sx((i >> 15) & 0x7f, 7) * sz, None, None
    return None


def xreg(n):
    return 'sp' if n == 31 else 'x%d' % n


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('loader')
    ap.add_argument('out')
    ap.add_argument('--set', default='all', choices=sorted(SETS), help='which blocks to watch (default: all)')
    ap.add_argument('--stop', metavar='ADDR[:N]', help='end the run at the Nth arrival at this hex code address')
    ap.add_argument('--mark', action='append', default=[], metavar='ADDR',
                    help='log every arrival at this hex code address with x0..x4')
    ap.add_argument('--max', type=int, default=200000, metavar='N', help='end after N stores (default: 200000)')
    a = ap.parse_args()
    if not os.path.isfile(a.loader):
        ap.error('loader not found: ' + a.loader)
    stop, nth = None, 0
    if a.stop:
        addr, _, count = a.stop.partition(':')
        stop, nth = int(addr, 16), int(count or 1)
    marks = [int(m, 16) for m in a.mark]

    d = b.run_dir('wtrace')
    out = open(a.out, 'w')
    uart = b.Uart(os.path.join(d, 'uart.log'))
    o = up = None
    insns = {}                  # pc -> instruction word, read once
    n = 0
    t0 = time.time()

    def watchpoints(on):
        for k, (base, bits) in enumerate(SETS[a.set]):
            o('rk.apb mww %#x %#x' % (DBG + 0x800 + 16 * k, base))
            o('rk.apb mww %#x 0' % (DBG + 0x804 + 16 * k))
            o('rk.apb mww %#x %#x' % (DBG + 0x808 + 16 * k, wcr(bits) if on else 0))

    def step_over(pc=None):
        """Execute the instruction core 0 stands on, with the watchpoints (and a breakpoint at pc) out of the way."""
        watchpoints(False)
        if pc is not None:
            o('rbp %#x' % pc)
        o('step')
        if pc is not None:
            o('bp %#x 4 hw' % pc)
        watchpoints(True)
        o('resume')

    try:
        b.maskrom(uart)
        o = b.Ocd(os.path.join(d, 'openocd.log'))
        if not o.halt():
            raise SystemExit('no halt')
        o('bp %#x 4 hw' % b.ROM_RETURN)
        for m in marks + ([stop] if stop else []):
            o('bp %#x 4 hw' % m)
        watchpoints(True)
        o('resume')
        mark = len(uart.buf)
        up = b.upload(a.loader, d)
        while n < a.max:
            deadline = time.time() + 60
            while o.state() != 'halted':
                if time.time() > deadline:
                    raise SystemExit('no halt in 60 s')
            if len(uart.buf) > mark:        # console output since the last stop, as comment lines
                txt = bytes(uart.buf[mark:]).decode('latin1')
                mark = len(uart.buf)
                for l in txt.splitlines():
                    if l.strip():
                        out.write('# uart: %s\n' % ''.join(c for c in l if ' ' <= c <= '~'))
            pc = o.regs(['pc'])['pc']
            if pc == b.ROM_RETURN:
                out.write('# returned to the boot ROM\n')
                break
            if pc == stop or pc in marks:
                r = o.regs(['x0', 'x1', 'x2', 'x3', 'x4'])
                out.write('# at %x: %s\n' % (pc, ' '.join('%s=%x' % kv for kv in r.items())))
                if pc == stop:
                    nth -= 1
                    if nth <= 0:
                        break
                step_over(pc)
                continue
            # A watchpoint: the core stands on the store instruction, which has not taken effect
            if pc not in insns:
                insns[pc] = o.rd(pc)[0]
            dec = decode(insns[pc])
            if not dec:
                out.write('%x ?? insn %08x (stepped)\n' % (pc, insns[pc]))
                step_over()
                n += 1
                continue
            sz, rts, rn, kind, imm, rm, ext = dec
            names = {xreg(rn)} | {'x%d' % r for r in rts if r != 31} | ({'x%d' % rm} if rm is not None else set())
            r = o.regs(sorted(names))
            base = r[xreg(rn)]
            if kind == 'reg':
                index = r['x%d' % rm]
                if ext in (2, 6):           # UXTW, SXTW: the index is a 32-bit register
                    index &= 0xffffffff
                if ext == 6:
                    index = sx(index, 32)
                addr = (base + (index << imm)) & (2**64 - 1)
            else:
                addr = base if kind == 'post' else base + imm
            # The tool does the store, with any write-back of the base register, and continues behind it
            for j, rt in enumerate(rts):
                v = (r['x%d' % rt] if rt != 31 else 0) & ((1 << (8 * sz)) - 1)
                o.wr(addr + j * sz, v, 8 * sz)
                out.write('%x W%d %08x %08x\n' % (pc, 8 * sz, addr + j * sz, v))
                n += 1
            if kind in ('pre', 'post'):
                o('reg %s %#x' % (xreg(rn), base + imm))
            o('reg pc %#x' % (pc + 4))
            o('resume')
            if n % 200 == 0:
                out.flush()
        out.write('# %d writes in %.0f s\n' % (n, time.time() - t0))
    finally:
        out.close()
        if up and up.poll() is None:
            up.terminate()
        if o:
            try:
                watchpoints(False)
            except Exception:
                pass
            o.close()
        uart.close()
    print('%d writes, %.0f s, %s (logs in %s)' % (n, time.time() - t0, a.out, os.path.relpath(d)))


if __name__ == '__main__':
    main()

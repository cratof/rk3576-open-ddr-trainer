#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Read the per-line training results of Rockchip's trainer from a board, over SWD.

  blob-capture.py OUT.txt

Core 0 must be stopped at the trainer's return to the boot ROM with OpenOCD still running: run the loader
with `tools/run.py LOADER --keep` first (tools/capture-margins.sh does both). OUT.txt gets the same kind of
text our trainer prints on the console, the input of tools/margins.py.

How it works. The trainer has a function that prints the result table of one channel. This tool calls it
once per channel: it sets the core's registers for the call, with the return address on the breakpoint at the
boot ROM return, and resumes. A second breakpoint is on the trainer's printf. At each stop there, the format
string and the arguments are read from the core and the text is formatted on the host; the printf itself is
skipped by setting pc to x30. At the end every register is put back, so the core is again stopped at the
return and the capture can be repeated.

Only RAM is written: the core's registers, and what the called function puts on its stack. The addresses
below are those of the trainer ddr-v1.15-b56024d209; any other version is refused.
"""
import os, re, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bench as b

# Addresses inside the trainer, which the boot ROM loads at 0x3ff81000
PRINTF = 0x3ff91918     # its printf
RESULT = 0x3ff83558     # prints the results of one channel: x0 = channel, x1 = the pointer stored at CTX
CTX = 0x3ff94a58        # this word holds the address of the parameters of the set point trained last
VER_AT, VER = 0x3ff91fe0, b'ddr-v1.15-b56024d209'   # the version string, checked before anything else
RET = b.ROM_RETURN
REGS = ['x%d' % i for i in range(31)] + ['sp', 'pc', 'cpsr']


def capture(o):
    """Return the result text of both channels. o is a bench.Ocd on a core stopped at the trainer's return."""
    strings = {}

    def cstring(addr):
        if addr not in strings:
            strings[addr] = bytes(o.rd(addr, 96, 8)).split(b'\0')[0].decode('latin1')
        return strings[addr]

    def fmt(template, args):
        """printf formatting on the host, for the conversions the trainer uses: d x X u s c with a width."""
        it = iter(args)

        def one(m):
            v = next(it)
            if m[2] == 's':
                return cstring(v)
            if m[2] == 'c':
                return chr(v & 255)
            v &= 0xffffffff
            if m[2] == 'd' and v >> 31:
                v -= 1 << 32
            return ('%' + m[1] + m[2]) % v
        return re.sub(r'%([0-9\-]*)l*([dxXusc])', one, template)

    if bytes(o.rd(VER_AT, len(VER), 8)) != VER:
        raise SystemExit('unknown trainer version, addresses would be wrong')
    saved = o.regs(REGS)
    if saved['pc'] != RET:
        raise SystemExit("core is at %#x, not at the trainer's return" % saved['pc'])
    ctx = o.rd(CTX)[0]
    out = 'return code: %d\n' % (saved['x0'] & 0xffffffff)
    o('rbp all')
    o('bp %#x 4 hw' % RET)
    o('bp %#x 4 hw' % PRINTF)
    # Runs inside OpenOCD, to save a round trip per printf call: resume up to n times; at each stop note the
    # registers, and if the stop is at printf return from it at once (pc = x30).
    o('proc grab {n} { set r {}; for {set i 0} {$i<$n} {incr i} { resume; wait_halt 2000; '
      'set d [get_reg {pc x0 x1 x2 x3 x4 x5 x6 x7 x30}]; lappend r $d; '
      'if {[dict get $d pc] != %#x} break; set_reg [list pc [dict get $d x30]] }; return $r }' % PRINTF)
    try:
        for ch in (0, 1):
            o.set_regs({'x0': ch, 'x1': ctx, 'x30': RET, 'sp': saved['sp'], 'pc': RESULT})
            t0 = time.time()
            done = False
            while not done:
                if time.time() - t0 > 60:
                    raise SystemExit('capture timed out')
                stops = re.findall(r'\{([^{}]*pc[^{}]*)\}', o('grab 25'))
                if not stops:
                    raise SystemExit('no data from OpenOCD')
                for words in stops:
                    words = words.split()
                    r = {words[i]: int(words[i + 1], 0) for i in range(0, len(words), 2)}
                    if r['pc'] == RET:          # the function has returned
                        done = True
                        break
                    if r['pc'] != PRINTF:
                        raise SystemExit('unexpected stop at %#x' % r['pc'])
                    out += fmt(cstring(r['x0']), [r['x%d' % i] for i in range(1, 8)])
    finally:
        if o.state() != 'halted':
            o('halt')
        o('rbp all')
        o('bp %#x 4 hw' % RET)
        o.set_regs(saved)
    if out.count('range:') not in (4, 8):       # read and write, two channels, one or two ranks
        raise SystemExit('incomplete capture')
    return out


def main():
    if len(sys.argv) != 2 or sys.argv[1].startswith('-'):
        raise SystemExit(__doc__)
    o = b.Ocd(attach=True, timeout=60)          # one `grab 25` can take 50 s
    try:
        out = capture(o)
    finally:
        o.close()
    with open(sys.argv[1], 'w') as f:
        f.write(out)
    print('saved', sys.argv[1], '|', out.splitlines()[0])


if __name__ == '__main__':
    main()

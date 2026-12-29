#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Run a loader on the bench board and report pass or fail.

  run.py LOADER.bin [--label NAME] [--expect REGEX]... [--timeout S] [--dump] [--stop ADDR[:N]]
                    [--go SECONDS [--go-expect REGEX]... [--go-until REGEX]] [--keep] [--boot]

Enters a fresh Maskrom session (tools/bench.py: on the 8 GB board a running Linux is shut down cleanly first),
starts OpenOCD, uploads LOADER with rkdeveloptool and waits for its first stage, the 0x471 payload, to return
to the boot ROM. PASS needs: the return within the timeout, x0 = 0, and every --expect pattern in the console
output of the payload. With --go the boot ROM is then left to start the loader's second stage, and every
--go-expect pattern must appear on the console as well.

The record of the run goes to a new folder under runs/: uart.log, openocd.log, result.json (verdict, reasons,
core registers at the stop), with --dump also regs.json. The last line printed is PASS or FAIL with that
folder. Exit status: 0 pass, 1 fail.
"""
import argparse, json, os, re, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bench as b

REGS = ['x%d' % i for i in range(31)] + ['sp', 'pc', 'cpsr']


def parse_args():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('loader', help='loader file as made by tools/mkldr.py or by a vendor')
    ap.add_argument('--label', default='run', help='name of the run, part of the folder name (default: run)')
    ap.add_argument('--expect', action='append', default=[], metavar='REGEX',
                    help='the console output of the payload must contain this; may be given several times')
    ap.add_argument('--timeout', type=float, default=30, metavar='S',
                    help='longest wait for the return to the boot ROM, in seconds (default: 30)')
    ap.add_argument('--dump', action='store_true',
                    help='save all DDR registers after the payload (regs.json); needs the TRM text in ref/')
    ap.add_argument('--stop', metavar='ADDR[:N]',
                    help='stop at the Nth arrival at this hex address inside the payload instead of at its '
                         'return, for a register dump of a state on the way')
    ap.add_argument('--go', type=float, metavar='SECONDS',
                    help='after a good return let the boot ROM load and start the second stage, and record '
                         'the console for this long')
    ap.add_argument('--go-expect', action='append', default=[], metavar='REGEX',
                    help='the console must show this after --go; may be given several times')
    ap.add_argument('--go-until', metavar='REGEX',
                    help='end the --go wait as soon as the console shows this')
    ap.add_argument('--keep', action='store_true',
                    help='after a pass leave OpenOCD running and core 0 halted, for tools/lab.py and '
                         'tools/blob-capture.py')
    ap.add_argument('--boot', action='store_true',
                    help="power the board on normally afterwards and wait for its Linux (BOARD = '8gb' only)")
    a = ap.parse_args()
    if not os.path.isfile(a.loader):
        ap.error('loader not found: ' + a.loader)
    if a.boot and b.BOARD != '8gb':
        ap.error("--boot is only implemented for BOARD = '8gb'")
    a.stop_addr, a.stop_nth = None, 0
    if a.stop:
        addr, _, nth = a.stop.partition(':')
        a.stop_addr, a.stop_nth = int(addr, 16), int(nth or 1)
    return a


def main():
    a = parse_args()
    stop, nth = a.stop_addr, a.stop_nth
    d = b.run_dir(a.label)
    res = {'loader': os.path.abspath(a.loader), 'label': a.label, 'pass': False, 'why': []}
    why = res['why']
    uart = b.Uart(os.path.join(d, 'uart.log'))
    ocd = up = None
    mark = 0                    # console bytes before this are older than the upload

    def console():
        return bytes(uart.buf[mark:]).decode('latin1')

    try:
        b.maskrom(uart)
        ocd = b.Ocd(os.path.join(d, 'openocd.log'))
        if not ocd.halt():
            raise SystemExit('could not halt core 0')
        pc = ocd.regs(['pc'])['pc']
        if pc >= 0x10000:
            raise SystemExit('core at %#x, not in the boot ROM' % pc)
        ocd('bp %#x 4 hw' % b.ROM_RETURN)
        ocd('resume')
        mark = len(uart.buf)
        t0 = time.time()
        up = b.upload(res['loader'], d, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if stop:
            ocd('bp %#x 4 hw' % stop)
        returned = ocd.wait_halt(a.timeout)
        while returned and stop and ocd.regs(['pc'])['pc'] == stop and nth > 1:
            nth -= 1            # not yet the arrival asked for: step off the breakpoint and go on
            ocd('rbp %#x' % stop)
            ocd('step')
            ocd('bp %#x 4 hw' % stop)
            ocd('resume')
            returned = ocd.wait_halt(a.timeout)
        res['seconds'] = round(time.time() - t0, 2)
        if not returned:
            why.append('no return to the boot ROM in %g s' % a.timeout)
            ocd.halt()
        r = ocd.regs(REGS)
        res['regs'] = {k: '%#x' % v for k, v in r.items()}
        if returned and r['pc'] != (stop or b.ROM_RETURN):
            why.append('stopped at %#x' % r['pc'])
        if returned and not stop and r['x0'] & 0xffffffff:
            why.append('return code %d' % (r['x0'] & 0xffffffff))
        time.sleep(.2)          # the last console bytes
        out = console()
        res['uart_bytes'] = len(out)
        for e in a.expect:
            if not re.search(e, out):
                why.append('UART output lacks /%s/' % e)
        res['pass'] = not why
        if a.dump:
            # The register names come from a local text copy of the TRM (research/SOURCES.md). A run without
            # it is still a valid test.
            try:
                import trm
                regs = trm.dump(ocd)
                with open(os.path.join(d, 'regs.json'), 'w') as f:
                    json.dump(regs, f, indent=0)
            except (FileNotFoundError, SystemExit) as e:
                print('register dump skipped:', e)
        ocd('rbp all')
        if a.go and res['pass']:
            # The boot ROM goes on: it takes the second stage from rkdeveloptool and starts it
            ocd('resume')
            ocd.close()
            ocd = None
            try:
                up.wait(120)
            except subprocess.TimeoutExpired:
                why.append('second stage upload did not finish')
            deadline = time.time() + a.go
            while time.time() < deadline:
                if a.go_until and re.search(a.go_until, console()):
                    time.sleep(.5)      # the rest of that line
                    break
                time.sleep(min(.5, max(0, deadline - time.time())))
            out = console()
            for e in a.go_expect:
                if not re.search(e, out):
                    why.append('console lacks /%s/ after the second stage' % e)
            res['pass'] = not why
        try:
            up.wait(3)
        except subprocess.TimeoutExpired:
            up.terminate()
        res['upload'] = (up.stdout.read() or '').strip()[-200:]
    except SystemExit as e:
        why.append(str(e))
        res['pass'] = False
    except Exception as e:      # for example OpenOCD gone: still a recorded FAIL, not a bare traceback
        why.append('%s: %s' % (type(e).__name__, e))
        res['pass'] = False
    finally:
        if up and up.poll() is None:
            up.terminate()
        if ocd and a.keep and res['pass']:
            print('OpenOCD left running, pid', ocd.detach())
        elif ocd:
            ocd.close()
        uart.close()
        with open(os.path.join(d, 'result.json'), 'w') as f:
            json.dump(res, f, indent=1)
    print('---- UART ----')
    print(re.sub(r'[^\x20-\x7e\n]', '', console()).strip()[-(9000 if a.go else 3000):])
    print('--------------')
    print('%s %s (%s)  %s' % ('PASS' if res['pass'] else 'FAIL', a.label,
                              '; '.join(why) or 'x0=0, %.1f s' % res.get('seconds', 0), os.path.relpath(d)))
    if a.boot:
        b.log('booting the installed Linux')
        b.log('SSH up, uptime %.0f s' % b.normal_boot())
    sys.exit(0 if res['pass'] else 1)


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Stop U-Boot's autoboot on the CPU console, then type commands.

  uboot-keys.py SECONDS [COMMAND...]

Sends the key 's' every 10 ms for SECONDS, then Ctrl-C, then each COMMAND with Enter, 15 s apart. A key every
100 ms can miss the autoboot window. Everything goes by the clock: the console is not read, because
tools/run.py records it at the same time (tools/ufs-boot.sh starts both). SECONDS must cover the time from
the start of this script to U-Boot's prompt, and 15 s must be enough for each command.
"""
import os, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bench as b


def main():
    try:
        seconds = float(sys.argv[1])
    except (IndexError, ValueError):
        raise SystemExit(__doc__)
    fd = b.open_serial(b.uart_dev(), b.UART_BAUD)
    end = time.time() + seconds
    while time.time() < end:
        os.write(fd, b's')
        time.sleep(.01)
    os.write(fd, b'\x03')
    time.sleep(.5)
    for command in sys.argv[2:]:
        os.write(fd, command.encode() + b'\r')
        time.sleep(15)
    os.close(fd)


if __name__ == '__main__':
    main()

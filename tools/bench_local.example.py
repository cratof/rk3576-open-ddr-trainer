# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
"""Example of the bench settings that tools/bench.py reads.

Copy this file to tools/bench_local.py, which git ignores, and put in the values of your bench. A second
bench on the same host gets a file of its own anywhere, named by the environment variable BENCH_LOCAL:

  BENCH_LOCAL=~/bench-b.py python3 tools/run.py ...

The file is Python. Every upper-case name must be one of the settings below; bench.py stops at any other,
so a mistyped name is noticed. Names that start with an underscore or a lower-case letter are the file's
own. A setting that is left out keeps the default shown in tools/bench.py. `python3 tools/bench.py` lists
the settings in effect. All device names, commands and addresses below are made up.
"""

# ---- Every bench ----
BOARD = 'rock4d'                    # how CPU power is switched: '8gb' or 'rock4d', see the two blocks below
UART_DEV = '/dev/ttyUSB0'           # serial device of the CPU console (UART0, 1500000 baud). A pattern that
                                    # matches exactly one device also works: '/dev/serial/by-id/usb-*-if00'
RKDEVELOPTOOL = 'rkdeveloptool'     # name or path. With several boards in Maskrom mode at once it has to be a
                                    # wrapper script that picks this board
OPENOCD = 'openocd'                 # name or path of a build that knows the RK3576 (docs/bench.md)
# OCD_CFG = '/home/me/bench/my-adapter.cfg'   # OpenOCD configuration, if the SWD adapter is not the FT2232H of
                                    # tools/maskrom-core0.cfg. It must define the targets core0 and rk.apb as
                                    # that file does. A list of files is given to OpenOCD in its order
# OCD_TCL_PORT = 6667               # for a second bench with OpenOCD on the same host: each needs its own port
SSH_HOST = 'dut'                    # the Linux installed on the board, as `ssh` reaches it without a password:
                                    # a Host entry of ~/.ssh/config, or user@address
# RUNS_DIR = '/home/me/ddr-runs'    # where the record of every run goes; default: runs/ in the repository

# ---- BOARD = 'rock4d': relays on the power input and across the Maskrom button ----
# One command of your own cuts power, holds the Maskrom button, restores power and releases the button.
# It must exit with status 0 only if it has done so.
RELAY_MASKROM_CMD = ['python3', 'relay.py', 'maskrom']     # a list of arguments, or one string for the shell
RELAY_DIR = '/home/me/relays'       # folder to run it in; leave out to run it in the current folder
PING_HOST = '192.0.2.10'            # address of the board's Linux. While it answers ping, power is not cut:
                                    # shut Linux down first. '' goes without this check

# ---- BOARD = '8gb': a power controller on the board with a command console ----
# The controller switches the CPU's power rails and drives its Maskrom strap. bench.py types these commands
# on its serial console and reads the replies. Before power is cut, a Linux that answers on SSH_HOST is
# shut down with `sudo systemctl poweroff`.
# BOARD = '8gb'
# CTRL_DEV = '/dev/ttyACM1'                   # serial device of that console; may be a pattern like UART_DEV
# CTRL_STATUS_CMD = 'power status'            # asks what the CPU is doing
# CTRL_STATUS_RE = r'cpu power: on, (\S+)'    # the reply while the CPU has power; group 1 is the mode
# CTRL_OFF_RE = r'cpu power: off'             # the reply while it has none
# CTRL_OFF_CMD = 'power off'                  # cuts CPU power
# CTRL_MASKROM_CMD = 'power on maskrom'       # powers the CPU with the Maskrom strap
# CTRL_MASKROM_MODE = 'maskrom'               # the mode CTRL_STATUS_RE gives after it
# CTRL_BOOT_CMD = 'power on'                  # normal power-on, the CPU boots from storage
# CTRL_BOOT_MODE = 'normal'                   # the mode CTRL_STATUS_RE gives after it. In this mode, with no
                                              # answer over SSH, bench.py refuses to cut power

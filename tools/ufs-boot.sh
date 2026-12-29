#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
# ufs-boot.sh LOADER: start the Linux installed on UFS on top of our DDR trainer, then check it over SSH
# (host SSH_HOST of tools/bench.py). `make ufs-boot` calls this.
#
# LOADER holds our trainer and a U-Boot (SPL + U-Boot proper) as second stage. U-Boot loaded over USB would
# enter its USB recovery mode, so autoboot is stopped on the serial console and the first boot entry is started.
# The keys are typed by tools/uboot-keys.py on a fixed schedule while tools/run.py records the console.
# Nothing is written to storage by this script; Linux mounts its root filesystem as on a normal boot.
cd "$(dirname "$0")/.." || exit 1
[ -f "$1" ] || { echo "usage: $0 LOADER"; exit 1; }
host=$(python3 tools/bench.py setting SSH_HOST) || exit 1
python3 tools/uboot-keys.py 55 'bootflow scan' 'bootflow select 0' 'bootflow boot' &
keys=$!
# If the run fails the key sender must not go on typing into the console of whatever runs next
trap 'kill $keys 2> /dev/null' EXIT
log=$(python3 tools/run.py "$1" --label ufs-boot --expect 'stage6 done' --go 110 --go-expect 'U-Boot 20') \
	|| { echo "$log" | tail -40; echo 'trainer or U-Boot did not start'; exit 1; }
wait $keys
trap - EXIT
ssh -o ConnectTimeout=5 "$host" 'uname -r; free -m | head -2' || { echo 'Linux did not answer over SSH'; exit 1; }

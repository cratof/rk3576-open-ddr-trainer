#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
# capture-margins.sh N [BLOB_LOADER]
#
# Captures the per-line read and write windows of N cold runs of our trainer (build/open-ddr-loader.bin) and,
# when a loader with Rockchip's trainer is given, of N runs of that one, taken alternately. Then compares the
# two groups with tools/margins.py: A = Rockchip's trainer, B = ours. `make margins` calls this.
#
# The captures go to a new folder margins-<date>-<time> in the runs folder (RUNS_DIR of tools/bench.py), or to
# $MARGINS_DIR, which must not hold captures yet: only the captures of this call are compared, and nothing is
# written into results/. Without BLOB_LOADER the runs are compared with the captures that $REF names, if it
# is set: a quoted pattern such as 'results/8gb-board/margins-20261228/open-*.txt'. They are group A then.
# Only RAM is used on the board.
cd "$(dirname "$0")/.." || exit 1
n=${1:-3}; blob=$2
[ "$n" -ge 1 ] 2> /dev/null || { echo "usage: $0 N [BLOB_LOADER]"; exit 1; }
runs=$(python3 tools/bench.py setting RUNS_DIR) || exit 1
out=${MARGINS_DIR:-$runs/margins-$(date +%Y%m%d-%H%M%S)}
for f in "$out"/open-*.txt "$out"/blob-*.txt; do
	if [ -e "$f" ]; then echo "$out already holds captures: give a new folder"; exit 1; fi
done
mkdir -p "$out" || exit 1

# The last line run.py prints is "PASS label (...)  RUN_FOLDER"
run_folder() { local last; last=$(echo "$1" | tail -1); echo "${last##*)  }"; }

for i in $(seq "$n"); do
	log=$(python3 tools/run.py build/open-ddr-loader.bin --label margins-open --expect 'stage6 done' --timeout 10) \
		|| { echo "$log"; echo "open run $i failed"; exit 1; }
	d=$(run_folder "$log")
	python3 tools/margins.py extract "$d/uart.log" "$out/open-$(basename "$d" | cut -c1-15).txt" || exit 1
	echo "open $i ok"
	[ -n "$blob" ] || continue
	# --keep leaves OpenOCD running with the core stopped at the trainer's return, for blob-capture.py
	log=$(python3 tools/run.py "$blob" --label margins-blob --keep --timeout 30) \
		|| { echo "$log"; echo "blob run $i failed"; exit 1; }
	pid=$(echo "$log" | sed -n 's/.*OpenOCD left running, pid //p')
	cap=$(python3 tools/blob-capture.py "$out/blob-$(date +%Y%m%d-%H%M%S).txt" 2>&1); rc=$?
	# End that OpenOCD, whatever the capture did. run.py started it as its own process group.
	[ -n "$pid" ] && { kill -- "-$pid" 2> /dev/null || kill "$pid"; }
	[ $rc = 0 ] || { echo "blob capture $i failed: $cap"; exit 1; }
	echo "blob $i ok"
done

echo "captures in $out"
list() { ls "$@" | paste -sd, -; }
if [ -n "$blob" ]; then
	python3 tools/margins.py compare "$(list "$out"/blob-*.txt)" "$(list "$out"/open-*.txt)"
elif [ -n "$REF" ]; then
	python3 tools/margins.py compare "$REF" "$(list "$out"/open-*.txt)"
else
	echo "no loader with Rockchip's trainer and no REF given: nothing to compare with"
fi

# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Minnie Mann
# Builds the open DDR trainer payload and a loader file that rkdeveloptool can upload.
#
# Toolchain: clang, ld.lld and llvm-objcopy of LLVM, taken from PATH (the project uses LLVM 22). For a host
# that has them somewhere else, local.mk (ignored by git) sets LLVM to their directory, and LLD if ld.lld is
# not in that directory. With Homebrew on a Mac:
#   LLVM := /opt/homebrew/opt/llvm@22/bin
#   LLD  := /opt/homebrew/opt/lld@22/bin/ld.lld
-include local.mk
LLVM  ?=
LLD   ?= $(if $(LLVM),$(LLVM)/)ld.lld
CC    := $(if $(LLVM),$(LLVM)/)clang --target=aarch64-none-elf
OBJCOPY := $(if $(LLVM),$(LLVM)/)llvm-objcopy
# BUILD_ID is printed in the payload's banner and used in the labels of test runs. EXTRA adds compiler flags:
# the -D options are listed in the header of src/main.c.
BUILD_ID := $(or $(shell git rev-parse --short HEAD 2>/dev/null),dev)$(shell git rev-parse HEAD >/dev/null 2>&1 && { git diff --quiet HEAD -- . || echo +; })
CFLAGS := -Os -g -ffreestanding -fno-builtin -nostdlib -mgeneral-regs-only -mstrict-align \
          -fno-pic -fno-stack-protector -ffunction-sections -Wall -Wextra -Werror \
          -DBUILD_ID='"$(BUILD_ID)"' -Ibuild $(EXTRA)
SRC := src/start.S $(wildcard src/*.c)
OBJ := $(patsubst src/%,build/%.o,$(SRC))

all: build/open-ddr-loader.bin

# Register values of the detection point (528 MHz) and of the operating point POINT, for both die widths
POINT ?= 2736
build/lp5_point.h: tools/gen_point.py tools/lp5model.py FORCE
	@mkdir -p build
	python3 tools/gen_point.py check
	python3 tools/gen_point.py $@ $(POINT)

# Register values of the LPDDR4X points: CK 528 MHz and 2112 MHz, for both die widths
build/lp4_point.h: tools/lp4model.py FORCE
	@mkdir -p build
	python3 tools/lp4model.py check
	python3 tools/lp4model.py header $@

# Stamp files: each holds a setting that the files built from it do not show in their own dates. The recipe
# runs every time and rewrites the file only when the text differs, so that a new setting rebuilds what
# depends on the stamp. Before it rewrites, it waits a second: where file times are whole seconds (GNU Make
# 3.81, some file systems) a stamp written in the second of the last build would not count as newer than
# the files of that build, and they would stay as they are in every later build too.
#   build/.flags    the compiler, its flags and POINT, for the objects in build/: another EXTRA, BUILD_ID,
#                   POINT or toolchain rebuilds all of them
#   build/.nightly, build/.uboot472   the paths of the two input files from outside the repository (see "Tests
#                   on the bench" below): the images made from them are rebuilt when another file is named,
#                   whatever its date
export FLAGS_STAMP := $(CC) $(CFLAGS) POINT=$(POINT)
build/.flags: FORCE
	@mkdir -p build
	@printf '%s\n' "$$FLAGS_STAMP" | cmp -s - $@ || { sleep 1; printf '%s\n' "$$FLAGS_STAMP" > $@; }
build/.nightly: FORCE
	@mkdir -p build
	@printf '%s\n' '$(NIGHTLY)' | cmp -s - $@ || { sleep 1; printf '%s\n' '$(NIGHTLY)' > $@; }
build/.uboot472: FORCE
	@mkdir -p build
	@printf '%s\n' '$(UBOOT472)' | cmp -s - $@ || { sleep 1; printf '%s\n' '$(UBOOT472)' > $@; }

build/%.o: src/% $(wildcard src/*.h) Makefile build/lp5_point.h build/lp4_point.h build/.flags
	@mkdir -p build
	@$(CC) $(CFLAGS) -c $< -o $@

build/open-ddr.elf: $(OBJ) src/link.ld
	$(LLD) -T src/link.ld --gc-sections -o $@ $(OBJ)

build/open-ddr.bin: build/open-ddr.elf
	$(OBJCOPY) -O binary $< $@

build/open-ddr-loader.bin: build/open-ddr.bin tools/mkldr.py
	python3 tools/mkldr.py $@ build/open-ddr.bin

FORCE:

# Removes what is built from the sources alone: objects, generated files, the payload and its loader file.
# Other files in build/ stay: they are made from inputs outside the repository (the second stage of another
# loader, test images, programs copied from a board) and may not be reproducible here.
clean:
	rm -f build/*.o build/*.inc build/lp5_point.h build/lp4_point.h build/.flags build/.nightly build/.uboot472
	rm -f build/open-ddr.elf build/open-ddr.bin build/open-ddr-loader.bin

.PHONY: all clean

# ---- Tests on the bench ----
# These targets need the hardware of docs/bench.md. tools/run.py does each run; the settings of the bench
# (devices, programs, the ssh host) are in tools/bench_local.py, see tools/bench_local.example.py. Every run
# leaves its record in a new folder under runs/ and ends with a PASS or FAIL line.

# Rebuild, run on the bench board and report PASS or FAIL. "stage0 done" and "stage6 done" are the two lines
# the payload prints when everything has passed.
test: all
	python3 tools/run.py build/open-ddr-loader.bin --label stage6-$(BUILD_ID) --expect 'stage0 done' --expect 'stage6 done' --dump --timeout 10
.PHONY: test

# Boot a Linux installer image (U-Boot SPL, TF-A and Linux, all in RAM, nothing written to storage) on top of
# our DDR init, up to its start screen. NIGHTLY is a loader whose second stage is used; its DDR blob is not.
NIGHTLY ?= vendor/installer-nightly.bin
build/stage2.bin: $(NIGHTLY) tools/mkldr.py build/.nightly
	@mkdir -p build
	python3 tools/mkldr.py --extract472 $(NIGHTLY) $@

build/open-ddr-installer.bin: build/open-ddr.bin build/stage2.bin
	python3 tools/mkldr.py $@ build/open-ddr.bin build/stage2.bin

boot-test: build/open-ddr-installer.bin
	python3 tools/run.py $< --label boot-$(BUILD_ID) --expect 'stage6 done' --go 40 --go-expect 'U-Boot SPL' --go-expect 'BL31' --go-expect 'Selections'
.PHONY: boot-test

# Full pattern test of all detected memory inside the payload, PASSES times (about 5 minutes per pass for 8 GB).
# The payload in build/ is the test build afterwards; the next make rebuilds it, because the flags differ.
PASSES ?= 2
memtest:
	$(MAKE) EXTRA='$(EXTRA) -DMEMTEST_FULL=$(PASSES)' all
	python3 tools/run.py build/open-ddr-loader.bin --label memtest-$(POINT)-$(BUILD_ID) --expect 'stage6 done' --timeout 3600
.PHONY: memtest

# Per-line read and write windows (tools/capture-margins.sh): N cold runs of our trainer, and of Rockchip's when
# BLOB is a loader containing it, taken alternately, then the comparison of the two groups (A = Rockchip's
# trainer, B = ours). The captures go to a new folder under runs/, or to MARGINS_DIR, and only they are
# compared: nothing is read from or written to results/. Without BLOB, REF can name earlier captures to compare
# with, for example REF='results/8gb-board/margins-20261228/open-*.txt'.
N ?= 3
margins: all
	MARGINS_DIR='$(MARGINS_DIR)' REF='$(REF)' tools/capture-margins.sh $(N) $(BLOB)
.PHONY: margins

# Start the Linux installed on UFS on top of our DDR init (see tools/ufs-boot.sh). UBOOT472 is the USB
# second stage of a U-Boot build for this board (SPL + U-Boot proper). Shut Linux down over SSH afterwards.
UBOOT472 ?= vendor/u-boot-rockchip-usb472.bin
build/open-ddr-uboot.bin: build/open-ddr.bin $(UBOOT472) build/.uboot472
	python3 tools/mkldr.py $@ build/open-ddr.bin $(UBOOT472)

ufs-boot: build/open-ddr-uboot.bin
	tools/ufs-boot.sh $<
.PHONY: ufs-boot

# Memory test under Linux, all in RAM: our DDR init, then the installer's kernel with a small test system that
# runs stress-ng with verification for MINUTES and prints MEMTEST PASS or MEMTEST FAIL on the serial console
# (tools/mk-memtest-initrd.sh; it also has SSH). Kernel, SPL and base system come from NIGHTLY; stress-ng and
# sshd are copied once from a Linux running on the board, over ssh to the host SSH_HOST of the bench settings
# (default `dut`), and kept in build/memtest-progs.tar. The run ends when the verdict is on the console, or
# after MINUTES plus 75 s for the boot.
MINUTES ?= 10
build/memtest-initrd-$(MINUTES).img: build/stage2.bin tools/mk-memtest-initrd.sh tools/fit.py
	python3 tools/fit.py extract build/stage2.bin ramdisk build/installer-initrd.img
	tools/mk-memtest-initrd.sh build/installer-initrd.img $@ $(MINUTES)

build/open-ddr-memtest-$(MINUTES).bin: build/open-ddr.bin build/memtest-initrd-$(MINUTES).img
	python3 tools/fit.py replace build/stage2.bin ramdisk build/memtest-initrd-$(MINUTES).img build/memtest472.bin
	python3 tools/mkldr.py $@ build/open-ddr.bin build/memtest472.bin

linux-memtest: build/open-ddr-memtest-$(MINUTES).bin
	python3 tools/run.py $< --label linux-memtest-$(MINUTES)min-$(BUILD_ID) --expect 'stage6 done' \
		--go $(shell expr $(MINUTES) \* 60 + 75) --go-expect 'MEMTEST PASS' --go-until 'MEMTEST (PASS|FAIL)'
.PHONY: linux-memtest

# Retention check as a second loader stage (tools/rock4d/ret472): writes 256 MB, verifies, waits 30 s and
# verifies again. Unlike EXTRA=-DRETENTION, which runs inside our payload, it runs after the first stage has
# returned to the boot ROM, so it can follow any trainer: tools/mkldr.py packs build/ret472.bin behind another
# first stage. `make ret472` builds it and build/open-ddr-ret472.bin, the loader with our trainer in front.
# Nothing is run: tools/rock4d/xplant.py or tools/run.py --go does that. It is compiled with the payload's
# flags and linked with the payload's console and timer objects. EXTRA=-DRET472_WAIT_S=n sets another wait
# than 30 s; 0 makes it a quick check of the memory after a trainer.
RET472 := tools/rock4d/ret472
build/ret472/%.o: $(RET472)/% $(wildcard src/*.h) Makefile build/.flags
	@mkdir -p build/ret472
	@$(CC) $(CFLAGS) -Isrc -c $< -o $@

build/ret472.elf: build/ret472/start.S.o build/ret472/main.c.o build/uart.c.o build/timer.c.o $(RET472)/link.ld
	$(LLD) -T $(RET472)/link.ld --gc-sections -o $@ $(filter %.o,$^)

build/ret472.bin: build/ret472.elf
	$(OBJCOPY) -O binary $< $@

build/open-ddr-ret472.bin: build/open-ddr.bin build/ret472.bin tools/mkldr.py
	python3 tools/mkldr.py $@ build/open-ddr.bin build/ret472.bin

ret472: build/open-ddr-ret472.bin
clean-ret472:
	rm -rf build/ret472 build/ret472.elf build/ret472.bin build/open-ddr-ret472.bin
clean: clean-ret472
.PHONY: ret472 clean-ret472

# Register dump as a second loader stage (tools/regdump472), for boards without a debug probe: it prints every
# documented DDR register on the console after the first stage has returned to the boot ROM, so it can follow
# any trainer: tools/mkldr.py packs build/regdump472.bin behind another first stage. `make regdump472` builds
# it and build/open-ddr-regdump472.bin, the loader with our trainer in front. Nothing is run: upload the
# loader, record the console and give the log to tools/regdump472/parse.py. The register list comes from
# tools/trm.py, which needs the TRM text in ref/. Start code and link script are those of ret472.
REGDUMP472 := tools/regdump472
build/regdump472/regs.h: $(REGDUMP472)/gen.py tools/trm.py
	@mkdir -p build/regdump472
	python3 $(REGDUMP472)/gen.py $@

build/regdump472/main.c.o: $(REGDUMP472)/main.c build/regdump472/regs.h $(wildcard src/*.h) Makefile build/.flags
	@$(CC) $(CFLAGS) -Isrc -Ibuild/regdump472 -c $< -o $@

build/regdump472.elf: build/ret472/start.S.o build/regdump472/main.c.o build/uart.c.o build/timer.c.o $(RET472)/link.ld
	$(LLD) -T $(RET472)/link.ld --gc-sections -o $@ $(filter %.o,$^)

build/regdump472.bin: build/regdump472.elf
	$(OBJCOPY) -O binary $< $@

build/open-ddr-regdump472.bin: build/open-ddr.bin build/regdump472.bin tools/mkldr.py
	python3 tools/mkldr.py $@ build/open-ddr.bin build/regdump472.bin

regdump472: build/open-ddr-regdump472.bin
clean-regdump472:
	rm -rf build/regdump472 build/regdump472.elf build/regdump472.bin build/open-ddr-regdump472.bin
clean: clean-regdump472
.PHONY: regdump472 clean-regdump472

# Inputs that are not part of this repository (see docs/testing.md)
$(NIGHTLY) $(UBOOT472):
	@echo "$@ is missing: see docs/testing.md, 'Files you have to supply'"; false

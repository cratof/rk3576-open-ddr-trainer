/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * Memory layout of the retention check (main.c). It is a second loader stage: the boot ROM loads it to
 * 0x40000000, the start of the DRAM, which the first stage has just trained, and enters it at its first
 * instruction. start.S puts the stack 4 MB above the load address.
 */
ENTRY(_start)
SECTIONS
{
	. = 0x40000000;
	/* _start (.text.start in start.S) must be first: the boot ROM enters at the load address. */
	.text : { *(.text.start) *(.text*) }
	.rodata : { *(.rodata*) }
	.data : { *(.data*) }
	.bss : { *(.bss*) *(COMMON) }
	/* start.S does not clear .bss, and the binary image would not hold it. The code linked here has none. */
	ASSERT(SIZEOF(.bss) == 0, "ret472 must not use .bss")
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}

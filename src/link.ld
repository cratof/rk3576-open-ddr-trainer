/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * Memory layout of the payload. It runs from the SoC's SRAM (SYSTEM_SRAM, 512 KB at 0x3ff80000) before any
 * DRAM works: code, data, .bss and stack all have to fit there.
 *
 * 0x3ff81000 is where the boot ROM puts the first loader stage (the "0x471" stage, the DDR init). The address
 * and the upper bound 0x3ffc0000, where the same file loads another stage, come from Rockchip's packaging
 * file for this SoC (rkbin RK3576MINIALL.ini, see research/prior-art.md). The bound is a convention taken
 * from there: the boot ROM is not known to enforce it.
 *
 * The 4 KB of SRAM below the load address are in use by the boot ROM: it leaves two words there that main.c
 * prints (BROM_SARADC_WORD and BROM_BOOTSOURCE in soc.h), and its stack pointer is 0x3ff80ed0 when it calls
 * the payload on the boards tested. The payload does not write there.
 *
 * build/open-ddr.bin is the image from .text to the end of .data. .bss is not part of it and is cleared by
 * _start, which also moves the stack pointer to __stack_top and puts the boot ROM's back before it returns.
 */
ENTRY(_start)
SECTIONS
{
	. = 0x3ff81000;
	/* _start (.text.start in start.S) must be first: the boot ROM enters at the load address. */
	.text : { *(.text.start) *(.text*) }
	.rodata : { *(.rodata*) }
	.data : { *(.data*) }
	. = ALIGN(8);		/* _start clears .bss in 8-byte steps */
	.bss (NOLOAD) : {
		__bss_start = .;
		*(.bss*) *(COMMON)
		. = ALIGN(8);
		__bss_end = .;
	}
	. = ALIGN(16);		/* AArch64 wants the stack pointer 16-byte aligned */
	. += 0x2000;		/* 8 KB of stack, growing down from __stack_top */
	__stack_top = .;
	ASSERT(__stack_top <= 0x3ffc0000, "payload too large")
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}

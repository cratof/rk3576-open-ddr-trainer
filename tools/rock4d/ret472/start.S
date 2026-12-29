/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * Entry of the retention check (main.c). The boot ROM loads this second stage to 0x40000000 (link.ld) and
 * jumps to it; the first two words both lead to the code. The stack is put 4 MB above the load address, in
 * DRAM, and main472() is called. The program does not return: it stays in a loop at the end.
 */
	.section .text.start, "ax"
	.globl _start
_start:
	b	1f
	b	1f
1:	ldr	x0, =0x40400000
	mov	sp, x0
	bl	main472
2:	b	2b

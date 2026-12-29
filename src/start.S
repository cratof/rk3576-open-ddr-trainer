/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * Entry and exit of the payload and its exception vectors: the first and the last code of every run.
 *
 * How the boot ROM enters. It copies the image to 0x3ff81000 in the SoC's SRAM (link.ld) and calls the first
 * instruction, _start below, like a C function: the return address is in x30 and sp is the boot ROM's own
 * stack. On the boards tested the CPU is then in EL3h (EL3, using SP_EL3) with D, A, I and F masked and with
 * the MMU and both caches off, and sp is 0x3ff80ed0, in the 4 KB of SRAM below the image. This is known from
 * two places: report_cpu() in main.c prints the exception level and the cache state at every run, and
 * tools/run.py records the registers at the return, where PSTATE and sp are what they were at the entry (the
 * payload does not change PSTATE and puts sp back).
 *
 * How the payload leaves. By ret to that address with the result in x0: 0 tells the boot ROM that the stage
 * succeeded, the other codes are listed in main.c. There are two ways there: trainer_main() returns, or
 * exc_handler() (exc.c) calls bail() after an exception that it did not expect.
 *
 * What _start keeps for the way back, in the entry frame at the top of the payload's stack:
 *   x29, x30    the boot ROM's frame pointer and the return address
 *   sp          the boot ROM's stack pointer
 *   VBAR_EL3    the boot ROM's exception vectors: the payload's own are in place while it runs
 *   x19 to x28  the registers a called function must give back unchanged (AAPCS64)
 * bail() restores these. When trainer_main() returns, the C code has itself restored every callee-saved
 * register it used, and bail() loads the same values once more. When bail() is called after an exception,
 * the frames of the interrupted code are dropped and not unwound, and the entry frame is the only place that
 * still has the boot ROM's values. So the boot ROM gets x19 to x30 and sp back unchanged on both ways. The
 * other callee-saved registers of AAPCS64, d8 to d15, are never written: the payload is built with
 * -mgeneral-regs-only (Makefile).
 *
 * What the boot ROM finds changed, apart from the memory subsystem, which is the purpose: x0 to x18, which
 * a called function may use freely; the instruction cache, invalidated at the entry and, unless the run
 * ends before icache_enable() in main.c, enabled and left so (SCTLR_EL3.I); CNTFRQ_EL0 and the started
 * HPTIMER (timer.c); UART0 with its clock and pins (uart.c); after an exception also ESR_EL3, ELR_EL3,
 * FAR_EL3 and SPSR_EL3.
 *
 * The stack. The payload uses its own: 8 KB after .bss, growing down from __stack_top (link.ld). The boot
 * ROM's stack is not written. Exceptions are taken on the same stack, since EL3h code and exceptions to EL3
 * both use SP_EL3.
 */

/* The entry frame: written by _start, read by bail(). Offsets from the lowest address. */
#define FRAME_SIZE	112	/* 14 registers; a multiple of 16, as sp must stay 16-byte aligned */
#define FRAME_X29_X30	0
#define FRAME_SP_VBAR	16	/* the boot ROM's sp, then its VBAR_EL3 */
#define FRAME_X19_X20	32
#define FRAME_X21_X22	48
#define FRAME_X23_X24	64
#define FRAME_X25_X26	80
#define FRAME_X27_X28	96

	.section .text.start, "ax"
	.globl _start
_start:
	/*
	 * Invalidate the instruction cache before anything else runs. What it holds at this point is not
	 * known: the architecture does not define its content after reset, and the payload leaves the cache
	 * enabled when it returns (icache_enable() in main.c), so code that the boot ROM loads to this
	 * address later in the same session can be entered with the cache on. A line left over from earlier
	 * code would then be executed in place of the image in memory. The dsb waits until the invalidation
	 * is complete, the isb makes the instructions after it be fetched anew.
	 *
	 * These three stay the first instructions of every build: if they are themselves fetched from a line
	 * that an earlier build with them left behind, that line begins with the same three.
	 */
	ic	iallu
	dsb	sy
	isb
	mov	x9, sp				/* the boot ROM's stack pointer */
	adrp	x10, __stack_top
	add	x10, x10, :lo12:__stack_top
	mov	sp, x10				/* the payload's stack from here on */
	stp	x29, x30, [sp, #-FRAME_SIZE]!
	mrs	x11, vbar_el3
	stp	x9, x11, [sp, #FRAME_SP_VBAR]
	stp	x19, x20, [sp, #FRAME_X19_X20]
	stp	x21, x22, [sp, #FRAME_X21_X22]
	stp	x23, x24, [sp, #FRAME_X23_X24]
	stp	x25, x26, [sp, #FRAME_X25_X26]
	stp	x27, x28, [sp, #FRAME_X27_X28]
	mov	x29, sp

	/* Clear .bss, which is not part of the image. link.ld aligns both of its ends to 8 bytes. */
	adrp	x0, __bss_start
	add	x0, x0, :lo12:__bss_start
	adrp	x1, __bss_end
	add	x1, x1, :lo12:__bss_end
1:	cmp	x0, x1
	b.hs	2f
	str	xzr, [x0], #8
	b	1b
2:
	/* From here on an exception ends in exc_handler() instead of in the boot ROM's vectors. */
	adrp	x0, vectors
	add	x0, x0, :lo12:vectors
	msr	vbar_el3, x0
	isb
	bl	trainer_main
	/* Fall through into bail() with the value trainer_main() returned in x0. */

/*
 * void bail(int code): return code to the boot ROM, from any depth of calls.
 *
 * Finds the entry frame by its fixed place under __stack_top, so it does not matter what sp is when it is
 * called. x0 is not touched and so carries code to the boot ROM. It leaves by ret also when it is called
 * from the exception handler: no eret is done, and the boot ROM goes on in the PSTATE the exception set,
 * EL3h with D, A, I and F masked, which is the state described at the top of this file.
 */
	.globl bail
bail:
	adrp	x10, __stack_top
	add	x10, x10, :lo12:__stack_top
	sub	sp, x10, #FRAME_SIZE
	ldp	x9, x11, [sp, #FRAME_SP_VBAR]
	msr	vbar_el3, x11			/* the boot ROM's vectors again */
	isb
	ldp	x19, x20, [sp, #FRAME_X19_X20]
	ldp	x21, x22, [sp, #FRAME_X21_X22]
	ldp	x23, x24, [sp, #FRAME_X23_X24]
	ldp	x25, x26, [sp, #FRAME_X25_X26]
	ldp	x27, x28, [sp, #FRAME_X27_X28]
	ldp	x29, x30, [sp, #FRAME_X29_X30]
	mov	sp, x9				/* the boot ROM's stack pointer again */
	ret

/*
 * Exception vectors. VBAR_EL3 points here while the payload runs, and the architecture wants the table
 * aligned to 2 KB. It has 16 entries of 128 bytes: four groups by the origin of the exception (0: EL3 using
 * SP_EL0, 1: EL3 using SP_EL3, 2: a lower level in AArch64, 3: a lower level in AArch32), and in each group
 * four kinds (0 synchronous, 1 IRQ, 2 FIQ, 3 SError). The number handed on is 4 * group + kind. In the entry
 * state described at the top of this file, interrupts and SError stay masked and a fault of the payload's
 * own code arrives as vector 4.
 *
 * All entries lead to one handler. Each saves x29 and x30 and goes with its number to exc_entry, which saves
 * the other registers a C function may change (x0 to x18) and calls exc_handler(number) in exc.c. That
 * function returns only for the fault that probe_rd32() expects: then all registers are restored and eret
 * continues the interrupted code. Otherwise it reports the exception and leaves through bail().
 */
	.macro	ventry n
	.balign	0x80
	stp	x29, x30, [sp, #-16]!
	mov	x30, #\n
	b	exc_entry
	.endm

	.section .text.vectors, "ax"
	.balign	0x800
vectors:
	ventry 0
	ventry 1
	ventry 2
	ventry 3
	ventry 4
	ventry 5
	ventry 6
	ventry 7
	ventry 8
	ventry 9
	ventry 10
	ventry 11
	ventry 12
	ventry 13
	ventry 14
	ventry 15

/* x0 to x18 are 19 registers, 152 bytes. The frame is 160 bytes to keep sp 16-byte aligned. */
#define EXC_FRAME_SIZE	160

exc_entry:
	sub	sp, sp, #EXC_FRAME_SIZE
	stp	x0, x1, [sp]
	stp	x2, x3, [sp, #16]
	stp	x4, x5, [sp, #32]
	stp	x6, x7, [sp, #48]
	stp	x8, x9, [sp, #64]
	stp	x10, x11, [sp, #80]
	stp	x12, x13, [sp, #96]
	stp	x14, x15, [sp, #112]
	stp	x16, x17, [sp, #128]
	str	x18, [sp, #144]
	mov	x0, x30				/* the vector number */
	bl	exc_handler			/* returns only for a caught probe fault */
	ldp	x0, x1, [sp]
	ldp	x2, x3, [sp, #16]
	ldp	x4, x5, [sp, #32]
	ldp	x6, x7, [sp, #48]
	ldp	x8, x9, [sp, #64]
	ldp	x10, x11, [sp, #80]
	ldp	x12, x13, [sp, #96]
	ldp	x14, x15, [sp, #112]
	ldp	x16, x17, [sp, #128]
	ldr	x18, [sp, #144]
	add	sp, sp, #EXC_FRAME_SIZE
	ldp	x29, x30, [sp], #16
	eret

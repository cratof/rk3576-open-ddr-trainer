/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * Fault handling: an exception inside the payload is reported on the console and ends the run with an error
 * code for the boot ROM. Also probe_rd32(), a register read that survives a bus fault.
 *
 * The path of an exception. _start (start.S) installs the payload's vector table before it calls
 * trainer_main(). Each of the 16 vectors saves the registers a C function may change and calls exc_handler()
 * with its number, 4 * group + kind (the list is at the table in start.S). The payload runs in EL3h with
 * interrupts and SError masked (start.S says how that is known), so a fault of its own code is a synchronous
 * exception of group 1: vector 4.
 *   - If probe_rd32() is waiting for it, the handler notes the fault, steps over the instruction and returns;
 *     start.S restores the registers and the code goes on.
 *   - Any other exception is fatal. The handler prints one line starting with "FAIL exception" and calls
 *     bail() (start.S), which drops whatever was running and returns RET_EXCEPTION + vector to the boot ROM:
 *     0xe4 for vector 4. tools/run.py shows the code in decimal, 228.
 */
#include "io.h"

/* The two low bits of a vector number are the kind of exception: 0 synchronous, 1 IRQ, 2 FIQ, 3 SError. */
#define VECTOR_KIND(v)	((v) & 3)
#define KIND_SYNC	0

#define ESR_EC_SHIFT	26		/* ESR_EL3[31:26], the exception class: what kind of fault it was */
#define ISR_A		(1u << 8)	/* ISR_EL1.A: an SError is pending */
#define INSN_SIZE	4		/* every A64 instruction is 4 bytes long */

/* Set while probe_rd32() makes its access, and the answer of the handler. */
static volatile int probing, probe_fault;

/*
 * Called from exc_entry in start.S with the vector number. Returning from here resumes the interrupted code
 * at ELR_EL3.
 *
 * The line it prints for a fatal exception has the syndrome ESR_EL3 and its class, the address of the
 * instruction (ELR_EL3) and, for a data or instruction abort, the address that was accessed (FAR_EL3).
 */
void exc_handler(unsigned vector)
{
	uint64_t esr = sysreg_rd(esr_el3), elr = sysreg_rd(elr_el3);

	/* A synchronous fault from a probe_rd32() access is expected: skip the instruction. */
	if (probing && VECTOR_KIND(vector) == KIND_SYNC) {
		probe_fault = 1;
		sysreg_wr(elr_el3, elr + INSN_SIZE);
		return;
	}
	print("\nFAIL exception: vector %u, esr %08x (class %02x), elr %lx, far %lx\n",
	      vector, (uint32_t)esr, (uint32_t)esr >> ESR_EC_SHIFT, elr, sysreg_rd(far_el3));
	uart_flush();
	bail(RET_EXCEPTION + vector);
}

/*
 * Read a register that may not respond. Returns 0 and sets *v, or -1 on a bus fault; *v is then not written.
 *
 * A bus fault can show in two ways. As a synchronous abort it comes to exc_handler() during the read, which
 * sets probe_fault. As an SError it stays pending and is seen afterwards in ISR_EL1.
 *
 * The second way relies on the SError not being taken while the payload runs. In EL3 it is taken only when
 * it is routed there (SCR_EL3.EA = 1) and not masked (PSTATE.A clear). The boot ROM enters the payload with
 * PSTATE.A set (start.S); the payload expects that and does not set it itself, and it does not look at
 * SCR_EL3. An SError that is taken arrives as an exception of kind SError, which exc_handler() takes as
 * fatal also during a probe.
 *
 * A pending SError is reported and not cleared. Once one is there, every later call returns -1 as well,
 * whatever it reads: survey() then prints "fault" for each block that follows. And it is still pending when
 * the payload returns to the boot ROM, to be taken by whichever code unmasks SError first.
 */
int probe_rd32(uintptr_t a, uint32_t *v)
{
	uint32_t x;

	probe_fault = 0;
	probing = 1;
	x = rd32(a);
	__asm__ volatile("isb");
	probing = 0;
	if (probe_fault || (sysreg_rd(isr_el1) & ISR_A))
		return -1;
	*v = x;
	return 0;
}

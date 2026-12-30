/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * What every file of the payload shares: register access, the console, the timer, fault handling, the entry
 * points of the trainer's steps and the description of the fitted memory. The run order of the steps is in the
 * header of main.c. Register names are in soc.h (SoC blocks), ddrctl.h (DDR controller) and ddrphy.h (DDR PHY).
 */
#ifndef IO_H
#define IO_H
#include <stdint.h>

/* Memory-mapped registers. All of them are 32 bits wide. */
static inline uint32_t rd32(uintptr_t a) { return *(volatile uint32_t *)a; }
static inline void wr32(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; }

/*
 * Rockchip "write-mask" registers (most CRU and GRF registers; the TRM lists bits 31:16 as write_enable): a write
 * changes only the lower bits whose partner in the upper 16 bits is 1. No read is needed to change a field.
 * HIWORD() builds such a value, also for tables; wr_masked() writes one.
 */
#define HIWORD(mask, val)	((uint32_t)(mask) << 16 | (val))
static inline void wr_masked(uintptr_t a, uint32_t mask, uint32_t val) { wr32(a, HIWORD(mask, val)); }

/* AArch64 system registers by name, for example sysreg_rd(sctlr_el3). A write is followed by an isb. */
#define sysreg_rd(name) ({ uint64_t v_; __asm__ volatile("mrs %0, " #name : "=r"(v_)); v_; })
#define sysreg_wr(name, v) do { uint64_t v_ = (v); __asm__ volatile("msr " #name ", %0; isb" : : "r"(v_)); } while (0)

/*
 * Console on UART0, 1500000 baud (uart.c). print() is a small printf: %d, %u and %x (32 bits, with l 64 bits),
 * %s, %c and %%; the numbers also take a width and a leading 0. uart_init() comes first.
 */
void uart_init(void);
void uart_putc(char c);
void uart_flush(void);		/* wait until the last character has left the transmitter */
void print(const char *fmt, ...);

/*
 * What trainer_main() returns to the boot ROM in x0. tools/run.py prints it as "return code". After
 * RET_TIMER, RET_INIT and RET_TRAIN the last console line is a FAIL line with the step and the code (main.c).
 * The values 2 to 5 are not used.
 */
enum {
	RET_OK = 0,		/* memory trained, tested and handed over */
	RET_TIMER = 1,		/* the counter behind timer_ticks() did not count after timer_init() */
	RET_INIT = 6,		/* lp5_init() or lp5_detect() failed */
	RET_TRAIN = 7,		/* train_and_test() failed: training, tuning, hand-over or a memory test */
	RET_EXCEPTION = 0xe0,	/* plus the vector number 0..15: an unexpected exception (exc.c) */
};

/*
 * Faults (exc.c, start.S). An exception that nothing expects is reported on the console and ends the run by
 * bail(), which gives up from any depth of calls and returns the code to the boot ROM.
 */
void bail(int code) __attribute__((noreturn));
/* Read a register that may not answer: 0, or -1 on a bus fault. Expects SError masked; a pending one stays. */
int probe_rd32(uintptr_t a, uint32_t *v);

/* Read-only dump of the first words of the DDR-related blocks (survey.c). */
void survey(void);

/*
 * Time (timer.c). timer_ticks() is the ARM generic counter, which counts the 24 MHz oscillator once
 * timer_init() has started it: timer_ticks() and udelay() must not be used before. timer_runs() checks that
 * it counts, in a loop that ends also if it does not, and returns at which read after the first the count
 * had changed, or 0 if it had not when the loop ended. Timeouts are written as a number of ticks.
 */
#define TICKS_PER_US	24
#define TICKS_PER_MS	24000
#define TICKS_PER_S	24000000
void timer_init(void);
uint32_t timer_runs(void);
uint64_t timer_ticks(void);
void udelay(uint32_t us);

/*
 * The memory on one channel, as assumed for the detection pass and then as lp5_detect() finds it:
 *   present    1 if the channel is used; lp5_detect() clears it when channel 1 does not answer
 *   ranks      1 or 2 chip selects
 *   row[r]     row address bits of rank r (0 for a rank that is not fitted)
 *   col, bk    column and bank address bits
 *   dbw        die width: 1 = 16-bit dies, 0 = 8-bit dies in byte mode
 *   row_3_4    1 for the densities that have 3/4 of a power of two (3, 6, 12, 24 Gb); both ranks alike
 *   mr8[r]     mode register 8 of rank r as read
 *   ddrconfig  number of the address-map layout: 6 = two ranks with equal row bits, 2 = everything else. Set by
 *              ctl_addrmap() in lp5init.c, which lp5_init() calls; read by handover() in train.c
 */
struct lp5_geom { uint8_t present, ranks, row[2], col, bk, dbw, row_3_4, mr8[2], ddrconfig; };
extern struct lp5_geom geom[2];

/*
 * The trainer's steps, in the order trainer_main() calls them. All return 0 on success and -1 on failure.
 * lp5_init() runs twice: with final = 0 for the detection pass, with final = 1 for the operating point.
 */
int lp5_init(int final);	/* lp5init.c: reset and init of both channels */
int lp5_detect(void);		/* train.c: read which memory is fitted into geom[] */
#define DETECT_NO_ANSWER	1	/* lp5_detect(): channel 0 does not answer as the memory type that was set up */
int lp4_init(int final);	/* lp4init.c: lp5_init() for LPDDR4X; lp5_detect() and train_and_test() serve both */

/*
 * The memory type in work: 0 = LPDDR5, 1 = LPDDR4X. lp4_init() sets it; train.c reads it where the two types
 * differ. Defined in lp4init.c.
 */
extern int mem_lp4;
int train_and_test(void);	/* train.c: training, tuning, memory tests, hand-over to the next boot stage */

/* lp5init.c: program the address decoding of the two channels in SYS_SGRF; also used for the hand-over. */
int sgrf_set_map(const uint32_t v[7]);

#endif

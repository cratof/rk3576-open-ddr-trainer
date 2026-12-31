/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Minnie Mann */
/*
 * The console: UART0, 1500000 baud 8N1, on GPIO0_D4 (TX) and GPIO0_D5 (RX). The payload only sends.
 *
 * uart_init() is the first thing trainer_main() does, so that every later step can report on the console.
 * All output goes through print(), which sends character by character and waits for the UART: there are no
 * interrupts and no buffer of its own. The UART is described in TRM part 1 chapter 33; the registers have
 * the TRM's names without the prefix UART_. Its clock and its pins are set in a CRU and a PMU1_IOC register,
 * which soc.h names.
 */
#include <stdarg.h>
#include "io.h"
#include "soc.h"

/* Register offsets from UART0_BASE, and the fields used. */
#define THR	0x00		/* transmit holding register: a write queues one character */
#define DLL	0x00		/* divisor latch, low byte: at this offset while LCR.div_lat_access is 1 */
#define DLH	0x04		/* divisor latch, high byte, likewise */
#define FCR	0x08		/* FIFO control */
#define  FCR_FIFO_EN		(1u << 0)
#define  FCR_RCVR_FIFO_RESET	(1u << 1)
#define  FCR_XMIT_FIFO_RESET	(1u << 2)
#define LCR	0x0c		/* line control */
#define  LCR_8N1		0x03u		/* [1:0] data_length_sel = 3: 8 bits; one stop bit, no parity */
#define  LCR_DIV_LAT_ACCESS	(1u << 7)
#define MCR	0x10		/* modem control: 0 = no loopback, no automatic flow control */
#define LSR	0x14		/* line status */
#define  LSR_THRE		(1u << 5)	/* trans_hold_reg_empty: the transmit FIFO is empty */
#define  LSR_TEMT		(1u << 6)	/* trans_empty: FIFO and shift register are both empty */
#define SRR	0x88		/* software reset, write only */
#define  SRR_UART_RESET		(1u << 0)
#define  SRR_RCVR_FIFO_RESET	(1u << 1)
#define  SRR_XMIT_FIFO_RESET	(1u << 2)

/*
 * How often LSR is read before a wait for the transmitter is given up. It is a number of loop passes, not a
 * time, and far more than a character needs: the only purpose is that a UART that does not answer cannot
 * hang the payload.
 */
#define TX_POLL_MAX	1000000

/*
 * Set up UART0 for 1500000 baud 8N1: its clock from the 24 MHz oscillator, the two pins, a reset of the UART
 * and its FIFOs, the divisor, FIFOs on. Uses no timer: it runs before timer_init().
 */
void uart_init(void)
{
	/* sclk_uart0 = 24 MHz oscillator / 1. After reset it is the oscillator divided by 128. */
	wr_masked(CRU_CLKSEL_CON(60), SCLK_UART0_SEL_MASK | SCLK_UART0_DIV_MASK,
		  SCLK_UART0_SEL_OSC | SCLK_UART0_DIV(1));
	/* GPIO0_D4 and GPIO0_D5 from GPIO to their UART0 function */
	wr_masked(IOC_GPIO0D_IOMUX_H, GPIO0D4_SEL_MASK | GPIO0D5_SEL_MASK,
		  GPIO0D4_SEL_UART0_TX_M0 | GPIO0D5_SEL_UART0_RX_M0);

	/*
	 * Reset the UART and both FIFOs. (TRM UART_LCR: div_lat_access, set below, can be written only while
	 * the UART is not busy.)
	 */
	wr32(UART0_BASE + SRR, SRR_UART_RESET | SRR_RCVR_FIFO_RESET | SRR_XMIT_FIFO_RESET);
	/* A short pause, counted and not timed: the timer is started only after the console (timer_init()). */
	for (volatile int i = 0; i < 100; i++)
		;
	wr32(UART0_BASE + MCR, 0);
	wr32(UART0_BASE + LCR, LCR_DIV_LAT_ACCESS | LCR_8N1);
	wr32(UART0_BASE + DLL, 1);		/* baud rate = 24 MHz / (16 * divisor) = 1500000 */
	wr32(UART0_BASE + DLH, 0);
	wr32(UART0_BASE + LCR, LCR_8N1);	/* divisor latch closed: offset 0 is THR again */
	wr32(UART0_BASE + FCR, FCR_FIFO_EN | FCR_RCVR_FIFO_RESET | FCR_XMIT_FIFO_RESET);
}

/*
 * Send one character; "\n" goes out as "\r\n". Waits first until the transmit FIFO is empty, so the FIFO
 * never holds more than one character. If the wait is given up the character is written all the same.
 */
void uart_putc(char c)
{
	if (c == '\n')
		uart_putc('\r');
	for (int i = 0; i < TX_POLL_MAX && !(rd32(UART0_BASE + LSR) & LSR_THRE); i++)
		;
	wr32(UART0_BASE + THR, (uint8_t)c);
}

/*
 * Wait until the last character has left the transmitter. Used before the payload returns or gives up and
 * before an access that may hang, so that the log is complete up to that point.
 */
void uart_flush(void)
{
	for (int i = 0; i < TX_POLL_MAX && !(rd32(UART0_BASE + LSR) & LSR_TEMT); i++)
		;
}

/*
 * Print v in the given base, at least width characters wide, filled on the left with pad; neg adds a minus
 * sign. The digits are made from the last one backwards and sent in reverse: 24 characters hold the longest
 * number, 20 decimal digits and the sign.
 */
static void put_num(uint64_t v, unsigned base, int width, char pad, int neg)
{
	char b[24];
	int n = 0;

	do {
		unsigned d = v % base;
		b[n++] = d < 10 ? '0' + d : 'a' + d - 10;
		v /= base;
	} while (v);
	if (neg)
		b[n++] = '-';
	while (width-- > n)
		uart_putc(pad);
	while (n)
		uart_putc(b[--n]);
}

/*
 * A small printf for the console. A conversion is "%", then optionally "0" (fill with zeros in place of
 * spaces), optionally a decimal width, optionally "l", then one of:
 *   %d      signed decimal, 32 bits; %ld 64 bits
 *   %u      unsigned decimal, 32 bits; %lu 64 bits
 *   %x      hexadecimal in lower case without prefix, 32 bits; %lx 64 bits
 *   %s      string
 *   %c      character
 *   %%      a percent sign
 * The width is the least number of characters and works for the numbers only. Nothing else of printf is
 * there: no precision, no "-", "+" or "#", no other conversions. The sizes agree with printf on AArch64, so
 * int and unsigned go with %d, %u and %x and the 64-bit types with l.
 *
 * Two cases are not handled well, and no format string of the payload has them: a negative number with zero
 * padding gets its sign after the zeros, and an unknown conversion character ends the output of that call.
 */
void print(const char *f, ...)
{
	va_list ap;

	va_start(ap, f);
	for (; *f; f++) {
		int width = 0, lng = 0;
		char pad = ' ';

		if (*f != '%') {
			uart_putc(*f);
			continue;
		}
		f++;
		if (*f == '0')
			pad = '0';
		while (*f >= '0' && *f <= '9')
			width = width * 10 + *f++ - '0';
		while (*f == 'l') {
			lng = 1;
			f++;
		}
		switch (*f) {
		case 'd': {
			int64_t v = lng ? va_arg(ap, int64_t) : va_arg(ap, int32_t);
			put_num(v < 0 ? -(uint64_t)v : (uint64_t)v, 10, width, pad, v < 0);
			break;
		}
		case 'u':
			put_num(lng ? va_arg(ap, uint64_t) : va_arg(ap, uint32_t), 10, width, pad, 0);
			break;
		case 'x':
			put_num(lng ? va_arg(ap, uint64_t) : va_arg(ap, uint32_t), 16, width, pad, 0);
			break;
		case 's':
			for (const char *s = va_arg(ap, const char *); *s; s++)
				uart_putc(*s);
			break;
		case 'c':
			uart_putc(va_arg(ap, int));
			break;
		case '%':
			uart_putc('%');
			break;
		default:
			va_end(ap);
			return;
		}
	}
	va_end(ap);
}

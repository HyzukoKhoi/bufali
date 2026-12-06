/*
 * Bufali — COM1 interrupt input.
 *
 * Output is handled directly in console.c; this file adds the receive
 * interrupt so a serial terminal can drive the shell as a console.
 */
#include "dev.h"
#include "io.h"
#include "x86.h"

#define COM1 0x3F8

static void serial_irq(struct regs *r)
{
	(void)r;
	while (inb(COM1 + 5) & 0x01) {
		char c = (char)inb(COM1);
		tty_input(c);
	}
	(void)inb(COM1 + 2); /* read IIR to clear */
}

void serial_input_init(void)
{
	outb(COM1 + 1, 0x01);
	irq_register(IRQ_SERIAL, serial_irq);
}

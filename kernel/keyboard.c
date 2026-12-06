/*
 * Bufali — PS/2 keyboard driver (scancode set 1).
 */
#include "console.h"
#include "dev.h"
#include "io.h"
#include "x86.h"

#define KBD_DATA 0x60
#define KBD_STATUS 0x64

static const char map_lower[128] = {
    [0x02] = '1', [0x03] = '2', [0x04] = '3', [0x05] = '4', [0x06] = '5',
    [0x07] = '6', [0x08] = '7', [0x09] = '8', [0x0a] = '9', [0x0b] = '0',
    [0x0c] = '-', [0x0d] = '=', [0x1a] = '[', [0x1b] = ']',
    [0x27] = ';', [0x28] = '\'', [0x29] = '`', [0x2b] = '\\',
    [0x33] = ',', [0x34] = '.', [0x35] = '/', [0x39] = ' ',
    [0x10] = 'q', [0x11] = 'w', [0x12] = 'e', [0x13] = 'r', [0x14] = 't',
    [0x15] = 'y', [0x16] = 'u', [0x17] = 'i', [0x18] = 'o', [0x19] = 'p',
    [0x1e] = 'a', [0x1f] = 's', [0x20] = 'd', [0x21] = 'f', [0x22] = 'g',
    [0x23] = 'h', [0x24] = 'j', [0x25] = 'k', [0x26] = 'l',
    [0x2c] = 'z', [0x2d] = 'x', [0x2e] = 'c', [0x2f] = 'v', [0x30] = 'b',
    [0x31] = 'n', [0x32] = 'm',
};

static const char map_upper[128] = {
    [0x02] = '!', [0x03] = '@', [0x04] = '#', [0x05] = '$', [0x06] = '%',
    [0x07] = '^', [0x08] = '&', [0x09] = '*', [0x0a] = '(', [0x0b] = ')',
    [0x0c] = '_', [0x0d] = '+', [0x1a] = '{', [0x1b] = '}',
    [0x27] = ':', [0x28] = '"', [0x29] = '~', [0x2b] = '|',
    [0x33] = '<', [0x34] = '>', [0x35] = '?', [0x39] = ' ',
    [0x10] = 'Q', [0x11] = 'W', [0x12] = 'E', [0x13] = 'R', [0x14] = 'T',
    [0x15] = 'Y', [0x16] = 'U', [0x17] = 'I', [0x18] = 'O', [0x19] = 'P',
    [0x1e] = 'A', [0x1f] = 'S', [0x20] = 'D', [0x21] = 'F', [0x22] = 'G',
    [0x23] = 'H', [0x24] = 'J', [0x25] = 'K', [0x26] = 'L',
    [0x2c] = 'Z', [0x2d] = 'X', [0x2e] = 'C', [0x2f] = 'V', [0x30] = 'B',
    [0x31] = 'N', [0x32] = 'M',
};

static int shift, ctrl, alt, caps, extended;

static void key_irq(struct regs *r)
{
	(void)r;
	u8 sc = inb(KBD_DATA);

	if (sc == 0xE0) {
		extended = 1;
		return;
	}
	if (sc & 0x80) { /* release */
		u8 code = sc & 0x7f;
		if (code == 0x2a || code == 0x36)
			shift = 0;
		else if (code == 0x1d)
			ctrl = 0;
		else if (code == 0x38)
			alt = 0;
		extended = 0;
		return;
	}

	if (extended) {
		extended = 0;
		switch (sc) {
		case 0x48: /* up */
			tty_input('\033');
			tty_input('[');
			tty_input('A');
			return;
		case 0x50: /* down */
			tty_input('\033');
			tty_input('[');
			tty_input('B');
			return;
		case 0x4d: /* right */
			tty_input('\033');
			tty_input('[');
			tty_input('C');
			return;
		case 0x4b: /* left */
			tty_input('\033');
			tty_input('[');
			tty_input('D');
			return;
		}
		return;
	}

	switch (sc) {
	case 0x2a:
	case 0x36:
		shift = 1;
		return;
	case 0x1d:
		ctrl = 1;
		return;
	case 0x38:
		alt = 1;
		return;
	case 0x3a:
		caps = !caps;
		return;
	case 0x1c:
		tty_input('\n');
		return;
	case 0x0e:
		tty_input(0x7f);
		return;
	case 0x0f:
		tty_input('\t');
		return;
	}

	char c = 0;
	if (sc < 128) {
		if (shift)
			c = map_upper[sc];
		else
			c = map_lower[sc];
		if (!c && shift)
			c = map_lower[sc];
		if (!c)
			c = map_upper[sc];
	}
	if (!c)
		return;
	if (caps && c >= 'a' && c <= 'z')
		c = (char)(c - 'a' + 'A');
	else if (caps && c >= 'A' && c <= 'Z')
		c = (char)(c - 'A' + 'a');
	if (ctrl) {
		if (c >= 'a' && c <= 'z')
			c = (char)(c - 'a' + 1);
		else if (c >= 'A' && c <= 'Z')
			c = (char)(c - 'A' + 1);
	}
	tty_input(c);
}

void keyboard_init(void)
{
	while (inb(KBD_STATUS) & 0x01)
		(void)inb(KBD_DATA);
	irq_register(IRQ_KEYBOARD, key_irq);
	kprintf("kbd: PS/2 keyboard on IRQ1\n");
}

void serial_irq_enable(void)
{
	/* Enable "received data available" on COM1 and wire IRQ4. */
	outb(0x3F9, 0x01);
	irq_register(IRQ_SERIAL, NULL);
	pic_unmask(IRQ_SERIAL);
}

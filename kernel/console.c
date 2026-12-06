/*
 * Bufali — console.
 *
 * Two sinks: a VGA text-mode screen (80x25) and COM1 at 115200 8N1.  Both get
 * every character, so the machine is usable with a real monitor/keyboard and
 * through a serial terminal.  The VGA side understands a small escape subset
 * (clear, home, erase line, colour) so user programs can do ANSI-ish output.
 */
#include "console.h"
#include "io.h"
#include "string.h"
#include "types.h"

#define VGA_BASE 0xC00B8000u
#define VGA_COLS 80
#define VGA_ROWS 25

#define COM1 0x3F8

static u16 *vga = (u16 *)VGA_BASE;
static int vga_row, vga_col;
static u8 vga_attr = 0x07;

static int in_escape;
static int esc_state; /* 0 = after ESC, 1 = after '[' */
static char esc_buf[16];
static int esc_len;

/* ---------------------------------------------------------------- serial */

static void serial_putc(char c)
{
	while (!(inb(COM1 + 5) & 0x20))
		;
	outb(COM1, (u8)c);
}

void serial_init(void)
{
	outb(COM1 + 1, 0x00); /* disable interrupts */
	outb(COM1 + 3, 0x80); /* DLAB on */
	outb(COM1 + 0, 0x01); /* divisor 1 => 115200 baud */
	outb(COM1 + 1, 0x00);
	outb(COM1 + 3, 0x03); /* 8N1 */
	outb(COM1 + 2, 0xC7); /* FIFO on, clear, 14 byte threshold */
	outb(COM1 + 4, 0x0B); /* DTR | RTS | OUT2 */
}

/* ------------------------------------------------------------ vga output */

void console_clear(void)
{
	for (int i = 0; i < VGA_COLS * VGA_ROWS; i++)
		vga[i] = (u16)(' ' | (vga_attr << 8));
	vga_row = vga_col = 0;
	vga_attr = 0x07;
}

static void vga_update_cursor(void)
{
	u16 pos = (u16)(vga_row * VGA_COLS + vga_col);
	outb(0x3D4, 0x0F);
	outb(0x3D5, (u8)(pos & 0xFF));
	outb(0x3D4, 0x0E);
	outb(0x3D5, (u8)((pos >> 8) & 0xFF));
}

static void vga_scroll(void)
{
	for (int i = 0; i < (VGA_ROWS - 1) * VGA_COLS; i++)
		vga[i] = vga[i + VGA_COLS];
	for (int i = (VGA_ROWS - 1) * VGA_COLS; i < VGA_ROWS * VGA_COLS; i++)
		vga[i] = (u16)(' ' | (vga_attr << 8));
	vga_row = VGA_ROWS - 1;
}

static void vga_newline(void)
{
	vga_col = 0;
	if (++vga_row >= VGA_ROWS)
		vga_scroll();
	vga_update_cursor();
}

static void vga_putc_raw(char c)
{
	vga[vga_row * VGA_COLS + vga_col] = (u16)((u8)c | (vga_attr << 8));
	if (++vga_col >= VGA_COLS)
		vga_newline();
	vga_update_cursor();
}

static void vga_ansi(const char *seq, int len)
{
	int params[8] = {0};
	int nparams = 0, cur = 0, have_digit = 0;
	char final = 0;

	for (int i = 0; i < len; i++) {
		char c = seq[i];
		if (c >= '0' && c <= '9') {
			cur = cur * 10 + (c - '0');
			have_digit = 1;
		} else if (c == ';') {
			if (nparams < 8)
				params[nparams++] = have_digit ? cur : 0;
			cur = 0;
			have_digit = 0;
		} else {
			final = c;
			break;
		}
	}
	if (have_digit && nparams < 8)
		params[nparams++] = cur;

	switch (final) {
	case 'J':
		if (nparams == 0 || params[0] == 2) {
			for (int i = 0; i < VGA_COLS * VGA_ROWS; i++)
				vga[i] = (u16)(' ' | (vga_attr << 8));
			vga_row = vga_col = 0;
		}
		break;
	case 'H':
	case 'f': {
		int r = nparams >= 1 && params[0] ? params[0] : 1;
		int c = nparams >= 2 && params[1] ? params[1] : 1;
		vga_row = r - 1;
		vga_col = c - 1;
		if (vga_row < 0)
			vga_row = 0;
		if (vga_col < 0)
			vga_col = 0;
		break;
	}
	case 'K':
		for (int i = vga_col; i < VGA_COLS; i++)
			vga[vga_row * VGA_COLS + i] =
			    (u16)(' ' | (vga_attr << 8));
		break;
	case 'm':
		if (nparams == 0) {
			vga_attr = 0x07;
			break;
		}
		for (int i = 0; i < nparams; i++) {
			int p = params[i];
			if (p == 0) {
				vga_attr = 0x07;
			} else if (p >= 30 && p <= 37) {
				vga_attr = (u8)((vga_attr & 0xF0) |
						(p - 30));
			} else if (p >= 90 && p <= 97) {
				vga_attr = (u8)(((vga_attr & 0xF0) | 0x08) |
						(p - 90));
			} else if (p >= 40 && p <= 47) {
				vga_attr = (u8)((vga_attr & 0x0F) |
						((p - 40) << 4));
			} else if (p == 1) {
				vga_attr |= 0x08;
			} else if (p == 39) {
				vga_attr = (u8)((vga_attr & 0xF0) | 0x07);
			} else if (p == 49) {
				vga_attr = (u8)((vga_attr & 0x0F) | 0x70);
			}
		}
		break;
	}
	vga_update_cursor();
}

/* ------------------------------------------------------------- public API */

void console_putc(char c)
{
	serial_putc(c);

	if (in_escape) {
		if (esc_state == 0) {
			if (c == '[') {
				esc_state = 1;
				esc_len = 0;
			} else {
				in_escape = 0;
			}
		} else {
			if (esc_len < (int)sizeof(esc_buf))
				esc_buf[esc_len++] = c;
			if ((c >= '@' && c <= '~')) {
				vga_ansi(esc_buf, esc_len);
				in_escape = 0;
				esc_state = 0;
			}
		}
		return;
	}
	if (c == 0x1b) {
		in_escape = 1;
		esc_state = 0;
		return;
	}

	if (c == '\n') {
		vga_newline();
		return;
	}
	if (c == '\r') {
		vga_col = 0;
		vga_update_cursor();
		return;
	}
	if (c == '\b') {
		if (vga_col > 0) {
			vga_col--;
			vga[vga_row * VGA_COLS + vga_col] =
			    (u16)(' ' | (vga_attr << 8));
			vga_update_cursor();
		}
		return;
	}
	if (c == '\t') {
		int next = (vga_col / 8 + 1) * 8;
		while (vga_col < next && vga_col < VGA_COLS)
			vga_putc_raw(' ');
		return;
	}
	if ((u8)c < 0x20 || (u8)c == 0x7f)
		return;
	vga_putc_raw(c);
}

void console_write(const char *s, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		console_putc(s[i]);
		klog_write(&s[i], 1);
	}
}

/* ------------------------------------------------------------ kernel log */

#define KLOG_SIZE 16384
static char klog_buf[KLOG_SIZE];
static volatile size_t klog_head, klog_tail;

void klog_write(const char *s, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		size_t next = (klog_head + 1) % KLOG_SIZE;
		if (next == klog_tail)
			klog_tail = (klog_tail + 1) % KLOG_SIZE;
		klog_buf[klog_head] = s[i];
		klog_head = next;
	}
}

const char *klog_data(void)
{
	/* Normalise the ring in place so callers can read linearly. */
	static char out[KLOG_SIZE];
	size_t n = 0;
	for (size_t i = klog_tail; i != klog_head;
	     i = (i + 1) % KLOG_SIZE)
		out[n++] = klog_buf[i];
	out[n < KLOG_SIZE ? n : KLOG_SIZE - 1] = 0;
	return out;
}

size_t klog_size(void)
{
	return (klog_head + KLOG_SIZE - klog_tail) % KLOG_SIZE;
}

/* ------------------------------------------------------------- formatting */

struct out {
	char *buf;
	size_t size;
	size_t pos;
};

static void out_char(struct out *o, char c)
{
	if (o->pos + 1 < o->size)
		o->buf[o->pos] = c;
	o->pos++;
}

static void out_str(struct out *o, const char *s)
{
	if (!s)
		s = "(null)";
	while (*s)
		out_char(o, *s++);
}

static void out_uint(struct out *o, u32 v, int base, int width, char pad,
		     int upper, int negative)
{
	char tmp[32];
	const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
	int n = 0;

	if (v == 0)
		tmp[n++] = '0';
	while (v) {
		tmp[n++] = digits[v % (u32)base];
		v /= (u32)base;
	}
	if (negative)
		tmp[n++] = '-';

	while (n < width) {
		tmp[n++] = pad;
		width--;
	}
	while (n > 0)
		out_char(o, tmp[--n]);
}

int kvsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
	struct out o = {buf, size, 0};

	while (*fmt) {
		if (*fmt != '%') {
			out_char(&o, *fmt++);
			continue;
		}
		fmt++;
		int width = 0, left = 0, zero = 0, upper = 0, lng = 0;
		char pad = ' ';

		if (*fmt == '-') {
			left = 1;
			fmt++;
		}
		if (*fmt == '0') {
			zero = 1;
			fmt++;
		}
		while (*fmt >= '0' && *fmt <= '9') {
			width = width * 10 + (*fmt - '0');
			fmt++;
		}
		while (*fmt == 'l') {
			lng++;
			fmt++;
		}
		if (*fmt == 'z') {
			lng = 3;
			fmt++;
		}
		pad = zero && !left ? '0' : ' ';

		switch (*fmt) {
		case 'd':
		case 'i': {
			s32 v;
			if (lng >= 2)
				v = (s32)va_arg(ap, s64);
			else
				v = va_arg(ap, s32);
			int neg = v < 0;
			u32 uv = neg ? (u32)-v : (u32)v;
			out_uint(&o, uv, 10, width, pad, 0, neg);
			break;
		}
		case 'u': {
			u32 v;
			if (lng >= 2)
				v = (u32)va_arg(ap, u64);
			else
				v = va_arg(ap, u32);
			out_uint(&o, v, 10, width, pad, 0, 0);
			break;
		}
		case 'x':
		case 'X':
			upper = (*fmt == 'X');
			/* fallthrough */
		case 'o':
		case 'p': {
			u32 v;
			int base = (*fmt == 'o') ? 8 : 16;
			if (*fmt == 'p') {
				out_str(&o, "0x");
				base = 16;
				zero = 1;
				width = 8;
				pad = '0';
			}
			if (lng >= 2)
				v = (u32)va_arg(ap, u64);
			else if (*fmt == 'p')
				v = (u32)(size_t)va_arg(ap, void *);
			else
				v = va_arg(ap, u32);
			out_uint(&o, v, base, width, pad, upper, 0);
			break;
		}
		case 'c': {
			char c = (char)va_arg(ap, int);
			out_char(&o, c);
			break;
		}
		case 's': {
			const char *s = va_arg(ap, const char *);
			out_str(&o, s);
			break;
		}
		case '%':
			out_char(&o, '%');
			break;
		case 0:
			out_char(&o, '%');
			fmt--;
			break;
		default:
			out_char(&o, '%');
			out_char(&o, *fmt);
			break;
		}
		fmt++;
	}
	if (size)
		buf[o.pos < size ? o.pos : size - 1] = 0;
	return (int)o.pos;
}

int ksnprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	int r = kvsnprintf(buf, size, fmt, ap);
	va_end(ap);
	return r;
}

void kprintf(const char *fmt, ...)
{
	char buf[1024];
	va_list ap;
	va_start(ap, fmt);
	kvsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	for (char *p = buf; *p; p++)
		console_putc(*p);
}

__attribute__((noreturn)) void panic(const char *fmt, ...)
{
	interrupts_disable();
	va_list ap;
	va_start(ap, fmt);
	char buf[1024];
	kvsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);

	console_write("\n\033[41;97m BUFALI PANIC \033[0m\n", 30);
	console_write(buf, strlen(buf));
	console_write("\nSystem halted.\n", 16);
	for (;;)
		cpu_halt();
}

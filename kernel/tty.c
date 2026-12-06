/*
 * Bufali — terminal line discipline.
 *
 * The keyboard and the serial port both feed tty_input().  Input is cooked:
 * characters echo, backspace edits the line, Ctrl-C signals the foreground
 * process and Enter completes a line for readers.
 */
#include "console.h"
#include "dev.h"
#include "io.h"
#include "string.h"
#include "task.h"

#define COOKED_SIZE 4096
#define LINE_MAX 1024

static char cooked[COOKED_SIZE];
static u32 cooked_head, cooked_tail;
static char line[LINE_MAX];
static u32 line_len;
static int fg_pid;

static void *const tty_chan = &cooked;

void tty_init(void)
{
	cooked_head = cooked_tail = 0;
	line_len = 0;
	fg_pid = 0;
}

static void cooked_put(char c)
{
	u32 next = (cooked_head + 1) % COOKED_SIZE;
	if (next == cooked_tail)
		return; /* input overrun: drop */
	cooked[cooked_head] = c;
	cooked_head = next;
}

static void echo(const char *s, size_t n)
{
	console_write(s, n);
}

void tty_input(char c)
{
	if (c == '\r')
		c = '\n';

	if (c == 0x03) { /* Ctrl-C */
		echo("^C\n", 3);
		line_len = 0;
		if (fg_pid > 0)
			task_signal(fg_pid, SIGINT);
		return;
	}
	if (c == 0x1a) { /* Ctrl-Z: not implemented, ignore */
		return;
	}
	if (c == '\n') {
		echo("\n", 1);
		for (u32 i = 0; i < line_len; i++)
			cooked_put(line[i]);
		cooked_put('\n');
		line_len = 0;
		task_wakeup(tty_chan);
		return;
	}
	if (c == 0x7f || c == 0x08) {
		if (line_len) {
			line_len--;
			echo("\b \b", 3);
		}
		return;
	}
	if (c == '\t') {
		line[line_len < LINE_MAX - 1 ? line_len++ : line_len] = '\t';
		echo("\t", 1);
		return;
	}
	if ((u8)c < 0x20)
		return;
	if (line_len < LINE_MAX - 1) {
		line[line_len++] = c;
		echo(&c, 1);
	}
}

ssize_t tty_read(char *buf, size_t n)
{
	u32 avail = (cooked_head + COOKED_SIZE - cooked_tail) % COOKED_SIZE;
	if (!avail)
		return -EAGAIN;
	if (n > avail)
		n = avail;
	for (u32 i = 0; i < n; i++) {
		buf[i] = cooked[cooked_tail];
		cooked_tail = (cooked_tail + 1) % COOKED_SIZE;
	}
	return (ssize_t)n;
}

ssize_t tty_write(const char *buf, size_t n)
{
	console_write(buf, n);
	return (ssize_t)n;
}

void *tty_wait_chan(void)
{
	return (void *)tty_chan;
}

void tty_foreground(int fg)
{
	fg_pid = fg;
}

int tty_is_fg(void)
{
	return fg_pid;
}

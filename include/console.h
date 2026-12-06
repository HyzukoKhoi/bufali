#ifndef BUFALI_CONSOLE_H
#define BUFALI_CONSOLE_H

#include "types.h"

void console_init(void);
void serial_init(void);
void console_clear(void);
void console_putc(char c);
void console_write(const char *s, size_t n);
void kprintf(const char *fmt, ...);
int kvsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
int ksnprintf(char *buf, size_t size, const char *fmt, ...);

/* Kernel log ring buffer (also feeds /proc/kmsg and dmesg). */
void klog_write(const char *s, size_t n);
const char *klog_data(void);
size_t klog_size(void);

/* Fatal error: prints and halts the machine. */
__attribute__((noreturn)) void panic(const char *fmt, ...);

#define KASSERT(x)                                                              \
	do {                                                                     \
		if (!(x))                                                        \
			panic("assertion failed: %s:%d: %s", __FILE__, __LINE__,  \
			      #x);                                               \
	} while (0)

#endif

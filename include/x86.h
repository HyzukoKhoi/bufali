#ifndef BUFALI_X86_H
#define BUFALI_X86_H

#include "types.h"

/* Register frame pushed by isr_common.  The tail fields only exist when the
 * interrupt crossed a privilege boundary (CS.RPL == 3). */
struct regs {
	u32 gs, fs, es, ds;
	u32 edi, esi, ebp, esp;
	u32 ebx, edx, ecx, eax;
	u32 int_no, err;
	u32 eip, cs, eflags;
	u32 useresp, ss;
};

struct gdt_entry {
	u16 limit_lo;
	u16 base_lo;
	u8 base_mid;
	u8 access;
	u8 gran;
	u8 base_hi;
} __attribute__((packed));

struct idt_entry {
	u16 off_lo;
	u16 sel;
	u8 zero;
	u8 flags;
	u16 off_hi;
} __attribute__((packed));

struct tss {
	u32 prev_task, esp0, ss0, esp1, ss1, esp2, ss2;
	u32 cr3, eip, eflags;
	u32 eax, ecx, edx, ebx, esp, ebp, esi, edi;
	u32 es, cs, ss, ds, fs, gs;
	u32 ldt;
	u16 trap;
	u16 iomap_base;
} __attribute__((packed));

struct idt_ptr {
	u16 limit;
	u32 base;
} __attribute__((packed));

#define GDT_KERNEL_CODE 0x08
#define GDT_KERNEL_DATA 0x10
#define GDT_USER_CODE   0x1B
#define GDT_USER_DATA   0x23
#define GDT_TSS         0x28

#define IRQ_TIMER    0
#define IRQ_KEYBOARD 1
#define IRQ_CASCADE  2
#define IRQ_SERIAL   4

typedef void (*irq_handler_t)(struct regs *);

void gdt_init(void);
void tss_set_esp0(u32 esp0);
void idt_init(void);
void pic_init(void);
void pic_mask(int irq);
void pic_unmask(int irq);
void irq_register(int irq, irq_handler_t fn);
void irq_unregister(int irq);
struct regs *trap_dispatch(struct regs *r);

void pit_init(u32 hz);
u64 timer_ticks(void);
u32 timer_uptime_ms(void);
void timer_delay_ms(u32 ms);

void keyboard_init(void);
void serial_irq_enable(void);

void halt_forever(void) __attribute__((noreturn));

#endif

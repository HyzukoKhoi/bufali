/*
 * Bufali — IDT and 8259 PIC.
 */
#include "console.h"
#include "io.h"
#include "string.h"
#include "x86.h"

static struct idt_entry idt[256];
static struct idt_ptr idtr;

extern u32 isr_stub_table[48];
void isr128(void);

static void idt_set(int n, u32 handler, u16 sel, u8 flags)
{
	idt[n].off_lo = handler & 0xFFFF;
	idt[n].sel = sel;
	idt[n].zero = 0;
	idt[n].flags = flags;
	idt[n].off_hi = (handler >> 16) & 0xFFFF;
}

void idt_init(void)
{
	memset(idt, 0, sizeof(idt));
	for (int i = 0; i < 48; i++)
		idt_set(i, isr_stub_table[i], GDT_KERNEL_CODE, 0x8E);
	/* int 0x80 is callable from ring 3. */
	idt_set(0x80, (u32)isr128, GDT_KERNEL_CODE, 0xEE);

	idtr.limit = sizeof(idt) - 1;
	idtr.base = (u32)idt;
	__asm__ volatile("lidt %0" ::"m"(idtr));
}

/* ---- 8259 PIC -------------------------------------------------------- */

#define PIC1 0x20
#define PIC2 0xA0
#define PIC1_CMD PIC1
#define PIC1_DATA (PIC1 + 1)
#define PIC2_CMD PIC2
#define PIC2_DATA (PIC2 + 1)
#define ICW1_INIT 0x10
#define ICW1_ICW4 0x01
#define ICW4_8086 0x01

void pic_init(void)
{
	outb(PIC1_CMD, ICW1_INIT | ICW1_ICW4);
	io_wait();
	outb(PIC2_CMD, ICW1_INIT | ICW1_ICW4);
	io_wait();
	outb(PIC1_DATA, 0x20); /* master offset 32 */
	io_wait();
	outb(PIC2_DATA, 0x28); /* slave offset 40 */
	io_wait();
	outb(PIC1_DATA, 0x04); /* slave on IRQ2 */
	io_wait();
	outb(PIC2_DATA, 0x02);
	io_wait();
	outb(PIC1_DATA, ICW4_8086);
	io_wait();
	outb(PIC2_DATA, ICW4_8086);
	io_wait();

	/* Mask everything; drivers unmask what they use. */
	outb(PIC1_DATA, 0xFF);
	outb(PIC2_DATA, 0xFF);
}

void pic_mask(int irq)
{
	u16 port;
	u8 bit;
	if (irq < 8) {
		port = PIC1_DATA;
		bit = (u8)(1u << irq);
	} else {
		port = PIC2_DATA;
		bit = (u8)(1u << (irq - 8));
	}
	outb(port, inb(port) | bit);
}

void pic_unmask(int irq)
{
	u16 port;
	u8 bit;
	if (irq < 8) {
		port = PIC1_DATA;
		bit = (u8)(1u << irq);
	} else {
		port = PIC2_DATA;
		bit = (u8)(1u << (irq - 8));
		pic_unmask(2);
	}
	outb(port, inb(port) & (u8)~bit);
}

static irq_handler_t irq_handlers[16];

void irq_register(int irq, irq_handler_t fn)
{
	if (irq < 0 || irq > 15)
		return;
	irq_handlers[irq] = fn;
	pic_unmask(irq);
}

void irq_unregister(int irq)
{
	if (irq >= 0 && irq <= 15) {
		irq_handlers[irq] = NULL;
		pic_mask(irq);
	}
}

void irq_dispatch(int irq, struct regs *r)
{
	if (irq < 0 || irq > 15)
		return;
	if (irq_handlers[irq])
		irq_handlers[irq](r);
	if (irq >= 8)
		outb(PIC2_CMD, 0x20);
	outb(PIC1_CMD, 0x20);
}

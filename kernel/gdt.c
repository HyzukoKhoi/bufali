/*
 * Bufali — GDT and TSS.
 */
#include "console.h"
#include "string.h"
#include "x86.h"

static u64 gdt[6];
static struct tss tss;
static struct idt_ptr gdtr;

static void set_gdt_entry(int i, u32 base, u32 limit, u8 access, u8 gran)
{
	struct gdt_entry e;
	e.limit_lo = limit & 0xFFFF;
	e.base_lo = base & 0xFFFF;
	e.base_mid = (base >> 16) & 0xFF;
	e.access = access;
	e.gran = ((limit >> 16) & 0x0F) | (gran & 0xF0);
	e.base_hi = (base >> 24) & 0xFF;
	memcpy(&gdt[i], &e, sizeof(e));
}

static void flush_gdt(void)
{
	__asm__ volatile(
	    "lgdt (%0)\n"
	    "ljmp $0x08, $1f\n"
	    "1:\n"
	    "movw $0x10, %%ax\n"
	    "movw %%ax, %%ds\n"
	    "movw %%ax, %%es\n"
	    "movw %%ax, %%fs\n"
	    "movw %%ax, %%gs\n"
	    "movw %%ax, %%ss\n"
	    "movw $0x28, %%ax\n"
	    "ltr %%ax\n" ::"r"(&gdtr)
	    : "eax", "memory");
}

void tss_set_esp0(u32 esp0)
{
	tss.esp0 = esp0;
}

struct tss *tss_get(void)
{
	return &tss;
}

void gdt_init(void)
{
	memset(&tss, 0, sizeof(tss));
	tss.ss0 = GDT_KERNEL_DATA;
	tss.iomap_base = sizeof(tss);
	tss.cs = GDT_USER_CODE;
	tss.ss = tss.ds = tss.es = tss.fs = tss.gs = GDT_USER_DATA;

	set_gdt_entry(0, 0, 0, 0, 0);
	set_gdt_entry(1, 0, 0xFFFFF, 0x9A, 0xCF); /* kernel code */
	set_gdt_entry(2, 0, 0xFFFFF, 0x92, 0xCF); /* kernel data */
	set_gdt_entry(3, 0, 0xFFFFF, 0xFA, 0xCF); /* user code   */
	set_gdt_entry(4, 0, 0xFFFFF, 0xF2, 0xCF); /* user data   */
	set_gdt_entry(5, (u32)&tss, sizeof(tss) - 1, 0x89, 0x00); /* TSS */

	gdtr.limit = sizeof(gdt) - 1;
	gdtr.base = (u32)&gdt;
	flush_gdt();
}

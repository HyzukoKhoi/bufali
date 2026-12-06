/*
 * Bufali — trap dispatcher.
 */
#include "console.h"
#include "io.h"
#include "task.h"
#include "x86.h"

extern int need_resched;
struct regs *syscall_dispatch(struct regs *r);
void irq_dispatch(int irq, struct regs *r);

static const char *exception_names[32] = {
    "divide error",      "debug",              "non-maskable interrupt",
    "breakpoint",        "overflow",           "bound range exceeded",
    "invalid opcode",    "device not available", "double fault",
    "coprocessor segment", "invalid TSS",      "segment not present",
    "stack fault",       "general protection", "page fault",
    "reserved",          "x87 floating point", "alignment check",
    "machine check",     "SIMD floating point", "virtualisation",
    "control protection", "reserved",          "reserved",
    "reserved",          "reserved",           "reserved",
    "reserved",          "hypervisor",         "VMM communication",
    "security",          "reserved",
};

static void dump_regs(struct regs *r)
{
	kprintf("  eip=%p cs=%x eflags=%x err=%x\n", (void *)r->eip, r->cs,
		r->eflags, r->err);
	kprintf("  eax=%p ebx=%p ecx=%p edx=%p\n", (void *)r->eax,
		(void *)r->ebx, (void *)r->ecx, (void *)r->edx);
	kprintf("  esi=%p edi=%p ebp=%p esp=%p\n", (void *)r->esi,
		(void *)r->edi, (void *)r->ebp, (void *)r->esp);
	kprintf("  cr2=%p pid=%d (%s)\n", (void *)read_cr2(),
		current ? current->pid : -1,
		current ? current->name : "none");
}

struct regs *trap_dispatch(struct regs *r)
{
	if (current)
		current->frame = r;

	if (r->int_no == 0x80)
		return syscall_dispatch(r);

	if (r->int_no < 32) {
		int sig = SIGKILL;
		switch (r->int_no) {
		case 0:
			sig = SIGFPE;
			break;
		case 1:
		case 3:
			/* debug/breakpoint: ignore for now */
			return r;
		case 6:
			sig = SIGILL;
			break;
		case 14:
			sig = SIGSEGV;
			break;
		default:
			sig = SIGKILL;
			break;
		}
		if (r->cs & 3) {
			kprintf("\n%s [%d]: %s at %p\n",
				current->name, current->pid,
				exception_names[r->int_no & 31],
				(void *)r->eip);
			return do_exit(128 + sig);
		}
		kprintf("\nFATAL kernel exception %u: %s\n", r->int_no,
			exception_names[r->int_no & 31]);
		dump_regs(r);
		panic("unhandled kernel exception");
	}

	if (r->int_no < 48)
		irq_dispatch(r->int_no - 32, r);

	if (need_resched) {
		need_resched = 0;
		return schedule_from_trap(r);
	}

	if (current && current->pending && (r->cs & 3))
		return signal_check(r);

	return r;
}

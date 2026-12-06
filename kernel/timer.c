/*
 * Bufali — 8253/8254 PIT.
 */
#include "console.h"
#include "io.h"
#include "x86.h"

#define PIT_HZ 100
#define PIT_FREQ 1193182u

static volatile u64 ticks;
extern int need_resched;

static void pit_tick(struct regs *r)
{
	(void)r;
	ticks++;
	sched_tick();
}

void pit_init(u32 hz)
{
	if (!hz)
		hz = PIT_HZ;
	u32 divisor = PIT_FREQ / hz;
	outb(0x43, 0x36);
	outb(0x40, (u8)(divisor & 0xFF));
	outb(0x40, (u8)(divisor >> 8));
	irq_register(IRQ_TIMER, pit_tick);
	kprintf("pit: %u Hz\n", hz);
}

u64 timer_ticks(void)
{
	return ticks;
}

u32 timer_uptime_ms(void)
{
	return (u32)(ticks * (1000 / PIT_HZ));
}

void timer_delay_ms(u32 ms)
{
	u64 target = ticks + (ms / (1000 / PIT_HZ));
	while (ticks < target)
		cpu_halt();
}

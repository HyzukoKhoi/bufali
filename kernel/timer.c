/*
 * Bufali — PIT timer.
 */
#include "console.h"
#include "io.h"
#include "task.h"
#include "x86.h"

#define PIT_HZ 100

static volatile u64 ticks;

static void timer_irq(struct regs *r)
{
	(void)r;
	ticks++;
	sched_tick();
}

void pit_init(u32 hz)
{
	if (!hz)
		hz = 100;
	u32 divisor = 1193182 / hz;
	outb(0x43, 0x36);
	outb(0x40, (u8)(divisor & 0xFF));
	outb(0x40, (u8)((divisor >> 8) & 0xFF));
	irq_register(IRQ_TIMER, timer_irq);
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

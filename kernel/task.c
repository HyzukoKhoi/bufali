/*
 * Bufali — processes and the scheduler.
 *
 * Round-robin preemptive scheduling driven by the PIT.  Every task has its
 * own kernel stack, its own page directory (ring 3, protected memory) and a
 * saved interrupt frame; switching tasks means returning a different frame
 * to the interrupt epilogue in isr.S.
 */
#include "console.h"
#include "io.h"
#include "mm.h"
#include "string.h"
#include "task.h"
#include "vfs.h"
#include "x86.h"
#include "dev.h"

struct task *current;
static struct task tasks[MAX_TASKS];
static int ntasks;
static pid_t next_pid = 1;
static int sched_idx;
int need_resched;

extern u8 kernel_stack[], kernel_stack_top[];
int elf_load(u32 pd, const char *path, char *const argv[], char *const envp[],
	     u32 *entry_out, u32 *sp_out, u32 *brk_out);

void task_init(void)
{
	memset(tasks, 0, sizeof(tasks));
	ntasks = MAX_TASKS;
	next_pid = 1;
	sched_idx = 0;

	struct task *idle = &tasks[0];
	idle->pid = 0;
	idle->ppid = 0;
	idle->state = TASK_RUNNING;
	strcpy(idle->name, "idle");
	idle->kstack = (u32)kernel_stack;
	idle->kstack_top = (u32)kernel_stack_top;
	idle->pd = vmm_master_pd();
	idle->cwd = vfs_root();
	idle->uid = 0;
	idle->gid = 0;
	current = idle;
	tss_set_esp0(idle->kstack_top);
	vmm_switch(idle->pd);
	kprintf("sched: idle task ready, page directory %08x\n", idle->pd);
}

struct task *task_find(pid_t pid)
{
	for (int i = 0; i < ntasks; i++)
		if (tasks[i].state != TASK_FREE && tasks[i].pid == pid)
			return &tasks[i];
	return NULL;
}

struct task *task_alloc(void)
{
	for (int i = 1; i < ntasks; i++) {
		struct task *t = &tasks[i];
		if (t->state != TASK_FREE)
			continue;
		memset(t, 0, sizeof(*t));
		t->kstack = (u32)PHYS_TO_VIRT(pmm_alloc_pages(2));
		if (!t->kstack)
			return NULL;
		t->kstack_top = t->kstack + 2 * PAGE_SIZE;
		t->pd = vmm_create_pd();
		if (!t->pd) {
			pmm_free_pages(VIRT_TO_PHYS(t->kstack), 2);
			t->state = TASK_FREE;
			return NULL;
		}
		t->pid = next_pid++;
		t->state = TASK_READY;
		t->cwd = vfs_root();
		t->uid = 0;
		t->gid = 0;
		return t;
	}
	return NULL;
}

void task_free(struct task *t)
{
	if (!t)
		return;
	for (int fd = 0; fd < MAX_FDS; fd++)
		if (t->files[fd]) {
			file_put(t->files[fd]);
			t->files[fd] = NULL;
		}
	if (t->pd && t->pd != vmm_master_pd())
		vmm_destroy_pd(t->pd);
	if (t->kstack)
		pmm_free_pages(VIRT_TO_PHYS(t->kstack), 2);
	memset(t, 0, sizeof(*t));
	t->state = TASK_FREE;
}

static struct task *pick_next(void)
{
	for (int k = 1; k <= ntasks; k++) {
		int i = (sched_idx + k) % ntasks;
		struct task *t = &tasks[i];
		if (t->state == TASK_READY && t->frame)
			return t;
	}
	return NULL;
}

struct regs *schedule_from_trap(struct regs *r)
{
	if (r) {
		current->frame = r;
		if (current->state == TASK_RUNNING)
			current->state = TASK_READY;
	}
	struct task *next = pick_next();
	if (!next) {
		if (current->state != TASK_ZOMBIE)
			current->state = TASK_RUNNING;
		return r;
	}

	current = next;
	next->state = TASK_RUNNING;
	sched_idx = (int)(next - tasks);
	tss_set_esp0(next->kstack_top);
	if (next->pd != vmm_current_pd())
		vmm_switch(next->pd);

	if (next->pending && (next->frame->cs & 3)) {
		struct regs *nf = signal_check(next->frame);
		if (nf)
			return nf;
	}
	return next->frame;
}

void sched_tick(void)
{
	need_resched = 1;
	u32 now_ms = timer_uptime_ms();
	for (int i = 0; i < ntasks; i++) {
		struct task *t = &tasks[i];
		if (t->state == TASK_BLOCKED && t->wake_tick &&
		    now_ms >= t->wake_tick) {
			t->wake_tick = 0;
			t->chan = NULL;
			t->state = TASK_READY;
		}
		if (t->state != TASK_FREE)
			t->total_ticks++;
	}
}

void task_block_chan(void *chan)
{
	current->chan = chan;
	current->state = TASK_BLOCKED;
}

void task_wakeup(void *chan)
{
	for (int i = 0; i < ntasks; i++) {
		struct task *t = &tasks[i];
		if (t->state == TASK_BLOCKED && t->chan == chan) {
			t->chan = NULL;
			t->wake_tick = 0;
			t->state = TASK_READY;
		}
	}
}

void task_wakeup_pid(pid_t pid)
{
	struct task *t = task_find(pid);
	if (t && t->state == TASK_BLOCKED) {
		t->chan = NULL;
		t->state = TASK_READY;
	}
}

int task_sleep_ms(u32 ms)
{
	u32 now = timer_uptime_ms();
	current->wake_tick = now + ms;
	current->chan = &current->wake_tick;
	current->state = TASK_BLOCKED;
	return 0;
}

/* --------------------------------------------------------------- signals */

int task_signal(pid_t pid, int sig)
{
	struct task *t = task_find(pid);
	if (!t || t->state == TASK_FREE)
		return -ESRCH;
	if (sig <= 0 || sig >= NSIG)
		return -EINVAL;
	t->pending |= 1u << sig;
	if (t->state == TASK_BLOCKED) {
		t->chan = NULL;
		t->wake_tick = 0;
		t->state = TASK_READY;
	}
	return 0;
}

struct regs *signal_check(struct regs *r)
{
	if (!r || !(r->cs & 3) || !current)
		return NULL;
	u32 pending = current->pending & ~current->blocked_mask;
	if (!pending)
		return NULL;

	for (int sig = 1; sig < NSIG; sig++) {
		if (!(pending & (1u << sig)))
			continue;
		current->pending &= ~(1u << sig);
		void *handler = current->handlers[sig];
		if (handler == SIG_IGN)
			continue;
		if (handler == SIG_DFL) {
			if (sig == SIGCHLD || sig == SIGCONT ||
			    sig == SIGALRM)
				continue;
			kprintf("\n[%d] %s: terminated by signal %d\n",
				current->pid, current->name, sig);
			if (sig == SIGINT)
				kprintf("^C\n");
			return do_exit(128 + sig);
		}
		/* Handler: push a fake return frame on the user stack. */
		u32 sp = r->useresp - 8;
		u32 frame[2] = {r->eip, (u32)sig};
		if (!user_range_ok(sp, 8))
			continue;
		memcpy((void *)sp, frame, sizeof(frame));
		r->useresp = sp;
		r->eip = (u32)handler;
		return NULL;
	}
	return NULL;
}

void task_set_fg(pid_t pid)
{
	current->fg = 1;
	tty_foreground(pid);
}

pid_t task_fg(void)
{
	return tty_is_fg();
}

/* ------------------------------------------------------------- processes */

static void open_stdio(struct task *t)
{
	struct inode *tty = vfs_lookup("/dev/tty0", NULL);
	if (!tty)
		return;
	for (int fd = 0; fd < 3; fd++) {
		t->files[fd] = file_alloc(tty, fd == 0 ? O_RDONLY : O_WRONLY);
		if (t->files[fd])
			t->files[fd]->refcount = 1;
	}
	inode_put(tty);
}

int do_fork(struct regs *r)
{
	if (!r)
		return -EINVAL;
	struct task *t = task_alloc();
	if (!t)
		return -ENOMEM;

	if (vmm_copy_user(t->pd, current->pd)) {
		task_free(t);
		return -ENOMEM;
	}

	t->ppid = current->pid;
	t->cwd = current->cwd;
	if (t->cwd)
		t->cwd->refcount++;
	t->uid = current->uid;
	t->gid = current->gid;
	t->brk = current->brk;
	t->brk_end = current->brk_end;
	t->blocked_mask = current->blocked_mask;
	memcpy(t->handlers, current->handlers, sizeof(t->handlers));
	for (int fd = 0; fd < MAX_FDS; fd++)
		if (current->files[fd])
			t->files[fd] = file_get(current->files[fd]);
	strncpy(t->name, current->name, sizeof(t->name) - 1);

	struct regs *fr = (struct regs *)(t->kstack_top - sizeof(struct regs));
	memcpy(fr, r, sizeof(*fr));
	fr->eax = 0; /* child returns 0 from fork */
	fr->gs = fr->fs = fr->es = fr->ds = GDT_USER_DATA;
	t->esp = (u32)fr;
	t->frame = fr;
	return t->pid;
}

struct regs *do_exec(struct regs *r, const char *path, char *const argv[],
		     char *const envp[])
{
	(void)r;
	u32 entry = 0, sp = 0, brk = 0;
	vmm_free_user(current->pd);
	int rc = elf_load(current->pd, path, argv, envp, &entry, &sp, &brk);
	if (rc)
		return NULL;

	current->brk = brk;
	current->brk_end = brk;
	strncpy(current->name, vfs_basename(path), sizeof(current->name) - 1);
	current->handlers[SIGCHLD] = SIG_DFL;
	current->handlers[SIGINT] = SIG_DFL;

	struct regs *fr = (struct regs *)(current->kstack_top -
					  sizeof(struct regs));
	memset(fr, 0, sizeof(*fr));
	fr->gs = fr->fs = fr->es = fr->ds = GDT_USER_DATA;
	fr->int_no = 0;
	fr->err = 0;
	fr->eip = entry;
	fr->cs = GDT_USER_CODE;
	fr->eflags = 0x202;
	fr->useresp = sp;
	fr->ss = GDT_USER_DATA;
	current->esp = (u32)fr;
	current->frame = fr;
	return fr;
}

pid_t task_spawn(const char *path, char *const argv[], char *const envp[])
{
	struct task *t = task_alloc();
	if (!t)
		return -ENOMEM;

	u32 entry, sp, brk;
	int rc = elf_load(t->pd, path, argv, envp, &entry, &sp, &brk);
	if (rc) {
		kprintf("sched: cannot load %s (%d)\n", path, rc);
		task_free(t);
		return rc;
	}
	t->brk = brk;
	t->brk_end = brk;
	t->ppid = 0;
	t->uid = 0;
	t->gid = 0;
	strncpy(t->name, vfs_basename(path), sizeof(t->name) - 1);
	open_stdio(t);

	struct regs *fr = (struct regs *)(t->kstack_top - sizeof(struct regs));
	memset(fr, 0, sizeof(*fr));
	fr->gs = fr->fs = fr->es = fr->ds = GDT_USER_DATA;
	fr->eip = entry;
	fr->cs = GDT_USER_CODE;
	fr->eflags = 0x202;
	fr->useresp = sp;
	fr->ss = GDT_USER_DATA;
	t->esp = (u32)fr;
	t->frame = fr;
	t->state = TASK_READY;
	return t->pid;
}

struct regs *do_exit(int code)
{
	current->exit_code = code;
	current->state = TASK_ZOMBIE;
	current->pending = 0;

	for (int fd = 0; fd < MAX_FDS; fd++)
		if (current->files[fd]) {
			file_put(current->files[fd]);
			current->files[fd] = NULL;
		}
	if (current->pd != vmm_master_pd())
		vmm_free_user(current->pd);

	struct task *parent = task_find(current->ppid);
	if (parent) {
		task_wakeup(parent);
		task_signal(parent->pid, SIGCHLD);
	}
	return schedule_from_trap(NULL);
}

pid_t do_waitpid(pid_t pid, u32 ustatus, int options, int *blocked)
{
	int have_child = 0;

	for (int i = 0; i < ntasks; i++) {
		struct task *t = &tasks[i];
		if (t->state == TASK_FREE || t->ppid != current->pid)
			continue;
		if (pid > 0 && t->pid != pid)
			continue;
		if (t->state == TASK_ZOMBIE) {
			pid_t got = t->pid;
			if (ustatus) {
				int st = t->exit_code;
				if (copy_to_user((void *)ustatus, &st, sizeof(int)))
					return -EFAULT;
			}
			task_free(t);
			return got;
		}
		have_child = 1;
	}

	if (!have_child)
		return -ECHILD;
	if (options & WNOHANG)
		return 0;
	*blocked = 1;
	return -EAGAIN;
}

int do_kill(pid_t pid, int sig)
{
	return task_signal(pid, sig);
}

/* ------------------------------------------------------------ user copy */

int user_range_ok(u32 addr, size_t len)
{
	if (!len)
		return 1;
	if (addr >= USER_LIMIT || addr + len < addr)
		return 0;
	u32 end = addr + (u32)len;
	for (u32 page = addr & PAGE_MASK; page < end; page += PAGE_SIZE)
		if (!vmm_translate(current->pd, page))
			return 0;
	return 1;
}

int copy_to_user(void *dst, const void *src, size_t n)
{
	if (!user_range_ok((u32)dst, n))
		return -EFAULT;
	memcpy(dst, src, n);
	return 0;
}

int copy_from_user(void *dst, const void *src, size_t n)
{
	if (!user_range_ok((u32)src, n))
		return -EFAULT;
	memcpy(dst, src, n);
	return 0;
}

/* ---------------------------------------------------------------- stats */

int task_count(void)
{
	int n = 0;
	for (int i = 0; i < ntasks; i++)
		if (tasks[i].state != TASK_FREE)
			n++;
	return n;
}

void task_dump(char *buf, size_t n)
{
	size_t used = 0;
	used += (size_t)ksnprintf(
	    buf, n, "  PID  PPID STAT  NAME        TICKS\n");
	for (int i = 0; i < ntasks && used < n; i++) {
		struct task *t = &tasks[i];
		if (t->state == TASK_FREE)
			continue;
		const char *st = "?";
		switch (t->state) {
		case TASK_READY:
			st = "ready";
			break;
		case TASK_RUNNING:
			st = "run";
			break;
		case TASK_BLOCKED:
			st = "block";
			break;
		case TASK_ZOMBIE:
			st = "zomb";
			break;
		}
		used += (size_t)ksnprintf(buf + used,
					  n > used ? n - used : 0,
					  "%5d %5d %-5s %-12s %u\n", t->pid,
					  t->ppid, st, t->name, t->total_ticks);
	}
}

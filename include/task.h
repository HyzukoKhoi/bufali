#ifndef BUFALI_TASK_H
#define BUFALI_TASK_H

#include "abi.h"
#include "types.h"
#include "x86.h"

#define MAX_TASKS 64
#define TASK_NSIG 32
#define MAX_FDS 16
#define USER_CODE_BASE 0x08048000u
#define USER_STACK_TOP 0xBFF00000u
#define USER_STACK_PAGES 64
#define USER_HEAP_MAX 0x0C000000u

enum task_state {
	TASK_FREE = 0,
	TASK_READY,
	TASK_RUNNING,
	TASK_BLOCKED,
	TASK_ZOMBIE,
};

struct file;
struct inode;

struct task {
	pid_t pid;
	pid_t ppid;
	int state;
	char name[32];

	u32 esp;        /* saved register frame (points into kstack) */
	u32 kstack;     /* base (direct mapped virtual address) */
	u32 kstack_top;
	u32 pd;         /* page directory physical address */

	struct inode *cwd;
	struct file *files[MAX_FDS];

	u32 pending;
	u32 blocked_mask;
	void *handlers[TASK_NSIG];

	void *chan;      /* wait channel */
	u32 wake_tick;
	int sleeping;
	int fg;          /* receives terminal signals */
	int exit_code;

	u32 sysno;       /* syscall currently in progress (restart support) */
	uid_t uid;
	gid_t gid;
	u32 brk;         /* user heap break */
	u32 brk_end;

	struct regs *frame; /* frame of the current trap */
	u32 total_ticks;
};

extern struct task *current;
extern struct regs *task_switch_from;

void task_init(void);
struct task *task_find(pid_t pid);
struct task *task_alloc(void);
void task_free(struct task *t);
pid_t task_spawn(const char *path, char *const argv[], char *const envp[]);

void schedule(void);
void sched_tick(void);
struct regs *schedule_from_trap(struct regs *r);

void task_block_chan(void *chan);
void task_wakeup(void *chan);
void task_wakeup_pid(pid_t pid);

int do_fork(struct regs *r);
struct regs *do_exec(struct regs *r, const char *path, char *const argv[],
		     char *const envp[]);
struct regs *do_exit(int code);
pid_t do_waitpid(pid_t pid, u32 ustatus, int options, int *blocked);
int do_kill(pid_t pid, int sig);
struct regs *signal_check(struct regs *r);
void signal_wake(void);
int task_signal(pid_t pid, int sig);
void task_set_fg(pid_t pid);
pid_t task_fg(void);

/* Sleep/blocking support used by syscalls. */
int task_sleep_ms(u32 ms);

/* User memory helpers. */
int copy_to_user(void *dst, const void *src, size_t n);
int copy_from_user(void *dst, const void *src, size_t n);
int user_range_ok(u32 addr, size_t len);

/* Scheduler statistics. */
int task_count(void);
void task_dump(char *buf, size_t n);

#endif

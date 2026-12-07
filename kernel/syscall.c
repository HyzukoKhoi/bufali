/*
 * Bufali — system call dispatch (int 0x80).
 */
#include "console.h"
#include "dev.h"
#include "mm.h"
#include "string.h"
#include "task.h"
#include "vfs.h"
#include "x86.h"

#define A0 ((u32)r->ebx)
#define A1 ((u32)r->ecx)
#define A2 ((u32)r->edx)
#define A3 ((u32)r->esi)
#define A4 ((u32)r->edi)
#define A5 ((u32)r->ebp)

int elf_load(u32 pd, const char *path, char *const argv[], char *const envp[],
	     u32 *entry_out, u32 *sp_out, u32 *brk_out);
void *file_pipe_chan(struct file *f);
void *devfs_wait_chan(struct inode *in);

static int copy_string(u32 uaddr, char *dst, size_t max)
{
	for (size_t i = 0; i < max; i++) {
		if (copy_from_user(&dst[i], (const void *)(uaddr + i), 1))
			return -EFAULT;
		if (!dst[i])
			return 0;
	}
	dst[max - 1] = 0;
	return -ENOENT;
}

static int copy_argv(u32 uargv, char *strings, size_t strings_sz,
		     char *out[], int maxargs)
{
	if (!uargv) {
		out[0] = NULL;
		return 0;
	}
	size_t used = 0;
	int argc = 0;
	for (int i = 0; i < maxargs; i++) {
		u32 ptr;
		if (copy_from_user(&ptr, (const void *)(uargv + i * 4), 4))
			return -EFAULT;
		if (!ptr)
			break;
		if (used + 128 > strings_sz)
			break;
		if (copy_string(ptr, strings + used, 128))
			return -EFAULT;
		out[argc++] = strings + used;
		used += strlen(strings + used) + 1;
	}
	out[argc] = NULL;
	return 0;
}

static struct file *fd_file(int fd)
{
	if (fd < 0 || fd >= MAX_FDS)
		return NULL;
	return current->files[fd];
}

static int fd_install(struct file *f)
{
	for (int fd = 0; fd < MAX_FDS; fd++) {
		if (!current->files[fd]) {
			current->files[fd] = f;
			return fd;
		}
	}
	return -EMFILE;
}

static struct regs *block_restart(struct regs *r, void *chan)
{
	if (!chan)
		return r;
	if (current->pending & ~current->blocked_mask) {
		r->eax = -EINTR;
		return r;
	}
	task_block_chan(chan);
	r->eax = current->sysno;
	r->eip -= 2; /* re-execute int 0x80 after we are woken */
	return schedule_from_trap(r);
}

static void *file_wait_chan(struct file *f)
{
	if (f->ops && f->priv) {
		void *c = file_pipe_chan(f);
		if (c)
			return c;
	}
	if (f->inode)
		return devfs_wait_chan(f->inode);
	return NULL;
}

struct regs *syscall_dispatch(struct regs *r)
{
	current->frame = r;
	current->sysno = r->eax;
	s32 ret = -ENOSYS;
	struct regs *new_frame = NULL;

	switch (r->eax) {
	case SYS_EXIT:
		return do_exit((int)A0);

	case SYS_READ: {
		struct file *f = fd_file((int)A0);
		if (!f)
			return (r->eax = -EBADF), r;
		if (!user_range_ok(A1, A2))
			return (r->eax = -EFAULT), r;
		ret = (s32)vfs_read(f, (char *)A1, A2);
		if (ret == -EAGAIN) {
			new_frame = block_restart(r, file_wait_chan(f));
			return new_frame;
		}
		break;
	}

	case SYS_WRITE: {
		struct file *f = fd_file((int)A0);
		if (!f)
			return (r->eax = -EBADF), r;
		if (!user_range_ok(A1, A2))
			return (r->eax = -EFAULT), r;
		ret = (s32)vfs_write(f, (const char *)A1, A2);
		if (ret == -EAGAIN) {
			new_frame = block_restart(r, file_wait_chan(f));
			return new_frame;
		}
		break;
	}

	case SYS_OPEN: {
		char path[256];
		if (copy_string(A0, path, sizeof(path)))
			return (r->eax = -EFAULT), r;
		struct inode *in = vfs_lookup(path, current->cwd);
		if (!in && (A1 & O_CREAT)) {
			struct inode *parent;
			char name[64];
			int rc = vfs_resolve_parent(path, current->cwd, &parent,
						    name, sizeof(name));
			if (rc)
				return (r->eax = rc), r;
			if (!vfs_permission(parent, 2))
				return (r->eax = -EACCES), r;
			rc = parent->ops->create(parent, name, A2 & 0777, &in);
			if (rc)
				return (r->eax = rc), r;
		}
		if (!in)
			return (r->eax = -ENOENT), r;
		if (S_ISDIR(in->mode) && (A1 & O_ACCMODE) != O_RDONLY)
			return (r->eax = -EISDIR), r;
		if ((A1 & O_ACCMODE) == O_RDONLY && !vfs_permission(in, 4))
			return (r->eax = -EACCES), r;
		if ((A1 & O_ACCMODE) != O_RDONLY && !vfs_permission(in, 2))
			return (r->eax = -EACCES), r;
		if ((A1 & O_TRUNC) && in->ops->truncate)
			in->ops->truncate(in, 0);
		struct file *f = file_alloc(in, (int)A1);
		inode_put(in);
		if (!f)
			return (r->eax = -ENOMEM), r;
		ret = fd_install(f);
		if (ret < 0) {
			file_put(f);
			return (r->eax = ret), r;
		}
		break;
	}

	case SYS_CLOSE: {
		struct file *f = fd_file((int)A0);
		if (!f)
			return (r->eax = -EBADF), r;
		current->files[(int)A0] = NULL;
		file_put(f);
		ret = 0;
		break;
	}

	case SYS_LSEEK: {
		struct file *f = fd_file((int)A0);
		if (!f)
			return (r->eax = -EBADF), r;
		ret = (s32)vfs_lseek(f, (off_t)A1, (int)A2);
		break;
	}

	case SYS_STAT: {
		char path[256];
		struct stat st;
		if (copy_string(A0, path, sizeof(path)))
			return (r->eax = -EFAULT), r;
		struct inode *in = vfs_lookup(path, current->cwd);
		if (!in)
			return (r->eax = -ENOENT), r;
		vfs_stat(in, &st);
		if (copy_to_user((void *)A1, &st, sizeof(st)))
			return (r->eax = -EFAULT), r;
		inode_put(in);
		ret = 0;
		break;
	}

	case SYS_FSTAT: {
		struct file *f = fd_file((int)A0);
		struct stat st;
		if (!f)
			return (r->eax = -EBADF), r;
		if (!f->inode)
			return (r->eax = -EINVAL), r;
		vfs_stat(f->inode, &st);
		if (copy_to_user((void *)A1, &st, sizeof(st)))
			return (r->eax = -EFAULT), r;
		ret = 0;
		break;
	}

	case SYS_MKDIR: {
		char path[256], name[64];
		if (copy_string(A0, path, sizeof(path)))
			return (r->eax = -EFAULT), r;
		struct inode *parent;
		int rc = vfs_resolve_parent(path, current->cwd, &parent, name,
					    sizeof(name));
		if (rc)
			return (r->eax = rc), r;
		ret = parent->ops->mkdir(parent, name, A1 & 0777);
		break;
	}

	case SYS_UNLINK: {
		char path[256], name[64];
		if (copy_string(A0, path, sizeof(path)))
			return (r->eax = -EFAULT), r;
		struct inode *parent;
		int rc = vfs_resolve_parent(path, current->cwd, &parent, name,
					    sizeof(name));
		if (rc)
			return (r->eax = rc), r;
		if (!parent->ops->unlink)
			return (r->eax = -EPERM), r;
		ret = parent->ops->unlink(parent, name);
		break;
	}

	case SYS_GETDENTS: {
		struct file *f = fd_file((int)A0);
		if (!f)
			return (r->eax = -EBADF), r;
		if (!user_range_ok(A1, A2))
			return (r->eax = -EFAULT), r;
		char debuf[160];
		struct dirent *de = (struct dirent *)debuf;
		int total = 0;
		u32 bufaddr = A1;
		while ((u32)total + sizeof(struct dirent) + 64 <= A2) {
			int rc = f->ops->readdir
				     ? f->ops->readdir(f, de, sizeof(debuf))
				     : -ENOTDIR;
			if (rc < 0)
				return (r->eax = rc), r;
			if (rc == 0)
				break;
			u32 reclen = de->d_reclen;
			if (reclen > A2 - (u32)total)
				break;
			if (copy_to_user((void *)(bufaddr + (u32)total), de,
					 reclen))
				return (r->eax = -EFAULT), r;
			total += (int)reclen;
		}
		ret = total;
		break;
	}

	case SYS_CHDIR: {
		char path[256];
		if (copy_string(A0, path, sizeof(path)))
			return (r->eax = -EFAULT), r;
		struct inode *in = vfs_lookup(path, current->cwd);
		if (!in)
			return (r->eax = -ENOENT), r;
		if (!S_ISDIR(in->mode))
			return (r->eax = -ENOTDIR), r;
		if (!vfs_permission(in, 1))
			return (r->eax = -EACCES), r;
		in->refcount++;
		inode_put(current->cwd);
		current->cwd = in;
		ret = 0;
		break;
	}

	case SYS_GETCWD: {
		char path[256];
		char parts[32][64];
		int n = 0;
		struct inode *in = current->cwd;
		while (in && in != vfs_root() && n < 32) {
			if (vfs_inode_name(in, parts[n], sizeof(parts[n])))
				break;
			n++;
			in = in->parent;
		}
		u32 len = 0;
		path[len++] = '/';
		while (n > 0) {
			n--;
			u32 l = (u32)strlen(parts[n]);
			if (len + l + 2 >= sizeof(path))
				break;
			memcpy(path + len, parts[n], l);
			len += l;
			path[len++] = '/';
		}
		if (len > 1)
			len--;
		path[len] = 0;
		if (A1 <= len)
			return (r->eax = -EINVAL), r;
		if (copy_to_user((void *)A0, path, len + 1))
			return (r->eax = -EFAULT), r;
		ret = (s32)len;
		break;
	}

	case SYS_FORK:
		ret = do_fork(r);
		break;

	case SYS_EXECVE: {
		char path[256];
		char strings[1024];
		char *argv[16];
		char *envp[16];
		if (copy_string(A0, path, sizeof(path)))
			return (r->eax = -EFAULT), r;
		if (copy_argv(A1, strings, sizeof(strings), argv, 15))
			return (r->eax = -EFAULT), r;
		char envbuf[512];
		char *envp_ptrs[16];
		int rc = copy_argv(A2, envbuf, sizeof(envbuf), envp_ptrs, 15);
		if (rc)
			return (r->eax = -EFAULT), r;
		(void)envp;
		new_frame = do_exec(r, path, argv, envp_ptrs);
		if (!new_frame)
			return (r->eax = -ENOENT), r;
		return new_frame;
	}

	case SYS_WAITPID: {
		int blocked = 0;
		ret = do_waitpid((pid_t)A0, A1, (int)A2, &blocked);
		if (blocked) {
			new_frame = block_restart(r, current);
			return new_frame;
		}
		break;
	}

	case SYS_GETPID:
		ret = current->pid;
		break;
	case SYS_GETPPID:
		ret = current->ppid;
		break;

	case SYS_KILL:
		ret = do_kill((pid_t)A0, (int)A1);
		break;

	case SYS_SIGNAL: {
		int sig = (int)A0;
		if (sig <= 0 || sig >= NSIG || sig == SIGKILL)
			return (r->eax = -EINVAL), r;
		void *old = current->handlers[sig];
		current->handlers[sig] = (void *)A1;
		ret = (s32)(u32)old;
		break;
	}

	case SYS_PIPE: {
		struct file *rd, *wr;
		int rc = pipe_create(&rd, &wr);
		if (rc)
			return (r->eax = rc), r;
		int rfd = fd_install(rd);
		if (rfd < 0) {
			file_put(rd);
			file_put(wr);
			return (r->eax = rfd), r;
		}
		int wfd = fd_install(wr);
		if (wfd < 0) {
			current->files[rfd] = NULL;
			file_put(rd);
			file_put(wr);
			return (r->eax = wfd), r;
		}
		int fds[2] = {rfd, wfd};
		if (copy_to_user((void *)A0, fds, sizeof(fds))) {
			current->files[rfd] = NULL;
			current->files[wfd] = NULL;
			file_put(rd);
			file_put(wr);
			return (r->eax = -EFAULT), r;
		}
		ret = 0;
		break;
	}

	case SYS_DUP: {
		struct file *f = fd_file((int)A0);
		if (!f)
			return (r->eax = -EBADF), r;
		ret = fd_install(file_get(f));
		break;
	}

	case SYS_DUP2: {
		int oldfd = (int)A0, newfd = (int)A1;
		struct file *f = fd_file(oldfd);
		if (!f || newfd < 0 || newfd >= MAX_FDS)
			return (r->eax = -EBADF), r;
		if (oldfd == newfd) {
			ret = newfd;
			break;
		}
		if (current->files[newfd])
			file_put(current->files[newfd]);
		current->files[newfd] = file_get(f);
		ret = newfd;
		break;
	}

	case SYS_SBRK: {
		s32 delta = (s32)A0;
		u32 old = current->brk;
		u32 want = old + (u32)delta;
		if (want < current->brk || want > USER_HEAP_MAX)
			return (r->eax = -ENOMEM), r;
		u32 start = ALIGN_UP(old, PAGE_SIZE);
		u32 end = ALIGN_UP(want, PAGE_SIZE);
		for (u32 va = start; va < end; va += PAGE_SIZE) {
			u32 page = pmm_alloc_page();
			if (!page)
				return (r->eax = -ENOMEM), r;
			if (vmm_map(current->pd, va, page,
				    PTE_WRITE | PTE_USER)) {
				pmm_free_page(page);
				return (r->eax = -ENOMEM), r;
			}
		}
		current->brk = want;
		if (current->brk > current->brk_end)
			current->brk_end = current->brk;
		ret = (s32)old;
		break;
	}

	case SYS_SLEEP: {
		u32 ms = A0;
		if (!current->sleeping) {
			if (current->pending & ~current->blocked_mask)
				return (r->eax = -EINTR), r;
			/* timer-based wakeup, then restart */
			current->sleeping = 1;
			current->wake_tick = timer_uptime_ms() + ms;
			current->chan = &current->wake_tick;
			current->state = TASK_BLOCKED;
			r->eax = current->sysno;
			r->eip -= 2;
			return schedule_from_trap(r);
		}
		current->sleeping = 0;
		ret = 0;
		break;
	}

	case SYS_UPTIME:
		ret = (s32)timer_uptime_ms();
		break;

	case SYS_UNAME: {
		struct utsname u;
		memset(&u, 0, sizeof(u));
		strcpy(u.sysname, "Bufali");
		strcpy(u.nodename, "bufali");
		strcpy(u.release, BUFALI_RELEASE);
		strcpy(u.version, BUFALI_VERSION " (built from scratch)");
		strcpy(u.machine, BUFALI_MACHINE);
		if (copy_to_user((void *)A0, &u, sizeof(u)))
			return (r->eax = -EFAULT), r;
		ret = 0;
		break;
	}

	case SYS_MOUNT: {
		char src[128], target[128], type[32];
		if (copy_string(A0, src, sizeof(src)) ||
		    copy_string(A1, target, sizeof(target)) ||
		    copy_string(A2, type, sizeof(type)))
			return (r->eax = -EFAULT), r;
		struct fs_type *ft = NULL;
		if (!strcmp(type, "ramfs"))
			ft = &ramfs_type;
		else if (!strcmp(type, "devfs"))
			ft = &devfs_type;
		else if (!strcmp(type, "procfs"))
			ft = &procfs_type;
		else if (!strcmp(type, "bufs"))
			ft = &bufs_type;
		if (!ft)
			return (r->eax = -ENODEV), r;
		ret = vfs_mount(target, ft, src);
		break;
	}

	case SYS_UMOUNT: {
		char path[128];
		if (copy_string(A0, path, sizeof(path)))
			return (r->eax = -EFAULT), r;
		ret = vfs_umount(path);
		break;
	}

	case SYS_CHMOD: {
		char path[128];
		if (copy_string(A0, path, sizeof(path)))
			return (r->eax = -EFAULT), r;
		struct inode *in = vfs_lookup(path, current->cwd);
		if (!in)
			return (r->eax = -ENOENT), r;
		in->mode = (in->mode & 0170000) | (A1 & 07777);
		ret = 0;
		break;
	}

	case SYS_GETUID:
		ret = (s32)current->uid;
		break;
	case SYS_GETGID:
		ret = (s32)current->gid;
		break;

	case SYS_SETFG:
		task_set_fg((pid_t)A0);
		ret = 0;
		break;

	default:
		ret = -ENOSYS;
		break;
	}

	r->eax = ret;
	if (current->pending && (r->cs & 3)) {
		struct regs *nf = signal_check(r);
		if (nf)
			return nf;
	}
	return r;
}

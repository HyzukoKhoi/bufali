/*
 * Bufali — pipes.
 */
#include "mm.h"
#include "string.h"
#include "task.h"
#include "vfs.h"

#define PIPE_SIZE 4096

struct pipe {
	u8 buf[PIPE_SIZE];
	u32 head, tail;
	int readers;
	int writers;
	int broken;
};

static void *pipe_chan(struct pipe *p)
{
	return p;
}

static ssize_t pipe_read(struct file *f, char *buf, size_t n)
{
	struct pipe *p = f->priv;
	if (!p->broken && p->head == p->tail) {
		if (!p->writers)
			return 0; /* EOF */
		return -EAGAIN;
	}
	u32 avail = (p->head + PIPE_SIZE - p->tail) % PIPE_SIZE;
	if (!avail && !p->writers)
		return 0;
	if (n > avail)
		n = avail;
	for (u32 i = 0; i < n; i++) {
		buf[i] = p->buf[p->tail];
		p->tail = (p->tail + 1) % PIPE_SIZE;
	}
	task_wakeup(pipe_chan(p));
	return (ssize_t)n;
}

static ssize_t pipe_write(struct file *f, const char *buf, size_t n)
{
	struct pipe *p = f->priv;
	if (!p->readers)
		return -EPIPE;
	u32 done = 0;
	while (done < n) {
		u32 used = (p->head + PIPE_SIZE - p->tail) % PIPE_SIZE;
		u32 space = PIPE_SIZE - 1 - used;
		if (!space) {
			if (done)
				break;
			/* Blocked: tell the syscall layer to sleep and retry. */
			if (!p->readers)
				return -EPIPE;
			return -EAGAIN;
		}
		u32 chunk = n - done;
		if (chunk > space)
			chunk = space;
		for (u32 i = 0; i < chunk; i++) {
			p->buf[p->head] = (u8)buf[done + i];
			p->head = (p->head + 1) % PIPE_SIZE;
		}
		done += chunk;
	}
	task_wakeup(pipe_chan(p));
	return (ssize_t)done;
}

static off_t pipe_lseek(struct file *f, off_t off, int whence)
{
	(void)f;
	(void)off;
	(void)whence;
	return -ESPIPE;
}

static const struct file_ops pipe_ops = {
    .read = pipe_read,
    .write = pipe_write,
    .lseek = pipe_lseek,
};

void pipe_file_close(struct file *f)
{
	struct pipe *p = f->priv;
	if (!p)
		return;
	if (f->flags & O_WRONLY)
		p->writers--;
	else
		p->readers--;
	task_wakeup(pipe_chan(p));
	if (!p->readers && !p->writers) {
		kfree(p);
		f->priv = NULL;
	}
}

void *file_pipe_chan(struct file *f)
{
	if (!f || f->ops != &pipe_ops)
		return NULL;
	return f->priv;
}

int pipe_create(struct file **read_end, struct file **write_end)
{
	struct pipe *p = kzalloc(sizeof(*p));
	if (!p)
		return -ENOMEM;
	p->readers = 1;
	p->writers = 1;

	struct file *r = kzalloc(sizeof(*r));
	struct file *w = kzalloc(sizeof(*w));
	if (!r || !w) {
		kfree(p);
		kfree(r);
		kfree(w);
		return -ENOMEM;
	}
	r->ops = &pipe_ops;
	r->priv = p;
	r->flags = O_RDONLY;
	r->refcount = 1;
	w->ops = &pipe_ops;
	w->priv = p;
	w->flags = O_WRONLY;
	w->refcount = 1;
	*read_end = r;
	*write_end = w;
	return 0;
}

void pipe_wake_all(void)
{
}

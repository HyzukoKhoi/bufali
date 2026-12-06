/*
 * Bufali — procfs: kernel state as files.
 */
#include "console.h"
#include "dev.h"
#include "mm.h"
#include "string.h"
#include "task.h"
#include "vfs.h"

struct proc_entry {
	const char *name;
	mode_t mode;
	const char *(*show)(char *buf, size_t n);
	struct inode *inode;
	struct proc_entry *next;
};

static struct proc_entry *entries;
static struct inode_ops proc_file_ops;
static struct inode_ops proc_dir_ops;

/* ------------------------------------------------------------ contents */

static const char *show_version(char *buf, size_t n)
{
	ksnprintf(buf, n,
		  "Bufali %s (%s)\n"
		  "Built from scratch in C and assembly. Not Linux.\n",
		  BUFALI_VERSION, BUFALI_MACHINE);
	return buf;
}

static const char *show_uptime(char *buf, size_t n)
{
	u32 ms = timer_uptime_ms();
	ksnprintf(buf, n, "%u.%02u %u.%02u\n", ms / 1000, (ms / 10) % 100,
		  ms / 1000, (ms / 10) % 100);
	return buf;
}

static const char *show_meminfo(char *buf, size_t n)
{
	u32 total = pmm_total_count() * 4;
	u32 free = pmm_free_count() * 4;
	ksnprintf(buf, n,
		  "MemTotal:     %u kB\nMemFree:      %u kB\nHeapUsed:     %u kB\nHeapTotal:    %u kB\n",
		  total, free, heap_used() / 1024, heap_total() / 1024);
	return buf;
}

static const char *show_cpuinfo(char *buf, size_t n)
{
	ksnprintf(buf, n,
		  "vendor_id\t: Bufali\n"
		  "model name\t: i386 compatible\n"
		  "cpu MHz\t\t: 100.000\n"
		  "flags\t\t: pse paging tss ring3\n");
	return buf;
}

static const char *show_mounts(char *buf, size_t n)
{
	vfs_dump_mounts(buf, n);
	return buf;
}

static const char *show_pci(char *buf, size_t n)
{
	size_t used = 0;
	used += (size_t)ksnprintf(buf + used, n > used ? n - used : 0,
				  "Bus Device Function Vendor Device Class\n");
	for (int i = 0; i < pci_count() && used < n; i++) {
		const struct pci_device *d = pci_device_at(i);
		used += (size_t)ksnprintf(
		    buf + used, n > used ? n - used : 0,
		    "%02x  %02x     %x        %04x   %04x   %02x%02x\n", d->bus,
		    d->slot, d->func, d->vendor, d->device, d->class,
		    d->subclass);
	}
	(void)used;
	return buf;
}

static const char *show_kmsg(char *buf, size_t n)
{
	const char *log = klog_data();
	strncpy(buf, log, n - 1);
	buf[n - 1] = 0;
	return buf;
}

static const char *show_devices(char *buf, size_t n)
{
	ksnprintf(buf, n,
		  "Character devices:\n"
		  "  1 console\n  2 tty0\n  3 null\n  4 zero\n"
		  "Block devices:\n"
		  "  8 hda  %u sectors\n",
		  ata_disk_size());
	return buf;
}

static const char *show_tasks(char *buf, size_t n)
{
	task_dump(buf, n);
	return buf;
}

static const char *show_stat(char *buf, size_t n)
{
	ksnprintf(buf, n, "cpu %u %u %u 0 0 0 0\n",
		  (u32)(timer_ticks() & 0xFFFF), 0u, 0u);
	return buf;
}

/* --------------------------------------------------------------- files */

static ssize_t proc_read(struct inode *in, char *buf, size_t n, u32 pos,
			 struct file *f)
{
	(void)f;
	struct proc_entry *e = in->priv;
	if (!e)
		return -EINVAL;
	/* Regenerate on every read: procfs reports live kernel state. */
	char *tmp = kmalloc(4096);
	if (!tmp)
		return -ENOMEM;
	const char *s = e->show(tmp, 4096);
	u32 len = (u32)strlen(s);
	if (pos >= len) {
		kfree(tmp);
		return 0;
	}
	if (pos + n > len)
		n = len - pos;
	memcpy(buf, s + pos, n);
	kfree(tmp);
	return (ssize_t)n;
}

static struct inode *proc_lookup(struct inode *dir, const char *name)
{
	(void)dir;
	for (struct proc_entry *e = entries; e; e = e->next) {
		if (!strcmp(e->name, name)) {
			e->inode->refcount++;
			return e->inode;
		}
	}
	return NULL;
}

static int proc_readdir(struct inode *dir, u32 index, struct dirent *out,
			size_t outsz)
{
	(void)dir;
	u32 i = 0;
	for (struct proc_entry *e = entries; e; e = e->next, i++) {
		if (i != index)
			continue;
		u32 namelen = (u32)strlen(e->name);
		u32 reclen = (u32)(sizeof(struct dirent) + namelen + 1);
		if (reclen > outsz)
			return -EINVAL;
		out->d_ino = e->inode->ino;
		out->d_off = index + 1;
		out->d_reclen = (u16)reclen;
		out->d_type = DT_REG;
		memcpy(out->d_name, e->name, namelen + 1);
		return 1;
	}
	return 0;
}

static struct inode_ops proc_file_ops = {
    .read = proc_read,
};

static struct inode_ops proc_dir_ops = {
    .lookup = proc_lookup,
    .readdir = proc_readdir,
};

static void add_entry(struct inode *dir, const char *name,
		      const char *(*show)(char *, size_t))
{
	struct proc_entry *e = kzalloc(sizeof(*e));
	if (!e)
		return;
	e->name = name;
	e->mode = S_IFREG | 0444;
	e->show = show;
	struct inode *in = inode_alloc(dir->sb, &proc_file_ops, e->mode);
	if (!in) {
		kfree(e);
		return;
	}
	e->inode = in;
	in->priv = e;
	in->parent = dir;
	e->next = entries;
	entries = e;
}

int procfs_mount(const char *source, struct super_block *sb)
{
	(void)source;
	struct inode *root = inode_alloc(sb, &proc_dir_ops, S_IFDIR | 0555);
	if (!root)
		return -ENOMEM;
	root->parent = NULL;
	sb->root = root;
	entries = NULL;

	add_entry(root, "version", show_version);
	add_entry(root, "uptime", show_uptime);
	add_entry(root, "meminfo", show_meminfo);
	add_entry(root, "cpuinfo", show_cpuinfo);
	add_entry(root, "mounts", show_mounts);
	add_entry(root, "pci", show_pci);
	add_entry(root, "kmsg", show_kmsg);
	add_entry(root, "devices", show_devices);
	add_entry(root, "tasks", show_tasks);
	add_entry(root, "stat", show_stat);
	return 0;
}

struct fs_type procfs_type = {
    .name = "procfs",
    .mount = procfs_mount,
};

int procfs_init(void)
{
	/* procfs is mounted by the init process. */
	return 0;
}

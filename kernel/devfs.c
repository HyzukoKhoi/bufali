/*
 * Bufali — devfs: character devices and the raw ATA disk.
 */
#include "abi.h"
#include "console.h"
#include "dev.h"
#include "mm.h"
#include "string.h"
#include "vfs.h"

#define DEV_NAME_MAX 24

typedef ssize_t (*dev_read_fn)(struct file *f, char *buf, size_t n);
typedef ssize_t (*dev_write_fn)(struct file *f, const char *buf, size_t n);

struct dev_entry {
	const char *name;
	mode_t mode;
	dev_read_fn read;
	dev_write_fn write;
	u32 size;
	struct inode *inode;
	struct dev_entry *next;
};

static struct dev_entry *dev_list;
static struct inode_ops dev_ops;

static struct dev_entry *entry_of(struct inode *in)
{
	return in->priv;
}

static ssize_t devfs_read(struct inode *in, char *buf, size_t n, u32 pos,
			  struct file *f)
{
	(void)pos;
	struct dev_entry *e = entry_of(in);
	if (!e || !e->read)
		return -EINVAL;
	return e->read(f, buf, n);
}

static ssize_t devfs_write(struct inode *in, const char *buf, size_t n, u32 pos,
			   struct file *f)
{
	(void)pos;
	struct dev_entry *e = entry_of(in);
	if (!e || !e->write)
		return -EINVAL;
	return e->write(f, buf, n);
}

static struct inode *devfs_lookup(struct inode *dir, const char *name)
{
	(void)dir;
	for (struct dev_entry *e = dev_list; e; e = e->next) {
		if (!strcmp(e->name, name)) {
			e->inode->refcount++;
			return e->inode;
		}
	}
	return NULL;
}

static int devfs_readdir(struct inode *dir, u32 index, struct dirent *out,
			 size_t outsz)
{
	(void)dir;
	u32 i = 0;
	for (struct dev_entry *e = dev_list; e; e = e->next, i++) {
		if (i != index)
			continue;
		u32 namelen = (u32)strlen(e->name);
		u32 reclen = (u32)(sizeof(struct dirent) + namelen + 1);
		if (reclen > outsz)
			return -EINVAL;
		out->d_ino = e->inode->ino;
		out->d_off = index + 1;
		out->d_reclen = (u16)reclen;
		out->d_type = S_ISBLK(e->mode) ? DT_BLK : DT_CHR;
		memcpy(out->d_name, e->name, namelen + 1);
		return 1;
	}
	return 0;
}

/* ------------------------------------------------------------ handlers */

static ssize_t null_read(struct file *f, char *buf, size_t n)
{
	(void)f;
	(void)buf;
	(void)n;
	return 0;
}

static ssize_t null_write(struct file *f, const char *buf, size_t n)
{
	(void)f;
	(void)buf;
	return (ssize_t)n;
}

static ssize_t zero_read(struct file *f, char *buf, size_t n)
{
	(void)f;
	memset(buf, 0, n);
	return (ssize_t)n;
}

static ssize_t tty_dev_read(struct file *f, char *buf, size_t n)
{
	(void)f;
	return tty_read(buf, n);
}

static ssize_t tty_dev_write(struct file *f, const char *buf, size_t n)
{
	(void)f;
	return tty_write(buf, n);
}

static ssize_t hda_read(struct file *f, char *buf, size_t n)
{
	(void)f;
	if (!ata_disk_size())
		return -ENODEV;
	u32 sector = f->pos / 512;
	u32 offset = f->pos % 512;
	u8 bounce[512];
	u32 done = 0;
	while (done < n) {
		if (sector >= ata_disk_size())
			break;
		if (ata_read(sector, bounce, 1))
			return -EIO;
		u32 chunk = 512 - offset;
		if (chunk > n - done)
			chunk = n - done;
		memcpy(buf + done, bounce + offset, chunk);
		done += chunk;
		f->pos += chunk;
		offset += chunk;
		if (offset == 512) {
			offset = 0;
			sector++;
		}
	}
	return (ssize_t)done;
}

static ssize_t hda_write(struct file *f, const char *buf, size_t n)
{
	if (!ata_disk_size())
		return -ENODEV;
	u32 sector = f->pos / 512;
	u32 offset = f->pos % 512;
	u8 bounce[512];
	u32 done = 0;
	while (done < n) {
		if (sector >= ata_disk_size())
			break;
		if (offset == 0 && n - done >= 512) {
			u32 chunk = (n - done) / 512;
			if (chunk > 64)
				chunk = 64;
			if (ata_write(sector, buf + done, chunk))
				return -EIO;
			done += chunk * 512;
			sector += chunk;
			f->pos += chunk * 512;
			continue;
		}
		if (ata_read(sector, bounce, 1))
			return -EIO;
		u32 chunk = 512 - offset;
		if (chunk > n - done)
			chunk = n - done;
		memcpy(bounce + offset, buf + done, chunk);
		if (ata_write(sector, bounce, 1))
			return -EIO;
		done += chunk;
		f->pos += chunk;
		offset += chunk;
		if (offset == 512) {
			offset = 0;
			sector++;
		}
	}
	return (ssize_t)done;
}

/* ------------------------------------------------------------------ init */

static struct inode *add_dev(struct inode *dir, const char *name, mode_t mode,
			     dev_read_fn rd, dev_write_fn wr, u32 size)
{
	struct dev_entry *e = kzalloc(sizeof(*e));
	if (!e)
		return NULL;
	e->name = name;
	e->mode = mode;
	e->read = rd;
	e->write = wr;
	e->size = size;
	struct inode *in = inode_alloc(dir->sb, &dev_ops, mode);
	if (!in) {
		kfree(e);
		return NULL;
	}
	e->inode = in;
	in->priv = e;
	in->size = size;
	in->parent = dir;
	e->next = dev_list;
	dev_list = e;
	return in;
}

int devfs_mount(const char *source, struct super_block *sb)
{
	(void)source;
	struct inode *root = inode_alloc(sb, &dev_ops, S_IFDIR | 0755);
	if (!root)
		return -ENOMEM;
	root->parent = NULL;
	sb->root = root;

	add_dev(root, "tty0", S_IFCHR | 0666, tty_dev_read, tty_dev_write, 0);
	add_dev(root, "console", S_IFCHR | 0666, tty_dev_read, tty_dev_write, 0);
	add_dev(root, "tty", S_IFCHR | 0666, tty_dev_read, tty_dev_write, 0);
	add_dev(root, "null", S_IFCHR | 0666, null_read, null_write, 0);
	add_dev(root, "zero", S_IFCHR | 0666, zero_read, NULL, 0);
	add_dev(root, "hda", S_IFBLK | 0660, hda_read, hda_write,
		ata_disk_size() * 512);
	return 0;
}

static struct inode_ops dev_ops = {
    .read = devfs_read,
    .write = devfs_write,
    .lookup = devfs_lookup,
    .readdir = devfs_readdir,
};

struct fs_type devfs_type = {
    .name = "devfs",
    .mount = devfs_mount,
};

void *devfs_wait_chan(struct inode *in)
{
	if (!in)
		return NULL;
	struct dev_entry *e = in->priv;
	if (e && e->read == tty_dev_read)
		return tty_wait_chan();
	return NULL;
}

int devfs_init(void)
{
	return vfs_mount("/dev", &devfs_type, "dev");
}

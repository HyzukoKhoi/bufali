/*
 * Bufali — ramfs, the in-memory root filesystem.
 */
#include "abi.h"
#include "console.h"
#include "mm.h"
#include "string.h"
#include "vfs.h"

#define RAMFS_NAME_MAX 64

struct ramfs_node {
	char name[RAMFS_NAME_MAX];
	struct inode *inode;
	struct ramfs_node *child;
	struct ramfs_node *next;
	u8 *data;
	u32 capacity;
};

static struct inode_ops ramfs_file_ops;
static struct inode_ops ramfs_dir_ops;

static struct ramfs_node *node_of(struct inode *in)
{
	return in->priv;
}

static struct ramfs_node *node_find(struct inode *dir, const char *name)
{
	struct ramfs_node *n = node_of(dir)->child;
	while (n) {
		if (!strcmp(n->name, name))
			return n;
		n = n->next;
	}
	return NULL;
}

static struct inode *ramfs_lookup(struct inode *dir, const char *name)
{
	struct ramfs_node *n = node_find(dir, name);
	if (!n)
		return NULL;
	n->inode->refcount++;
	return n->inode;
}

static int ramfs_create_common(struct inode *dir, const char *name, mode_t mode,
			       struct inode **out)
{
	if (strlen(name) >= RAMFS_NAME_MAX)
		return -EINVAL;
	if (node_find(dir, name))
		return -EEXIST;
	struct ramfs_node *dn = node_of(dir);
	struct ramfs_node *n = kzalloc(sizeof(*n));
	if (!n)
		return -ENOMEM;
	strcpy(n->name, name);
	struct inode *in = inode_alloc(dir->sb, S_ISDIR(mode) ? &ramfs_dir_ops
							    : &ramfs_file_ops,
				       mode);
	if (!in) {
		kfree(n);
		return -ENOMEM;
	}
	in->parent = dir;
	in->priv = n;
	n->inode = in;
	/* append so readdir is stable */
	struct ramfs_node **pp = &dn->child;
	while (*pp)
		pp = &(*pp)->next;
	*pp = n;
	/* The directory entry owns one reference on the inode: the node
	 * stays alive (and its data intact) until it is unlinked. */
	in->refcount++;
	if (out)
		*out = in;
	return 0;
}

static int ramfs_create(struct inode *dir, const char *name, mode_t mode,
			struct inode **out)
{
	return ramfs_create_common(dir, name, S_IFREG | (mode & 07777), out);
}

static int ramfs_mkdir(struct inode *dir, const char *name, mode_t mode)
{
	return ramfs_create_common(dir, name, S_IFDIR | (mode & 07777), NULL);
}

static int ramfs_unlink(struct inode *dir, const char *name)
{
	struct ramfs_node *dn = node_of(dir);
	struct ramfs_node **pp = &dn->child;
	while (*pp) {
		struct ramfs_node *n = *pp;
		if (!strcmp(n->name, name)) {
			if (S_ISDIR(n->inode->mode) && n->child)
				return -ENOTEMPTY;
			*pp = n->next;
			n->inode->parent = NULL;
			/* inode_put() runs ramfs_destroy(), which frees the
			 * node and its data once the last reference is gone. */
			inode_put(n->inode);
			return 0;
		}
		pp = &n->next;
	}
	return -ENOENT;
}

static ssize_t ramfs_read(struct inode *in, char *buf, size_t n, u32 pos,
			  struct file *f)
{
	(void)f;
	struct ramfs_node *node = node_of(in);
	if (pos >= in->size)
		return 0;
	if (pos + n > in->size)
		n = in->size - pos;
	memcpy(buf, node->data + pos, n);
	return (ssize_t)n;
}

static int ramfs_grow(struct ramfs_node *node, u32 needed)
{
	if (needed <= node->capacity)
		return 0;
	u32 cap = node->capacity ? node->capacity : 64;
	while (cap < needed)
		cap *= 2;
	u8 *d = krealloc(node->data, cap);
	if (!d)
		return -ENOMEM;
	node->data = d;
	node->capacity = cap;
	return 0;
}

static ssize_t ramfs_write(struct inode *in, const char *buf, size_t n, u32 pos,
			   struct file *f)
{
	(void)f;
	struct ramfs_node *node = node_of(in);
	if (!S_ISREG(in->mode))
		return -EINVAL;
	if (ramfs_grow(node, pos + n))
		return -ENOSPC;
	if (pos > in->size)
		memset(node->data + in->size, 0, pos - in->size);
	memcpy(node->data + pos, buf, n);
	if (pos + n > in->size)
		in->size = pos + n;
	return (ssize_t)n;
}

static int ramfs_readdir(struct inode *dir, u32 index, struct dirent *out,
			 size_t outsz)
{
	struct ramfs_node *n = node_of(dir)->child;
	u32 i = 0;
	while (n && i < index) {
		n = n->next;
		i++;
	}
	if (!n)
		return 0;
	u32 namelen = (u32)strlen(n->name);
	u32 reclen = (u32)(sizeof(struct dirent) + namelen + 1);
	if (reclen > outsz)
		return -EINVAL;
	out->d_ino = n->inode->ino;
	out->d_off = index + 1;
	out->d_reclen = (u16)reclen;
	if (S_ISDIR(n->inode->mode))
		out->d_type = DT_DIR;
	else if (S_ISCHR(n->inode->mode))
		out->d_type = DT_CHR;
	else if (S_ISBLK(n->inode->mode))
		out->d_type = DT_BLK;
	else
		out->d_type = DT_REG;
	memcpy(out->d_name, n->name, namelen + 1);
	return 1;
}

static int ramfs_truncate(struct inode *in, u32 size)
{
	struct ramfs_node *node = node_of(in);
	if (ramfs_grow(node, size))
		return -ENOSPC;
	if (size < in->size)
		memset(node->data + size, 0, in->size - size);
	in->size = size;
	return 0;
}

static void ramfs_destroy(struct inode *in)
{
	struct ramfs_node *n = node_of(in);
	if (n) {
		if (n->data)
			kfree(n->data);
		kfree(n);
	}
}

static struct inode_ops ramfs_file_ops = {
    .read = ramfs_read,
    .write = ramfs_write,
    .lookup = NULL,
    .create = NULL,
    .readdir = NULL,
    .truncate = ramfs_truncate,
    .destroy = ramfs_destroy,
};

static struct inode_ops ramfs_dir_ops = {
    .read = NULL,
    .write = NULL,
    .lookup = ramfs_lookup,
    .create = ramfs_create,
    .mkdir = ramfs_mkdir,
    .unlink = ramfs_unlink,
    .readdir = ramfs_readdir,
    .destroy = ramfs_destroy,
};

int ramfs_mount(const char *source, struct super_block *sb)
{
	(void)source;
	struct inode *root = inode_alloc(sb, &ramfs_dir_ops,
					 S_IFDIR | 0755);
	if (!root)
		return -ENOMEM;
	struct ramfs_node *n = kzalloc(sizeof(*n));
	if (!n) {
		inode_put(root);
		return -ENOMEM;
	}
	strcpy(n->name, "/");
	n->inode = root;
	root->priv = n;
	root->parent = NULL;
	sb->root = root;
	return 0;
}

int ramfs_init(void)
{
	struct super_block *sb = kzalloc(sizeof(*sb));
	if (!sb)
		return -ENOMEM;
	sb->type = &ramfs_type;
	int rc = ramfs_mount(NULL, sb);
	if (rc)
		return rc;
	vfs_set_root(sb->root);
	sb->next = mount_list;
	mount_list = sb;
	return 0;
}

struct fs_type ramfs_type = {
    .name = "ramfs",
    .mount = ramfs_mount,
};

/* Helpers for the initramfs unpacker. */
struct inode *ramfs_create_file(struct inode *dir, const char *name, mode_t mode,
				const void *data, u32 len)
{
	struct inode *in;
	if (ramfs_create_common(dir, name, S_IFREG | (mode & 07777), &in))
		return NULL;
	if (len) {
		struct file f;
		memset(&f, 0, sizeof(f));
		f.inode = in;
		if (ramfs_write(in, data, len, 0, &f)) {
			return NULL;
		}
	}
	return in;
}

struct inode *ramfs_create_dir(struct inode *dir, const char *name, mode_t mode)
{
	struct inode *in = NULL;
	if (ramfs_create_common(dir, name, S_IFDIR | (mode & 07777), &in))
		return NULL;
	return in;
}

/*
 * Bufali — virtual filesystem core.
 *
 * A small inode/superblock/filesystem-switch layer in the Unix tradition:
 * mountable filesystems, path resolution with "." and "..", per-process
 * working directories, file descriptors and permission checks.
 */
#include "console.h"
#include "mm.h"
#include "string.h"
#include "task.h"
#include "vfs.h"

struct super_block *mount_list;
static struct inode *root_inode;
static u32 ino_counter = 1;

static struct inode *follow_mount(struct inode *in)
{
	int depth = 0;
	while (in && in->mounted && depth++ < 16)
		in = in->mounted;
	return in;
}

void vfs_init(void)
{
	mount_list = NULL;
	root_inode = NULL;
	ino_counter = 1;
}

struct inode *vfs_root(void)
{
	return root_inode;
}

void vfs_set_root(struct inode *in)
{
	root_inode = in;
}

struct inode *inode_alloc(struct super_block *sb, struct inode_ops *ops,
			  mode_t mode)
{
	struct inode *in = kzalloc(sizeof(*in));
	if (!in)
		return NULL;
	in->ino = ino_counter++;
	in->mode = mode;
	in->uid = 0;
	in->gid = 0;
	in->ops = ops;
	in->sb = sb;
	in->refcount = 1;
	in->nlink = 1;
	return in;
}

void inode_put(struct inode *in)
{
	if (!in)
		return;
	if (--in->refcount)
		return;
	if (in->ops && in->ops->destroy)
		in->ops->destroy(in);
	kfree(in);
}

/* ------------------------------------------------------------------ paths */

struct inode *vfs_lookup(const char *path, struct inode *cwd)
{
	if (!path)
		return NULL;
	struct inode *cur = path[0] == '/' ? root_inode
					  : (cwd ? cwd : root_inode);
	cur = follow_mount(cur);
	cur->refcount++; /* the caller owns the reference we return */
	int owned = 1;

	const char *p = path;
	char name[64];
	while (*p) {
		while (*p == '/')
			p++;
		if (!*p)
			break;
		u32 n = 0;
		while (p[n] && p[n] != '/') {
			if (n >= sizeof(name) - 1) {
				inode_put(cur);
				return NULL;
			}
			name[n] = p[n];
			n++;
		}
		name[n] = 0;
		p += n;

		if (!strcmp(name, "."))
			continue;
		if (!strcmp(name, "..")) {
			if (cur->parent) {
				struct inode *up = follow_mount(cur->parent);
				up->refcount++;
				inode_put(cur);
				cur = up;
			}
			continue;
		}
		if (!S_ISDIR(cur->mode) || !cur->ops || !cur->ops->lookup) {
			inode_put(cur);
			return NULL;
		}
		struct inode *next = cur->ops->lookup(cur, name);
		if (!next) {
			inode_put(cur);
			return NULL;
		}
		struct inode *m = follow_mount(next);
		if (m != next) {
			/* Transfer our reference to the mounted root. */
			m->refcount++;
			inode_put(next);
			next = m;
		}
		inode_put(cur);
		cur = next;
	}
	(void)owned;
	return cur;
}

int vfs_resolve_parent(const char *path, struct inode *cwd,
		       struct inode **parent_out, char *name, size_t namesz)
{
	if (!path || !*path)
		return -ENOENT;

	size_t len = strlen(path);
	while (len > 1 && path[len - 1] == '/')
		len--;

	/* Split at the last slash. */
	size_t sep = len;
	while (sep > 0 && path[sep - 1] != '/')
		sep--;

	u32 nlen = (u32)(len - sep);
	if (!nlen || nlen >= namesz)
		return -ENAMETOOLONG;
	memcpy(name, path + sep, nlen);
	name[nlen] = 0;
	if (!strcmp(name, ".") || !strcmp(name, ".."))
		return -EINVAL;

	struct inode *dir;
	if (sep == 0)
		dir = (path[0] == '/') ? root_inode : (cwd ? cwd : root_inode);
	else {
		char dirbuf[256];
		if (sep >= sizeof(dirbuf))
			return -ENAMETOOLONG;
		memcpy(dirbuf, path, sep);
		dirbuf[sep] = 0;
		dir = vfs_lookup(dirbuf, cwd);
	}
	dir = follow_mount(dir);
	if (!dir)
		return -ENOENT;
	if (!S_ISDIR(dir->mode))
		return -ENOTDIR;
	if (!dir->ops || !dir->ops->create)
		return -EPERM;
	*parent_out = dir;
	return 0;
}

/* --------------------------------------------------------------- mount */

int vfs_mount(const char *path, struct fs_type *type, const char *source)
{
	struct inode *mp = vfs_lookup(path, NULL);
	if (!mp)
		return -ENOENT;
	if (!S_ISDIR(mp->mode))
		return -ENOTDIR;
	if (mp->mounted)
		return -EEXIST;

	struct super_block *sb = kzalloc(sizeof(*sb));
	if (!sb)
		return -ENOMEM;
	sb->type = type;
	int rc = type->mount(source, sb);
	if (rc) {
		kfree(sb);
		return rc;
	}
	if (!sb->root) {
		kfree(sb);
		return -EIO;
	}
	sb->root->parent = mp;
	strncpy(sb->target, path, sizeof(sb->target) - 1);
	mp->mounted = sb->root;
	sb->next = mount_list;
	mount_list = sb;
	return 0;
}

int vfs_umount(const char *path)
{
	struct inode *mp = vfs_lookup(path, NULL);
	if (!mp)
		return -ENOENT;
	if (!mp->mounted)
		return -EINVAL;
	struct inode *root = mp->mounted;
	for (struct super_block **pp = &mount_list; *pp; pp = &(*pp)->next) {
		if ((*pp)->root == root) {
			*pp = (*pp)->next;
			break;
		}
	}
	mp->mounted = NULL;
	inode_put(root);
	return 0;
}

void vfs_dump_mounts(char *buf, size_t n)
{
	char line[160];
	size_t used = 0;
	for (struct super_block *sb = mount_list; sb && used < n; sb = sb->next) {
		struct inode *mp = sb->root->parent;
		ksnprintf(line, sizeof(line), "%s on %s type %s\n",
			  "bufali", sb->target[0] ? sb->target : "/",
			  sb->type ? sb->type->name : "?");
		(void)mp;
		size_t l = strlen(line);
		if (used + l >= n)
			break;
		memcpy(buf + used, line, l);
		used += l;
	}
	if (n)
		buf[used < n ? used : n - 1] = 0;
}

/* --------------------------------------------------------------- files */

static ssize_t inode_file_read(struct file *f, char *buf, size_t n)
{
	if (!f->inode->ops || !f->inode->ops->read)
		return -EINVAL;
	if (!vfs_permission(f->inode, 4))
		return -EACCES;
	ssize_t r = f->inode->ops->read(f->inode, buf, n, f->pos, f);
	if (r > 0)
		f->pos += (u32)r;
	return r;
}

static ssize_t inode_file_write(struct file *f, const char *buf, size_t n)
{
	if (!f->inode->ops || !f->inode->ops->write)
		return -EINVAL;
	if (!vfs_permission(f->inode, 2))
		return -EACCES;
	if (f->flags & O_APPEND)
		f->pos = f->inode->size;
	ssize_t r = f->inode->ops->write(f->inode, buf, n, f->pos, f);
	if (r > 0)
		f->pos += (u32)r;
	return r;
}

static off_t inode_file_lseek(struct file *f, off_t off, int whence)
{
	u32 base;
	switch (whence) {
	case SEEK_SET:
		base = 0;
		break;
	case SEEK_CUR:
		base = f->pos;
		break;
	case SEEK_END:
		base = f->inode->size;
		break;
	default:
		return -EINVAL;
	}
	if (off < 0 && (u32)(-off) > base)
		return -EINVAL;
	f->pos = base + off;
	return f->pos;
}

static int inode_file_readdir(struct file *f, struct dirent *out, size_t outsz)
{
	if (!f->inode->ops || !f->inode->ops->readdir)
		return -ENOTDIR;
	int r = f->inode->ops->readdir(f->inode, f->pos, out, outsz);
	if (r > 0)
		f->pos++;
	return r;
}

static const struct file_ops inode_file_ops = {
    .read = inode_file_read,
    .write = inode_file_write,
    .lseek = inode_file_lseek,
    .readdir = inode_file_readdir,
};

struct file *file_alloc(struct inode *in, int flags)
{
	struct file *f = kzalloc(sizeof(*f));
	if (!f)
		return NULL;
	f->inode = in;
	f->ops = &inode_file_ops;
	f->flags = flags;
	f->refcount = 1;
	if (in)
		in->refcount++;
	return f;
}

struct file *file_get(struct file *f)
{
	if (f)
		f->refcount++;
	return f;
}

void file_put(struct file *f)
{
	if (!f)
		return;
	if (--f->refcount) {
		return;
	}
	if (f->inode)
		inode_put(f->inode);
	if (f->ops && f->ops != &inode_file_ops && f->priv) {
		extern void pipe_file_close(struct file *f);
		pipe_file_close(f);
	}
	kfree(f);
}

ssize_t vfs_read(struct file *f, char *buf, size_t n)
{
	if (!f->ops || !f->ops->read)
		return -EINVAL;
	return f->ops->read(f, buf, n);
}

ssize_t vfs_write(struct file *f, const char *buf, size_t n)
{
	if (!f->ops || !f->ops->write)
		return -EINVAL;
	return f->ops->write(f, buf, n);
}

off_t vfs_lseek(struct file *f, off_t off, int whence)
{
	if (!f->ops || !f->ops->lseek)
		return -ESPIPE;
	return f->ops->lseek(f, off, whence);
}

int vfs_stat(struct inode *in, struct stat *st)
{
	memset(st, 0, sizeof(*st));
	st->st_ino = in->ino;
	st->st_mode = (u16)in->mode;
	st->st_nlink = (u16)in->nlink;
	st->st_uid = in->uid;
	st->st_gid = in->gid;
	st->st_size = in->size;
	st->st_blksize = 4096;
	st->st_blocks = (in->size + 511) / 512;
	return 0;
}

int vfs_permission(struct inode *in, int want)
{
	if (!in)
		return 0;
	if (current && current->uid == 0)
		return 1;
	mode_t bits;
	if (current && current->uid == in->uid)
		bits = (in->mode >> 6) & 7;
	else if (current && current->gid == in->gid)
		bits = (in->mode >> 3) & 7;
	else
		bits = in->mode & 7;
	return (bits & want) == (mode_t)want;
}

/* -------------------------------------------------------------- helpers */

const char *vfs_basename(const char *path)
{
	const char *base = path;
	for (const char *p = path; *p; p++)
		if (*p == '/')
			base = p + 1;
	return base;
}

char *vfs_join_path(const char *dir, const char *name, char *out, size_t outsz)
{
	if (!dir || !*dir)
		dir = "/";
	size_t dl = strlen(dir);
	if (dl + strlen(name) + 2 > outsz)
		return NULL;
	strcpy(out, dir);
	if (dl && out[dl - 1] != '/') {
		out[dl++] = '/';
		out[dl] = 0;
	}
	strcat(out, name);
	return out;
}

int vfs_mkdir_p(const char *path, mode_t mode)
{
	char tmp[256];
	if (strlen(path) >= sizeof(tmp))
		return -EINVAL;
	strcpy(tmp, path);
	for (char *p = tmp + 1; *p; p++) {
		if (*p != '/')
			continue;
		*p = 0;
		if (!vfs_lookup(tmp, NULL)) {
			struct inode *parent;
			char name[64];
			int rc = vfs_resolve_parent(tmp, NULL, &parent, name,
						    sizeof(name));
			if (rc)
				return rc;
			rc = parent->ops->mkdir(parent, name, 0755);
			(void)mode;
			if (rc && rc != -EEXIST) {
				*p = '/';
				return rc;
			}
		}
		*p = '/';
	}
	struct inode *parent;
	char name[64];
	int rc = vfs_resolve_parent(tmp, NULL, &parent, name, sizeof(name));
	if (rc)
		return rc;
	if (vfs_lookup(tmp, NULL))
		return 0;
	(void)mode;
	return parent->ops->mkdir(parent, name, 0755);
}

int vfs_inode_name(struct inode *in, char *out, size_t n)
{
	if (!in || !in->parent)
		return -ENOENT;
	struct inode *p = in->parent;
	if (!p->ops || !p->ops->readdir)
		return -ENOENT;
	char tmp[160];
	for (u32 i = 0;; i++) {
		struct dirent *d = (struct dirent *)tmp;
		int r = p->ops->readdir(p, i, d, sizeof(tmp));
		if (r <= 0)
			return -ENOENT;
		if (d->d_ino == in->ino) {
			strncpy(out, d->d_name, n - 1);
			out[n - 1] = 0;
			return 0;
		}
	}
}

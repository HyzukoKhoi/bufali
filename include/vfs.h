#ifndef BUFALI_VFS_H
#define BUFALI_VFS_H

#include "abi.h"
#include "types.h"

struct inode;
struct super_block;
struct file;

struct inode_ops {
	ssize_t (*read)(struct inode *in, char *buf, size_t n, u32 pos, struct file *f);
	ssize_t (*write)(struct inode *in, const char *buf, size_t n, u32 pos, struct file *f);
	struct inode *(*lookup)(struct inode *dir, const char *name);
	int (*create)(struct inode *dir, const char *name, mode_t mode, struct inode **out);
	int (*mkdir)(struct inode *dir, const char *name, mode_t mode);
	int (*unlink)(struct inode *dir, const char *name);
	int (*readdir)(struct inode *dir, u32 index, struct dirent *out, size_t outsz);
	int (*truncate)(struct inode *in, u32 size);
	void (*destroy)(struct inode *in);
};

struct inode {
	u32 ino;
	mode_t mode;
	uid_t uid;
	gid_t gid;
	u32 size;
	u32 nlink;
	struct inode_ops *ops;
	struct super_block *sb;
	struct inode *parent;
	struct inode *mounted; /* root of a filesystem mounted here */
	void *priv;
	u32 refcount;
};

struct file_ops {
	ssize_t (*read)(struct file *f, char *buf, size_t n);
	ssize_t (*write)(struct file *f, const char *buf, size_t n);
	off_t (*lseek)(struct file *f, off_t off, int whence);
	int (*readdir)(struct file *f, struct dirent *out, size_t outsz);
};

struct file {
	struct inode *inode;
	const struct file_ops *ops;
	void *priv;
	u32 pos;
	int flags;
	u32 refcount;
};

struct fs_type {
	const char *name;
	int (*mount)(const char *source, struct super_block *sb);
};

struct super_block {
	struct fs_type *type;
	struct inode *root;
	void *data;
	char target[128];
	struct super_block *next;
};

extern struct super_block *mount_list;

void vfs_init(void);
struct inode *vfs_root(void);
void vfs_set_root(struct inode *in);
int vfs_inode_name(struct inode *in, char *out, size_t n);
struct inode *inode_alloc(struct super_block *sb, struct inode_ops *ops, mode_t mode);
void inode_put(struct inode *in);

/* Path resolution.  `cwd` may be NULL (uses /). */
struct inode *vfs_lookup(const char *path, struct inode *cwd);
int vfs_resolve_parent(const char *path, struct inode *cwd,
		       struct inode **parent, char *name, size_t namesz);
int vfs_mount(const char *path, struct fs_type *type, const char *source);
int vfs_umount(const char *path);

/* Files. */
struct file *file_alloc(struct inode *in, int flags);
struct file *file_get(struct file *f);
void file_put(struct file *f);
ssize_t vfs_read(struct file *f, char *buf, size_t n);
ssize_t vfs_write(struct file *f, const char *buf, size_t n);
off_t vfs_lseek(struct file *f, off_t off, int whence);
int vfs_permission(struct inode *in, int want);
int vfs_stat(struct inode *in, struct stat *st);

/* Helpers for filesystems. */
char *vfs_join_path(const char *dir, const char *name, char *out, size_t outsz);
const char *vfs_basename(const char *path);
int vfs_mkdir_p(const char *path, mode_t mode);
void vfs_dump_mounts(char *buf, size_t n);
struct inode *vfs_cwd_of(struct task *t);

/* Root filesystem bootstrap (ramfs). */
int ramfs_init(void);
extern struct fs_type ramfs_type;

/* Device filesystem. */
int devfs_init(void);
extern struct fs_type devfs_type;

/* Process filesystem. */
int procfs_init(void);
extern struct fs_type procfs_type;

/* On-disk filesystem (BufaliFS), normally mounted at /disk. */
extern struct fs_type bufs_type;

/* Pipes. */
int pipe_create(struct file **read_end, struct file **write_end);
void *file_pipe_chan(struct file *f);
void *devfs_wait_chan(struct inode *in);

/* ramfs helpers used by the initramfs unpacker */
struct inode *ramfs_create_file(struct inode *dir, const char *name, mode_t mode, const void *data, u32 len);
struct inode *ramfs_create_dir(struct inode *dir, const char *name, mode_t mode);
void pipe_wake_all(void);

#endif

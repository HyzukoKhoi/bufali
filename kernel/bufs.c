/*
 * Bufali — BufaliFS, the on-disk filesystem.
 *
 * A small, deliberately simple filesystem that lives on a contiguous region
 * of the ATA disk starting at LBA 1024.  Everything is written through to
 * disk immediately, so the contents survive a reboot (and a power cut).
 *
 * Layout (4 KiB blocks, block 0 is the first sector of the region):
 *
 *   block 0                 superblock
 *   block 1                 block bitmap (one bit per block)
 *   block 2                 inode bitmap (bit i = inode i+1)
 *   blocks 3..18            inode table (512 inodes of 128 bytes)
 *   blocks 19..             data blocks (file data and directory entries)
 *
 * Inodes have 12 direct block pointers plus one single-indirect block, so a
 * file can grow to 1036 blocks (about 4 MiB).  Directory entries are fixed
 * 64-byte slots, which keeps scanning and unlinking trivial.
 */
#include "abi.h"
#include "console.h"
#include "dev.h"
#include "mm.h"
#include "string.h"
#include "vfs.h"

#define BUFS_BASE_LBA 1024
#define BUFS_BLOCK_SIZE 4096
#define BUFS_SECTORS_PER_BLOCK (BUFS_BLOCK_SIZE / 512)

#define BUFS_INODE_SIZE 128
#define BUFS_INODES_PER_BLOCK (BUFS_BLOCK_SIZE / BUFS_INODE_SIZE)
#define BUFS_DIRECT 12
#define BUFS_PTRS_PER_BLOCK (BUFS_BLOCK_SIZE / 4)
#define BUFS_MAX_FILE_BLOCKS (BUFS_DIRECT + BUFS_PTRS_PER_BLOCK)

#define BUFS_NAME_MAX 57
#define BUFS_DIRENT_SIZE 64

#define BUFS_VERSION 1

struct bufs_disk_super {
	char magic[8];
	u32 version;
	u32 block_size;
	u32 block_count;
	u32 inode_count;
	u32 root_ino;
	u32 bmap_block;
	u32 imap_block;
	u32 itable_block;
	u32 itable_blocks;
	u32 reserved[8];
} __attribute__((packed));

struct bufs_disk_inode {
	u16 mode;
	u16 nlink;
	u32 size;
	u32 direct[BUFS_DIRECT];
	u32 indirect;
	u32 mtime;
	u32 uid;
	u32 gid;
	u32 reserved[14];
} __attribute__((packed));

struct bufs_dirent {
	u32 ino;
	u8 type;
	u8 namelen;
	char name[BUFS_NAME_MAX + 1];
	u8 pad[BUFS_DIRENT_SIZE - 6 - (BUFS_NAME_MAX + 1)];
} __attribute__((packed));

_Static_assert(sizeof(struct bufs_disk_inode) == BUFS_INODE_SIZE,
	       "inode must stay 128 bytes");
_Static_assert(sizeof(struct bufs_dirent) == BUFS_DIRENT_SIZE,
	       "directory entry must stay 64 bytes");

struct bufs_sb {
	u32 block_count;
	u32 inode_count;
	u32 root_ino;
	u32 bmap_block;
	u32 imap_block;
	u32 itable_block;
	u32 itable_blocks;
	u32 data_start;
};

static struct inode_ops bufs_file_ops;
static struct inode_ops bufs_dir_ops;

static struct bufs_sb *fs_of(struct inode *in)
{
	return in->sb->data;
}

/* ------------------------------------------------------------- raw I/O */

static int blk_read(struct bufs_sb *fs, u32 blk, void *buf)
{
	if (blk >= fs->block_count)
		return -EIO;
	return ata_read(BUFS_BASE_LBA + blk * BUFS_SECTORS_PER_BLOCK, buf,
			BUFS_SECTORS_PER_BLOCK);
}

static int blk_write(struct bufs_sb *fs, u32 blk, const void *buf)
{
	if (blk >= fs->block_count)
		return -EIO;
	return ata_write(BUFS_BASE_LBA + blk * BUFS_SECTORS_PER_BLOCK, buf,
			 BUFS_SECTORS_PER_BLOCK);
}

static void *block_alloc(void)
{
	return kzalloc(BUFS_BLOCK_SIZE);
}

/* ------------------------------------------------------------- bitmaps */

static int bitmap_alloc(struct bufs_sb *fs, u32 bitmap_block, u32 limit,
			u32 *out)
{
	void *buf = block_alloc();
	if (!buf)
		return -ENOMEM;
	if (blk_read(fs, bitmap_block, buf)) {
		kfree(buf);
		return -EIO;
	}
	u8 *bits = buf;
	int rc = -ENOSPC;
	for (u32 i = 0; i < limit; i++) {
		if (bits[i >> 3] & (u8)(1u << (i & 7)))
			continue;
		bits[i >> 3] |= (u8)(1u << (i & 7));
		if (blk_write(fs, bitmap_block, buf)) {
			rc = -EIO;
			break;
		}
		*out = i;
		rc = 0;
		break;
	}
	kfree(buf);
	return rc;
}

static int bitmap_free(struct bufs_sb *fs, u32 bitmap_block, u32 bit)
{
	void *buf = block_alloc();
	if (!buf)
		return -ENOMEM;
	if (blk_read(fs, bitmap_block, buf)) {
		kfree(buf);
		return -EIO;
	}
	u8 *bits = buf;
	bits[bit >> 3] &= (u8)~(1u << (bit & 7));
	int rc = blk_write(fs, bitmap_block, buf);
	kfree(buf);
	return rc ? -EIO : 0;
}

/* -------------------------------------------------------------- inodes */

static int inode_load(struct bufs_sb *fs, u32 ino, struct bufs_disk_inode *di)
{
	if (!ino || ino > fs->inode_count)
		return -EINVAL;
	u32 blk = fs->itable_block + (ino - 1) / BUFS_INODES_PER_BLOCK;
	u32 off = ((ino - 1) % BUFS_INODES_PER_BLOCK) * BUFS_INODE_SIZE;
	void *buf = block_alloc();
	if (!buf)
		return -ENOMEM;
	if (blk_read(fs, blk, buf)) {
		kfree(buf);
		return -EIO;
	}
	memcpy(di, (u8 *)buf + off, sizeof(*di));
	kfree(buf);
	return 0;
}

static int inode_store(struct bufs_sb *fs, u32 ino,
		       const struct bufs_disk_inode *di)
{
	if (!ino || ino > fs->inode_count)
		return -EINVAL;
	u32 blk = fs->itable_block + (ino - 1) / BUFS_INODES_PER_BLOCK;
	u32 off = ((ino - 1) % BUFS_INODES_PER_BLOCK) * BUFS_INODE_SIZE;
	void *buf = block_alloc();
	if (!buf)
		return -ENOMEM;
	if (blk_read(fs, blk, buf)) {
		kfree(buf);
		return -EIO;
	}
	memcpy((u8 *)buf + off, di, sizeof(*di));
	int rc = blk_write(fs, blk, buf);
	kfree(buf);
	return rc ? -EIO : 0;
}

/* ------------------------------------------------------- block mapping */

static u32 bmap_get(struct bufs_sb *fs, struct bufs_disk_inode *di, u32 idx)
{
	if (idx >= BUFS_MAX_FILE_BLOCKS)
		return 0;
	if (idx < BUFS_DIRECT)
		return di->direct[idx];
	if (!di->indirect)
		return 0;
	u32 *entries = block_alloc();
	if (!entries)
		return 0;
	u32 blk = 0;
	u32 slot = idx - BUFS_DIRECT;
	if (!blk_read(fs, di->indirect, entries))
		blk = entries[slot];
	kfree(entries);
	return blk;
}

static int bmap_set(struct bufs_sb *fs, struct bufs_disk_inode *di, u32 idx,
		    u32 blk)
{
	if (idx >= BUFS_MAX_FILE_BLOCKS)
		return -ENOSPC;
	if (idx < BUFS_DIRECT) {
		di->direct[idx] = blk;
		return 0;
	}
	u32 slot = idx - BUFS_DIRECT;
	if (!di->indirect) {
		u32 nb;
		int rc = bitmap_alloc(fs, fs->bmap_block, fs->block_count, &nb);
		if (rc)
			return rc;
		void *zero = block_alloc();
		if (!zero) {
			bitmap_free(fs, fs->bmap_block, nb);
			return -ENOMEM;
		}
		rc = blk_write(fs, nb, zero);
		kfree(zero);
		if (rc) {
			bitmap_free(fs, fs->bmap_block, nb);
			return -EIO;
		}
		di->indirect = nb;
	}
	u32 *entries = block_alloc();
	if (!entries)
		return -ENOMEM;
	if (blk_read(fs, di->indirect, entries)) {
		kfree(entries);
		return -EIO;
	}
	entries[slot] = blk;
	int rc = blk_write(fs, di->indirect, entries);
	kfree(entries);
	return rc ? -EIO : 0;
}

static void bmap_clear(struct bufs_sb *fs, struct bufs_disk_inode *di, u32 idx)
{
	if (idx < BUFS_DIRECT) {
		di->direct[idx] = 0;
		return;
	}
	u32 slot = idx - BUFS_DIRECT;
	if (!di->indirect || slot >= BUFS_PTRS_PER_BLOCK)
		return;
	u32 *entries = block_alloc();
	if (!entries)
		return;
	if (!blk_read(fs, di->indirect, entries)) {
		entries[slot] = 0;
		blk_write(fs, di->indirect, entries);
	}
	kfree(entries);
}

/* Return the block holding `idx`, allocating and zeroing it when needed. */
static int block_for(struct bufs_sb *fs, struct bufs_disk_inode *di, u32 idx,
		     u32 *out)
{
	u32 blk = bmap_get(fs, di, idx);
	if (blk) {
		*out = blk;
		return 0;
	}
	u32 nb;
	int rc = bitmap_alloc(fs, fs->bmap_block, fs->block_count, &nb);
	if (rc)
		return rc;
	void *zero = block_alloc();
	if (!zero) {
		bitmap_free(fs, fs->bmap_block, nb);
		return -ENOMEM;
	}
	rc = blk_write(fs, nb, zero);
	kfree(zero);
	if (rc) {
		bitmap_free(fs, fs->bmap_block, nb);
		return -EIO;
	}
	rc = bmap_set(fs, di, idx, nb);
	if (rc) {
		bitmap_free(fs, fs->bmap_block, nb);
		return rc;
	}
	*out = nb;
	return 0;
}

static u32 file_blocks(struct bufs_disk_inode *di)
{
	return (di->size + BUFS_BLOCK_SIZE - 1) / BUFS_BLOCK_SIZE;
}

static void free_all_blocks(struct bufs_sb *fs, struct bufs_disk_inode *di)
{
	u32 n = file_blocks(di);
	for (u32 i = 0; i < n; i++) {
		u32 blk = bmap_get(fs, di, i);
		if (blk)
			bitmap_free(fs, fs->bmap_block, blk);
		bmap_clear(fs, di, i);
	}
	if (di->indirect) {
		bitmap_free(fs, fs->bmap_block, di->indirect);
		di->indirect = 0;
	}
	di->size = 0;
}

/* ---------------------------------------------------------- directories */

static void dir_zero_entry(struct bufs_sb *fs, struct bufs_disk_inode *di,
			   u32 off)
{
	u32 blk = bmap_get(fs, di, off / BUFS_BLOCK_SIZE);
	if (!blk)
		return;
	void *buf = block_alloc();
	if (!buf)
		return;
	if (!blk_read(fs, blk, buf)) {
		memset((u8 *)buf + off % BUFS_BLOCK_SIZE, 0, BUFS_DIRENT_SIZE);
		blk_write(fs, blk, buf);
	}
	kfree(buf);
}

static int dir_find(struct bufs_sb *fs, struct bufs_disk_inode *di,
		    const char *name, u32 *ino_out, u8 *type_out)
{
	u32 slots = di->size / BUFS_DIRENT_SIZE;
	u32 namelen = (u32)strlen(name);
	if (namelen > BUFS_NAME_MAX)
		return -ENOENT;
	void *buf = block_alloc();
	if (!buf)
		return -ENOMEM;
	int rc = -ENOENT;
	u32 cached = 0;
	for (u32 i = 0; i < slots; i++) {
		u32 off = i * BUFS_DIRENT_SIZE;
		u32 blk = bmap_get(fs, di, off / BUFS_BLOCK_SIZE);
		if (!blk)
			continue;
		if (blk != cached || i == 0) {
			if (blk_read(fs, blk, buf)) {
				rc = -EIO;
				break;
			}
			cached = blk;
		}
		struct bufs_dirent *de =
		    (struct bufs_dirent *)((u8 *)buf + off % BUFS_BLOCK_SIZE);
		if (!de->ino)
			continue;
		if (de->namelen != namelen)
			continue;
		if (memcmp(de->name, name, namelen))
			continue;
		*ino_out = de->ino;
		if (type_out)
			*type_out = de->type;
		rc = 0;
		break;
	}
	kfree(buf);
	return rc;
}

static int dir_add(struct bufs_sb *fs, struct bufs_disk_inode *di,
		   const char *name, u32 ino, u8 type)
{
	u32 namelen = (u32)strlen(name);
	if (!namelen || namelen > BUFS_NAME_MAX)
		return -ENAMETOOLONG;
	u32 off = di->size;
	u32 idx = off / BUFS_BLOCK_SIZE;
	if (idx >= BUFS_MAX_FILE_BLOCKS)
		return -ENOSPC;
	u32 blk;
	int rc = block_for(fs, di, idx, &blk);
	if (rc)
		return rc;
	void *buf = block_alloc();
	if (!buf)
		return -ENOMEM;
	if (blk_read(fs, blk, buf)) {
		kfree(buf);
		return -EIO;
	}
	struct bufs_dirent *de =
	    (struct bufs_dirent *)((u8 *)buf + off % BUFS_BLOCK_SIZE);
	de->ino = ino;
	de->type = type;
	de->namelen = (u8)namelen;
	memcpy(de->name, name, namelen + 1);
	rc = blk_write(fs, blk, buf);
	kfree(buf);
	if (rc)
		return -EIO;
	di->size = off + BUFS_DIRENT_SIZE;
	return 0;
}

static int dir_empty(struct bufs_sb *fs, struct bufs_disk_inode *di)
{
	u32 slots = di->size / BUFS_DIRENT_SIZE;
	void *buf = block_alloc();
	if (!buf)
		return 0;
	int empty = 1;
	u32 cached = 0;
	for (u32 i = 0; i < slots; i++) {
		u32 off = i * BUFS_DIRENT_SIZE;
		u32 blk = bmap_get(fs, di, off / BUFS_BLOCK_SIZE);
		if (!blk)
			continue;
		if (blk != cached || i == 0) {
			if (blk_read(fs, blk, buf))
				break;
			cached = blk;
		}
		struct bufs_dirent *de =
		    (struct bufs_dirent *)((u8 *)buf + off % BUFS_BLOCK_SIZE);
		if (de->ino) {
			empty = 0;
			break;
		}
	}
	kfree(buf);
	return empty;
}

/* ------------------------------------------------------------ inode ops */

static struct inode *make_inode(struct super_block *sb, u32 ino,
				const struct bufs_disk_inode *di)
{
	struct inode *in = inode_alloc(
	    sb, S_ISDIR(di->mode) ? &bufs_dir_ops : &bufs_file_ops, di->mode);
	if (!in)
		return NULL;
	in->ino = ino;
	in->size = di->size;
	in->nlink = di->nlink;
	in->uid = di->uid;
	in->gid = di->gid;
	return in;
}

static struct inode *bufs_lookup(struct inode *dir, const char *name)
{
	struct bufs_sb *fs = fs_of(dir);
	struct bufs_disk_inode dd;
	if (inode_load(fs, dir->ino, &dd))
		return NULL;
	u32 ino;
	if (dir_find(fs, &dd, name, &ino, NULL))
		return NULL;
	struct bufs_disk_inode di;
	if (inode_load(fs, ino, &di))
		return NULL;
	struct inode *in = make_inode(dir->sb, ino, &di);
	if (!in)
		return NULL;
	in->parent = dir;
	in->refcount++;
	return in;
}

static int bufs_create_common(struct inode *dir, const char *name, mode_t mode,
			      int is_dir, struct inode **out)
{
	struct bufs_sb *fs = fs_of(dir);
	struct bufs_disk_inode dd;
	int rc = inode_load(fs, dir->ino, &dd);
	if (rc)
		return rc;
	if (!dir_find(fs, &dd, name, NULL, NULL))
		return -EEXIST;
	if (strlen(name) > BUFS_NAME_MAX)
		return -ENAMETOOLONG;

	u32 bit;
	rc = bitmap_alloc(fs, fs->imap_block, fs->inode_count, &bit);
	if (rc)
		return rc;
	u32 ino = bit + 1;

	struct bufs_disk_inode di;
	memset(&di, 0, sizeof(di));
	di.mode = (u16)((is_dir ? S_IFDIR : S_IFREG) | (mode & 07777));
	di.nlink = (u16)(is_dir ? 2 : 1);
	rc = inode_store(fs, ino, &di);
	if (rc) {
		bitmap_free(fs, fs->imap_block, bit);
		return rc;
	}
	rc = dir_add(fs, &dd, name, ino, is_dir ? DT_DIR : DT_REG);
	if (rc) {
		free_all_blocks(fs, &di);
		bitmap_free(fs, fs->imap_block, bit);
		return rc;
	}
	if (is_dir)
		dd.nlink++;
	rc = inode_store(fs, dir->ino, &dd);
	if (rc)
		return rc;
	dir->size = dd.size;

	if (out) {
		struct inode *in = make_inode(dir->sb, ino, &di);
		if (!in)
			return 0;
		in->parent = dir;
		*out = in;
	}
	return 0;
}

static int bufs_create(struct inode *dir, const char *name, mode_t mode,
		       struct inode **out)
{
	return bufs_create_common(dir, name, mode, 0, out);
}

static int bufs_mkdir(struct inode *dir, const char *name, mode_t mode)
{
	return bufs_create_common(dir, name, mode, 1, NULL);
}

static int bufs_unlink(struct inode *dir, const char *name)
{
	struct bufs_sb *fs = fs_of(dir);
	struct bufs_disk_inode dd;
	int rc = inode_load(fs, dir->ino, &dd);
	if (rc)
		return rc;
	u32 ino;
	u8 type;
	rc = dir_find(fs, &dd, name, &ino, &type);
	if (rc)
		return rc;
	u32 slot_off = 0;
	{
		/* Locate the slot offset of the entry we are removing. */
		u32 slots = dd.size / BUFS_DIRENT_SIZE;
		int found = 0;
		void *buf = block_alloc();
		if (!buf)
			return -ENOMEM;
		u32 cached = 0;
		for (u32 i = 0; i < slots; i++) {
			u32 off = i * BUFS_DIRENT_SIZE;
			u32 blk = bmap_get(fs, &dd, off / BUFS_BLOCK_SIZE);
			if (!blk)
				continue;
			if (blk != cached || i == 0) {
				if (blk_read(fs, blk, buf)) {
					kfree(buf);
					return -EIO;
				}
				cached = blk;
			}
			struct bufs_dirent *de = (struct bufs_dirent *)(
			    (u8 *)buf + off % BUFS_BLOCK_SIZE);
			if (de->ino == ino && de->namelen == strlen(name) &&
			    !memcmp(de->name, name, de->namelen)) {
				slot_off = off;
				found = 1;
				break;
			}
		}
		kfree(buf);
		if (!found)
			return -ENOENT;
	}

	struct bufs_disk_inode di;
	rc = inode_load(fs, ino, &di);
	if (rc)
		return rc;
	if (S_ISDIR(di.mode) && !dir_empty(fs, &di))
		return -ENOTEMPTY;

	dir_zero_entry(fs, &dd, slot_off);
	if (di.nlink > 1) {
		di.nlink--;
	} else {
		free_all_blocks(fs, &di);
		di.nlink = 0;
		bitmap_free(fs, fs->imap_block, ino - 1);
	}
	inode_store(fs, ino, &di);
	return 0;
}

static ssize_t bufs_read(struct inode *in, char *buf, size_t n, u32 pos,
			 struct file *f)
{
	(void)f;
	struct bufs_sb *fs = fs_of(in);
	struct bufs_disk_inode di;
	int rc = inode_load(fs, in->ino, &di);
	if (rc)
		return rc;
	if (!S_ISREG(di.mode))
		return -EISDIR;
	if (pos >= di.size)
		return 0;
	if (pos + n > di.size)
		n = di.size - pos;
	ssize_t done = 0;
	while (done < (ssize_t)n) {
		u32 off = pos + (u32)done;
		u32 idx = off / BUFS_BLOCK_SIZE;
		u32 boff = off % BUFS_BLOCK_SIZE;
		u32 chunk = BUFS_BLOCK_SIZE - boff;
		if (chunk > n - (u32)done)
			chunk = n - (u32)done;
		u32 blk = bmap_get(fs, &di, idx);
		if (!blk) {
			memset(buf + done, 0, chunk);
		} else {
			void *tmp = block_alloc();
			if (!tmp)
				return -ENOMEM;
			if (blk_read(fs, blk, tmp)) {
				kfree(tmp);
				return -EIO;
			}
			memcpy(buf + done, (u8 *)tmp + boff, chunk);
			kfree(tmp);
		}
		done += (ssize_t)chunk;
	}
	return done;
}

static int zero_range(struct bufs_sb *fs, struct bufs_disk_inode *di, u32 from,
		      u32 to)
{
	while (from < to) {
		u32 idx = from / BUFS_BLOCK_SIZE;
		u32 boff = from % BUFS_BLOCK_SIZE;
		u32 chunk = BUFS_BLOCK_SIZE - boff;
		if (chunk > to - from)
			chunk = to - from;
		u32 blk;
		int rc = block_for(fs, di, idx, &blk);
		if (rc)
			return rc;
		void *buf = block_alloc();
		if (!buf)
			return -ENOMEM;
		if (blk_read(fs, blk, buf)) {
			kfree(buf);
			return -EIO;
		}
		memset((u8 *)buf + boff, 0, chunk);
		rc = blk_write(fs, blk, buf);
		kfree(buf);
		if (rc)
			return -EIO;
		from += chunk;
	}
	return 0;
}

static ssize_t bufs_write(struct inode *in, const char *buf, size_t n, u32 pos,
			  struct file *f)
{
	(void)f;
	struct bufs_sb *fs = fs_of(in);
	struct bufs_disk_inode di;
	int rc = inode_load(fs, in->ino, &di);
	if (rc)
		return rc;
	if (!S_ISREG(di.mode))
		return -EISDIR;
	if ((u64)pos + n > (u64)BUFS_MAX_FILE_BLOCKS * BUFS_BLOCK_SIZE)
		return -ENOSPC;
	if (pos > di.size) {
		rc = zero_range(fs, &di, di.size, pos);
		if (rc)
			return rc;
	}
	u32 done = 0;
	while (done < n) {
		u32 off = pos + done;
		u32 idx = off / BUFS_BLOCK_SIZE;
		u32 boff = off % BUFS_BLOCK_SIZE;
		u32 chunk = BUFS_BLOCK_SIZE - boff;
		if (chunk > n - done)
			chunk = n - done;
		u32 blk;
		rc = block_for(fs, &di, idx, &blk);
		if (rc)
			return rc;
		void *tmp = block_alloc();
		if (!tmp)
			return -ENOMEM;
		if (blk_read(fs, blk, tmp)) {
			/* A freshly allocated block is already zeroed. */
			memset(tmp, 0, BUFS_BLOCK_SIZE);
		}
		memcpy((u8 *)tmp + boff, buf + done, chunk);
		rc = blk_write(fs, blk, tmp);
		kfree(tmp);
		if (rc)
			return -EIO;
		done += chunk;
	}
	if (pos + done > di.size)
		di.size = pos + done;
	rc = inode_store(fs, in->ino, &di);
	if (rc)
		return rc;
	in->size = di.size;
	return (ssize_t)done;
}

static int bufs_truncate(struct inode *in, u32 size)
{
	struct bufs_sb *fs = fs_of(in);
	struct bufs_disk_inode di;
	int rc = inode_load(fs, in->ino, &di);
	if (rc)
		return rc;
	if (!S_ISREG(di.mode))
		return -EISDIR;
	if (size > BUFS_MAX_FILE_BLOCKS * BUFS_BLOCK_SIZE)
		return -ENOSPC;
	if (size < di.size) {
		u32 keep = (size + BUFS_BLOCK_SIZE - 1) / BUFS_BLOCK_SIZE;
		u32 have = file_blocks(&di);
		for (u32 i = keep; i < have; i++) {
			u32 blk = bmap_get(fs, &di, i);
			if (blk)
				bitmap_free(fs, fs->bmap_block, blk);
			bmap_clear(fs, &di, i);
		}
		if (!keep && di.indirect) {
			bitmap_free(fs, fs->bmap_block, di.indirect);
			di.indirect = 0;
		}
	} else if (size > di.size) {
		rc = zero_range(fs, &di, di.size, size);
		if (rc)
			return rc;
	}
	di.size = size;
	rc = inode_store(fs, in->ino, &di);
	if (rc)
		return rc;
	in->size = size;
	return 0;
}

static int bufs_readdir(struct inode *dir, u32 index, struct dirent *out,
			size_t outsz)
{
	struct bufs_sb *fs = fs_of(dir);
	struct bufs_disk_inode di;
	if (inode_load(fs, dir->ino, &di))
		return -EIO;
	if (!S_ISDIR(di.mode))
		return -ENOTDIR;
	u32 slots = di.size / BUFS_DIRENT_SIZE;
	void *buf = block_alloc();
	if (!buf)
		return -ENOMEM;
	int rc = 0;
	u32 seen = 0;
	u32 cached = 0;
	for (u32 i = 0; i < slots; i++) {
		u32 off = i * BUFS_DIRENT_SIZE;
		u32 blk = bmap_get(fs, &di, off / BUFS_BLOCK_SIZE);
		if (!blk)
			continue;
		if (blk != cached || i == 0) {
			if (blk_read(fs, blk, buf)) {
				rc = -EIO;
				break;
			}
			cached = blk;
		}
		struct bufs_dirent *de =
		    (struct bufs_dirent *)((u8 *)buf + off % BUFS_BLOCK_SIZE);
		if (!de->ino)
			continue;
		if (seen != index) {
			seen++;
			continue;
		}
		u32 namelen = de->namelen;
		u32 reclen = (u32)(sizeof(struct dirent) + namelen + 1);
		if (reclen > outsz) {
			rc = -EINVAL;
			break;
		}
		out->d_ino = de->ino;
		out->d_off = index + 1;
		out->d_reclen = (u16)reclen;
		out->d_type = de->type;
		memcpy(out->d_name, de->name, namelen + 1);
		rc = 1;
		break;
	}
	kfree(buf);
	return rc;
}

/* ------------------------------------------------------------ mounting */

int bufs_mount(const char *source, struct super_block *sb)
{
	(void)source;
	void *buf = block_alloc();
	if (!buf)
		return -ENOMEM;
	int rc = ata_read(BUFS_BASE_LBA, buf, BUFS_SECTORS_PER_BLOCK);
	if (rc) {
		kfree(buf);
		return rc;
	}
	struct bufs_disk_super ds;
	memcpy(&ds, buf, sizeof(ds));
	kfree(buf);
	if (memcmp(ds.magic, "BUFALIFS", 8) || ds.version != BUFS_VERSION ||
	    ds.block_size != BUFS_BLOCK_SIZE || !ds.block_count)
		return -ENODEV;
	if (ds.itable_block + ds.itable_blocks > ds.block_count)
		return -ENODEV;

	struct bufs_sb *fs = kzalloc(sizeof(*fs));
	if (!fs)
		return -ENOMEM;
	fs->block_count = ds.block_count;
	fs->inode_count = ds.inode_count;
	fs->root_ino = ds.root_ino;
	fs->bmap_block = ds.bmap_block;
	fs->imap_block = ds.imap_block;
	fs->itable_block = ds.itable_block;
	fs->itable_blocks = ds.itable_blocks;
	fs->data_start = ds.itable_block + ds.itable_blocks;

	struct bufs_disk_inode di;
	rc = inode_load(fs, fs->root_ino, &di);
	if (rc) {
		kfree(fs);
		return rc;
	}
	struct inode *root = make_inode(sb, fs->root_ino, &di);
	if (!root) {
		kfree(fs);
		return -ENOMEM;
	}
	root->parent = NULL;
	sb->data = fs;
	sb->root = root;
	kprintf("bufs: BufaliFS at LBA %u, %u blocks, %u inodes\n",
		BUFS_BASE_LBA, fs->block_count, fs->inode_count);
	return 0;
}

struct fs_type bufs_type = {
    .name = "bufs",
    .mount = bufs_mount,
};

/* ------------------------------------------------------------- ops init */

static struct inode_ops bufs_file_ops = {
    .read = bufs_read,
    .write = bufs_write,
    .lookup = NULL,
    .create = NULL,
    .mkdir = NULL,
    .unlink = NULL,
    .readdir = NULL,
    .truncate = bufs_truncate,
    .destroy = NULL,
};

static struct inode_ops bufs_dir_ops = {
    .read = NULL,
    .write = NULL,
    .lookup = bufs_lookup,
    .create = bufs_create,
    .mkdir = bufs_mkdir,
    .unlink = bufs_unlink,
    .readdir = bufs_readdir,
    .truncate = NULL,
    .destroy = NULL,
};

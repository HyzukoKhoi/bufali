/*
 * Bufali — initramfs unpacker (newc / SVR4 cpio).
 */
#include "abi.h"
#include "console.h"
#include "dev.h"
#include "mm.h"
#include "string.h"
#include "vfs.h"

#define CPIO_HDR 110

struct inode *ramfs_create_file(struct inode *dir, const char *name, mode_t mode,
				const void *data, u32 len);
struct inode *ramfs_create_dir(struct inode *dir, const char *name, mode_t mode);

static u32 hex8(const char *s)
{
	u32 v = 0;
	for (int i = 0; i < 8; i++) {
		char c = s[i];
		v <<= 4;
		if (c >= '0' && c <= '9')
			v |= (u32)(c - '0');
		else if (c >= 'a' && c <= 'f')
			v |= (u32)(c - 'a' + 10);
		else if (c >= 'A' && c <= 'F')
			v |= (u32)(c - 'A' + 10);
	}
	return v;
}

static struct inode *make_dirs(struct inode *root, const char *path)
{
	char tmp[256];
	if (strlen(path) >= sizeof(tmp))
		return NULL;
	strcpy(tmp, path);
	struct inode *cur = root;

	char *p = tmp;
	while (*p == '/')
		p++;
	while (*p) {
		char *slash = strchr(p, '/');
		if (!slash) {
			/* final component is the file itself */
			break;
		}
		*slash = 0;
		struct inode *next = vfs_lookup(p, cur);
		if (!next) {
			next = ramfs_create_dir(cur, p, 0755);
			if (!next) {
				return NULL;
			}
		}
		if (!S_ISDIR(next->mode))
			return NULL;
		cur = next;
		*slash = '/';
		p = slash + 1;
	}
	return cur;
}

int initramfs_unpack(void)
{
	u8 *p = __initramfs_start;
	u8 *end = __initramfs_end;
	struct inode *root = vfs_root();
	int files = 0;

	while (p + CPIO_HDR <= end) {
		char *h = (char *)p;
		if (memcmp(h, "070701", 6) != 0)
			break;
		u32 mode = hex8(h + 14);
		u32 filesize = hex8(h + 54);
		u32 namesize = hex8(h + 94);
		u32 nameoff = CPIO_HDR;
		if (namesize == 0 || namesize > 256)
			break;
		char name[256];
		memcpy(name, h + nameoff, namesize);
		name[namesize < sizeof(name) ? namesize : sizeof(name) - 1] = 0;

		u32 dataoff = (nameoff + namesize + 3) & ~3u;
		u8 *data = p + dataoff;
		if (!strcmp(name, "TRAILER!!!"))
			break;
		if (data + filesize > end)
			break;

		const char *clean = name;
		while (clean[0] == '.' && clean[1] == '/')
			clean += 2;
		if (*clean == '/')
			clean++;

		if (*clean) {
			if (S_ISDIR(mode) || clean[strlen(clean) - 1] == '/') {
				char dir[256];
				strcpy(dir, clean);
				size_t l = strlen(dir);
				if (l && dir[l - 1] == '/')
					dir[l - 1] = 0;
				struct inode *parent = make_dirs(root, dir);
				if (parent) {
					const char *nm = vfs_basename(dir);
					if (!vfs_lookup(dir, root))
						ramfs_create_dir(parent, nm,
								 0755);
				}
			} else {
				struct inode *parent = make_dirs(root, clean);
				if (parent) {
					const char *base = vfs_basename(clean);
					ramfs_create_file(parent, base,
							  mode & 0777, data,
							  filesize);
					files++;
				}
			}
		}
		p = data + ((filesize + 3) & ~3u);
	}
	kprintf("initramfs: unpacked %d file(s), %u bytes\n", files,
		(u32)(end - __initramfs_start));
	return files;
}

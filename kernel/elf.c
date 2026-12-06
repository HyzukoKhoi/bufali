/*
 * Bufali — static ELF32 executable loader.
 */
#include "abi.h"
#include "console.h"
#include "mm.h"
#include "string.h"
#include "task.h"
#include "vfs.h"

struct elf32_ehdr {
	u8 ident[16];
	u16 type, machine;
	u32 version, entry, phoff, shoff, flags;
	u16 ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
} __attribute__((packed));

struct elf32_phdr {
	u32 type, offset, vaddr, paddr, filesz, memsz, flags, align;
} __attribute__((packed));

#define PT_LOAD 1
#define ELF_MAGIC 0x464C457Fu

static int uwrite(u32 pd, u32 va, const void *src, size_t n)
{
	const u8 *s = src;
	while (n) {
		u32 pa = vmm_translate(pd, va);
		if (!pa)
			return -EFAULT;
		u32 off = va & 0xFFF;
		u32 chunk = PAGE_SIZE - off;
		if (chunk > n)
			chunk = n;
		memcpy(PHYS_TO_VIRT(pa), s, chunk);
		va += chunk;
		s += chunk;
		n -= chunk;
	}
	return 0;
}

int elf_load(u32 pd, const char *path, char *const argv[], char *const envp[],
	     u32 *entry_out, u32 *sp_out, u32 *brk_out)
{
	struct inode *in = vfs_lookup(path, NULL);
	if (!in)
		return -ENOENT;
	if (S_ISDIR(in->mode))
		return -EISDIR;

	struct file *f = file_alloc(in, O_RDONLY);
	if (!f) {
		inode_put(in);
		return -ENOMEM;
	}

	struct elf32_ehdr eh;
	if (vfs_read(f, (char *)&eh, sizeof(eh)) != (ssize_t)sizeof(eh)) {
		file_put(f);
		return -ENOEXEC;
	}
	if (*(u32 *)eh.ident != ELF_MAGIC || eh.ident[4] != 1 ||
	    eh.type != 2 || eh.machine != 3) {
		file_put(f);
		return -ENOEXEC;
	}
	if (eh.phnum == 0 || eh.phnum > 32) {
		file_put(f);
		return -ENOEXEC;
	}

	u32 max_end = 0;
	for (u16 i = 0; i < eh.phnum; i++) {
		struct elf32_phdr ph;
		vfs_lseek(f, (off_t)(eh.phoff + i * eh.phentsize), SEEK_SET);
		if (vfs_read(f, (char *)&ph, sizeof(ph)) !=
		    (ssize_t)sizeof(ph))
			continue;
		if (ph.type != PT_LOAD || ph.memsz == 0)
			continue;

		u32 vstart = ALIGN_DOWN(ph.vaddr, PAGE_SIZE);
		u32 vend = ALIGN_UP(ph.vaddr + ph.memsz, PAGE_SIZE);
		for (u32 va = vstart; va < vend; va += PAGE_SIZE) {
			u32 page = pmm_alloc_page();
			if (!page) {
				file_put(f);
				return -ENOMEM;
			}
			if (vmm_map(pd, va, page,
				    PTE_WRITE | PTE_USER)) {
				file_put(f);
				return -ENOMEM;
			}
		}

		/* Load the file-backed part of the segment. */
		u32 seg_end = ph.vaddr + ph.filesz;
		u32 loaded = 0;
		while (loaded < ph.filesz) {
			u32 addr = ph.vaddr + loaded;
			u32 page_off = addr & 0xFFF;
			u32 chunk = PAGE_SIZE - page_off;
			if (chunk > ph.filesz - loaded)
				chunk = ph.filesz - loaded;
			u32 pa = vmm_translate(pd, addr);
			if (!pa) {
				file_put(f);
				return -EFAULT;
			}
			vfs_lseek(f, (off_t)(ph.offset + loaded), SEEK_SET);
			if (vfs_read(f, PHYS_TO_VIRT(pa), chunk) !=
			    (ssize_t)chunk) {
				file_put(f);
				return -EIO;
			}
			loaded += chunk;
		}
		(void)seg_end;
		if (ph.vaddr + ph.memsz > max_end)
			max_end = ph.vaddr + ph.memsz;
	}
	file_put(f);

	/* User stack. */
	u32 stack_base = USER_STACK_TOP - USER_STACK_PAGES * PAGE_SIZE;
	for (u32 i = 0; i < USER_STACK_PAGES; i++) {
		u32 page = pmm_alloc_page();
		if (!page)
			return -ENOMEM;
		if (vmm_map(pd, stack_base + i * PAGE_SIZE, page,
			    PTE_WRITE | PTE_USER))
			return -ENOMEM;
	}

	/* Build argv/envp. */
	int argc = 0, envc = 0;
	while (argv && argv[argc] && argc < 15)
		argc++;
	while (envp && envp[envc] && envc < 15)
		envc++;

	u32 sp = USER_STACK_TOP;
	u32 argp[16], envp2[16];

	for (int i = envc - 1; i >= 0; i--) {
		size_t len = strlen(envp[i]) + 1;
		sp -= (u32)len;
		if (uwrite(pd, sp, envp[i], len))
			return -EFAULT;
		envp2[i] = sp;
	}
	for (int i = argc - 1; i >= 0; i--) {
		size_t len = strlen(argv[i]) + 1;
		sp -= (u32)len;
		if (uwrite(pd, sp, argv[i], len))
			return -EFAULT;
		argp[i] = sp;
	}

	sp &= ~3u;
	sp -= (u32)((envc + 1) * 4);
	if (uwrite(pd, sp, envp2, (size_t)envc * 4))
		return -EFAULT;
	u32 zero = 0;
	if (uwrite(pd, sp + (u32)envc * 4, &zero, 4))
		return -EFAULT;
	sp -= (u32)((argc + 1) * 4);
	if (uwrite(pd, sp, argp, (size_t)argc * 4))
		return -EFAULT;
	if (uwrite(pd, sp + (u32)argc * 4, &zero, 4))
		return -EFAULT;
	sp -= 4;
	u32 argc_u = (u32)argc;
	if (uwrite(pd, sp, &argc_u, 4))
		return -EFAULT;

	*entry_out = eh.entry;
	*sp_out = sp;
	*brk_out = ALIGN_UP(max_end + 0x10000, PAGE_SIZE);
	return 0;
}

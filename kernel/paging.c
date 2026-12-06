/*
 * Bufali — paging.
 *
 * The kernel lives in the higher half; all of RAM is visible in a 4 MiB-page
 * direct map at 0xC0000000.  Every process gets its own page directory, with
 * the kernel's direct map entries copied in, and 4 KiB pages for user space.
 */
#include "abi.h"
#include "console.h"
#include "io.h"
#include "mm.h"
#include "string.h"

#define PD_INDEX(va) ((va) >> 22)
#define PT_INDEX(va) (((va) >> 12) & 0x3FF)
#define PDE_ADDR(e) ((e) & 0xFFFFF000)

static u32 master_pd;

static inline u32 *pd_virt(u32 pd_phys)
{
	return (u32 *)PHYS_TO_VIRT(pd_phys);
}

void vmm_init(void)
{
	master_pd = pmm_alloc_page();
	if (!master_pd)
		panic("vmm: cannot allocate master page directory");
	u32 *pd = pd_virt(master_pd);
	for (int i = 0; i < 64; i++)
		pd[768 + i] = (u32)(i * 0x400000) | PTE_PRESENT | PTE_WRITE |
			      PTE_4MB;
	write_cr3(master_pd);
	kprintf("vmm: master page directory at %p, direct map 0xC0000000\n",
		(void *)master_pd);
}

u32 vmm_master_pd(void)
{
	return master_pd;
}

u32 vmm_create_pd(void)
{
	u32 pd_phys = pmm_alloc_page();
	if (!pd_phys)
		return 0;
	u32 *pd = pd_virt(pd_phys);
	u32 *master = pd_virt(master_pd);
	for (int i = 768; i < 1024; i++)
		pd[i] = master[i];
	return pd_phys;
}

static void free_user_table(u32 *pd, int idx)
{
	if (!(pd[idx] & PTE_PRESENT))
		return;
	u32 pt_phys = PDE_ADDR(pd[idx]);
	u32 *pt = pd_virt(pt_phys);
	for (int i = 0; i < 1024; i++) {
		if (pt[i] & PTE_PRESENT)
			pmm_free_page(pt[i] & 0xFFFFF000);
	}
	pmm_free_page(pt_phys);
	pd[idx] = 0;
}

void vmm_free_user(u32 pd_phys)
{
	u32 *pd = pd_virt(pd_phys);
	for (int i = 0; i < 768; i++)
		free_user_table(pd, i);
}

void vmm_destroy_pd(u32 pd_phys)
{
	if (!pd_phys)
		return;
	vmm_free_user(pd_phys);
	pmm_free_page(pd_phys);
}

int vmm_map(u32 pd_phys, u32 va, u32 pa, u32 flags)
{
	u32 *pd = pd_virt(pd_phys);
	u32 idx = PD_INDEX(va);

	if (!(pd[idx] & PTE_PRESENT)) {
		u32 pt_phys = pmm_alloc_page();
		if (!pt_phys)
			return -ENOMEM;
		pd[idx] = pt_phys | PTE_PRESENT | PTE_WRITE | PTE_USER;
	}
	u32 *pt = pd_virt(PDE_ADDR(pd[idx]));
	pt[PT_INDEX(va)] = (pa & 0xFFFFF000) | (flags & 0xFFF) | PTE_PRESENT;
	__asm__ volatile("invlpg (%0)" ::"r"(va) : "memory");
	return 0;
}

int vmm_map_range(u32 pd_phys, u32 va, u32 pa, u32 bytes, u32 flags)
{
	u32 pages = (bytes + PAGE_SIZE - 1) / PAGE_SIZE;
	for (u32 i = 0; i < pages; i++) {
		int rc = vmm_map(pd_phys, va + i * PAGE_SIZE, pa + i * PAGE_SIZE,
				 flags);
		if (rc)
			return rc;
	}
	return 0;
}

u32 vmm_translate(u32 pd_phys, u32 va)
{
	u32 *pd = pd_virt(pd_phys);
	u32 pde = pd[PD_INDEX(va)];
	if (!(pde & PTE_PRESENT))
		return 0;
	if (pde & PTE_4MB)
		return (pde & 0xFFC00000) + (va & 0x3FFFFF);
	u32 *pt = pd_virt(PDE_ADDR(pde));
	u32 pte = pt[PT_INDEX(va)];
	if (!(pte & PTE_PRESENT))
		return 0;
	return (pte & 0xFFFFF000) + (va & 0xFFF);
}

int vmm_copy_user(u32 dst_pd, u32 src_pd)
{
	u32 *src = pd_virt(src_pd);
	u32 *dst = pd_virt(dst_pd);

	for (int i = 0; i < 768; i++) {
		if (!(src[i] & PTE_PRESENT))
			continue;
		u32 *spt = pd_virt(PDE_ADDR(src[i]));
		for (int j = 0; j < 1024; j++) {
			if (!(spt[j] & PTE_PRESENT))
				continue;
			u32 va = ((u32)i << 22) | ((u32)j << 12);
			u32 new_page = pmm_alloc_page();
			if (!new_page)
				return -ENOMEM;
			memcpy(PHYS_TO_VIRT(new_page),
			       PHYS_TO_VIRT(spt[j] & 0xFFFFF000), PAGE_SIZE);
			if (vmm_map(dst_pd, va, new_page,
				    (spt[j] & 0xFFF) | PTE_WRITE | PTE_USER))
				return -ENOMEM;
		}
	}
	return 0;
}

void vmm_switch(u32 pd)
{
	write_cr3(pd);
}

u32 vmm_current_pd(void)
{
	return read_cr3();
}

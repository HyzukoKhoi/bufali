#ifndef BUFALI_MM_H
#define BUFALI_MM_H

#include "types.h"

#define PAGE_SIZE 4096
#define PAGE_MASK (~(PAGE_SIZE - 1))
#define PHYS_LIMIT 0x10000000u /* 256 MiB of direct mapped RAM */

/* Physical page allocator (bitmap).  Returns physical addresses. */
void pmm_init(u32 mmap_phys);
u32 pmm_alloc_page(void);
u32 pmm_alloc_pages(u32 count);
void pmm_free_page(u32 paddr);
void pmm_free_pages(u32 paddr, u32 count);
u32 pmm_free_count(void);
u32 pmm_total_count(void);

/* Virtual memory.  Page directories are physical addresses. */
#define PTE_PRESENT 0x001
#define PTE_WRITE   0x002
#define PTE_USER    0x004
#define PTE_ACCESSED 0x020
#define PTE_DIRTY   0x040
#define PTE_4MB     0x080

void vmm_init(void);
u32 vmm_master_pd(void);
u32 vmm_create_pd(void);
void vmm_destroy_pd(u32 pd);
int vmm_map(u32 pd, u32 va, u32 pa, u32 flags);
int vmm_map_range(u32 pd, u32 va, u32 pa, u32 bytes, u32 flags);
u32 vmm_translate(u32 pd, u32 va);
void vmm_free_user(u32 pd);
int vmm_copy_user(u32 dst_pd, u32 src_pd);
void vmm_switch(u32 pd);
u32 vmm_current_pd(void);

/* Kernel heap (direct mapped). */
void heap_init(void);
void *kmalloc(size_t size);
void *kzalloc(size_t size);
void *krealloc(void *ptr, size_t size);
void kfree(void *ptr);
u32 heap_used(void);
u32 heap_total(void);

#endif

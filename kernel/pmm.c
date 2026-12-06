/*
 * Bufali — physical page allocator.
 *
 * A bitmap covers the first 256 MiB.  RAM below 1 MiB and the kernel image
 * are reserved; everything else reported as usable by E820 is free.
 */
#include "console.h"
#include "io.h"
#include "mm.h"
#include "string.h"

#define MAX_PAGES (PHYS_LIMIT / PAGE_SIZE)
#define BITMAP_WORDS (MAX_PAGES / 32)

static u32 bitmap[BITMAP_WORDS];
static u32 total_pages;
static u32 free_pages;
static u32 search_hint;

extern u8 __kernel_end[];

static inline void bit_set(u32 page)
{
	bitmap[page / 32] |= 1u << (page % 32);
}

static inline void bit_clear(u32 page)
{
	bitmap[page / 32] &= ~(1u << (page % 32));
}

static inline int bit_test(u32 page)
{
	return (bitmap[page / 32] >> (page % 32)) & 1;
}

static void mark_used(u32 start, u32 end)
{
	for (u32 p = start / PAGE_SIZE; p < end / PAGE_SIZE && p < MAX_PAGES; p++)
		if (!bit_test(p)) {
			bit_set(p);
			free_pages--;
		}
}

static void mark_free(u32 start, u32 end)
{
	for (u32 p = ALIGN_UP(start, PAGE_SIZE) / PAGE_SIZE;
	     p < end / PAGE_SIZE && p < MAX_PAGES; p++)
		if (bit_test(p)) {
			bit_clear(p);
			free_pages++;
		}
}

struct e820_entry {
	u64 base;
	u64 len;
	u32 type;
} __attribute__((packed));

void pmm_init(u32 mmap_phys)
{
	u32 count = *(u32 *)PHYS(mmap_phys);
	struct e820_entry *e = (struct e820_entry *)PHYS(mmap_phys + 4);

	memset(bitmap, 0xFF, sizeof(bitmap));
	total_pages = MAX_PAGES;
	free_pages = 0;

	for (u32 i = 0; i < count && i < 32; i++) {
		if (e[i].type != 1)
			continue;
		u64 base = e[i].base, len = e[i].len;
		if (base >= PHYS_LIMIT)
			continue;
		if (base + len > PHYS_LIMIT)
			len = PHYS_LIMIT - base;
		mark_free((u32)base, (u32)(base + len));
	}

	/* Low memory is full of firmware things. */
	mark_used(0, 0x00100000);
	/* The kernel image itself. */
	mark_used(0x00100000, (u32)__kernel_end - KERNEL_BASE);
	search_hint = 0x00100000 / PAGE_SIZE;

	kprintf("pmm: %u pages (%u KiB) usable\n", free_pages, free_pages * 4);
}

u32 pmm_alloc_page(void)
{
	for (u32 i = 0; i < MAX_PAGES; i++) {
		u32 p = (search_hint + i) % MAX_PAGES;
		if (!bit_test(p)) {
			bit_set(p);
			free_pages--;
			search_hint = p + 1;
			void *v = PHYS_TO_VIRT(p * PAGE_SIZE);
			memset(v, 0, PAGE_SIZE);
			return p * PAGE_SIZE;
		}
	}
	return 0;
}

u32 pmm_alloc_pages(u32 count)
{
	if (!count)
		return 0;
	u32 run = 0, start = 0;
	for (u32 p = 0; p < MAX_PAGES; p++) {
		if (bit_test(p)) {
			run = 0;
			continue;
		}
		if (!run)
			start = p;
		if (++run == count) {
			for (u32 q = start; q < start + count; q++) {
				bit_set(q);
				memset(PHYS_TO_VIRT(q * PAGE_SIZE), 0, PAGE_SIZE);
			}
			free_pages -= count;
			search_hint = start + count;
			return start * PAGE_SIZE;
		}
	}
	return 0;
}

void pmm_free_page(u32 paddr)
{
	u32 p = paddr / PAGE_SIZE;
	if (p >= MAX_PAGES || !bit_test(p))
		return;
	bit_clear(p);
	free_pages++;
	if (p < search_hint)
		search_hint = p;
}

void pmm_free_pages(u32 paddr, u32 count)
{
	for (u32 i = 0; i < count; i++)
		pmm_free_page(paddr + i * PAGE_SIZE);
}

u32 pmm_free_count(void)
{
	return free_pages;
}

u32 pmm_total_count(void)
{
	return total_pages;
}

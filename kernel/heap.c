/*
 * Bufali — kernel heap.
 *
 * A simple first-fit allocator over chunked, physically contiguous blocks
 * obtained from the page allocator.  Because the kernel's direct map is
 * linear, a physically contiguous run is also virtually contiguous.
 */
#include "console.h"
#include "mm.h"
#include "string.h"

#define HEAP_ALIGN 8
#define CHUNK_PAGES 64 /* 256 KiB */

struct free_block {
	struct free_block *next;
	u32 size;
};

struct used_hdr {
	u32 size;
	u32 magic;
};

#define USED_MAGIC 0xB0FA11ED

static struct free_block *free_list;
static u32 used_bytes;
static u32 total_bytes;

static void add_chunk(void)
{
	u32 phys = pmm_alloc_pages(CHUNK_PAGES);
	if (!phys)
		panic("heap: out of physical memory");
	struct free_block *b = (struct free_block *)PHYS_TO_VIRT(phys);
	b->size = CHUNK_PAGES * PAGE_SIZE;
	b->next = free_list;
	free_list = b;
	total_bytes += b->size;
}

void heap_init(void)
{
	free_list = NULL;
	used_bytes = total_bytes = 0;
	add_chunk();
	kprintf("heap: %u KiB arena\n", total_bytes / 1024);
}

void *kmalloc(size_t size)
{
	if (!size)
		size = 1;
	size = ALIGN_UP(size, HEAP_ALIGN);

	struct free_block **pp = &free_list;
	while (*pp) {
		struct free_block *b = *pp;
		if (b->size >= size + sizeof(struct used_hdr)) {
			u32 remainder = b->size - size - sizeof(struct used_hdr);
			if (remainder >= sizeof(struct free_block) + HEAP_ALIGN) {
				struct free_block *nb =
				    (struct free_block *)((u8 *)b +
							  sizeof(struct used_hdr) +
							  size);
				nb->size = remainder;
				nb->next = b->next;
				*pp = nb;
			} else {
				*pp = b->next;
				size = b->size - sizeof(struct used_hdr);
			}
			struct used_hdr *h = (struct used_hdr *)b;
			h->size = size;
			h->magic = USED_MAGIC;
			used_bytes += size + sizeof(struct used_hdr);
			return (u8 *)h + sizeof(struct used_hdr);
		}
		pp = &b->next;
	}
	add_chunk();
	return kmalloc(size);
}

void *kzalloc(size_t size)
{
	void *p = kmalloc(size);
	if (p)
		memset(p, 0, size);
	return p;
}

void *krealloc(void *ptr, size_t size)
{
	if (!ptr)
		return kmalloc(size);
	struct used_hdr *h = (struct used_hdr *)ptr - 1;
	if (h->size >= size)
		return ptr;
	void *n = kmalloc(size);
	if (!n)
		return NULL;
	memcpy(n, ptr, h->size);
	kfree(ptr);
	return n;
}

void kfree(void *ptr)
{
	if (!ptr)
		return;
	struct used_hdr *h = (struct used_hdr *)ptr - 1;
	if (h->magic != USED_MAGIC) {
		kprintf("heap: bad free of %p\n", ptr);
		return;
	}
	h->magic = 0;
	used_bytes -= h->size + sizeof(struct used_hdr);

	struct free_block *b = (struct free_block *)h;
	b->size = h->size + sizeof(struct used_hdr);
	/* insert sorted by address so coalescing is possible */
	struct free_block **pp = &free_list;
	while (*pp && (u32)*pp < (u32)b)
		pp = &(*pp)->next;
	b->next = *pp;
	*pp = b;
	if (b->next && (u8 *)b + b->size == (u8 *)b->next) {
		b->size += b->next->size;
		b->next = b->next->next;
	}
}

u32 heap_used(void)
{
	return used_bytes;
}

u32 heap_total(void)
{
	return total_bytes;
}

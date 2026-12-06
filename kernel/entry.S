/*
 * Bufali — kernel entry trampoline.
 *
 * Stage 2 enters here in flat 32-bit protected mode at physical 0x00100000.
 * We build the master page directory:
 *
 *   0x00000000 .. 0x00FFFFFF  -> low identity map (boot only)
 *   0xC0000000 .. 0xCFFFFFFF  -> direct map of the first 256 MiB of RAM
 *
 * The kernel itself is linked at 0xC0100000, i.e. physical 1 MiB through the
 * direct map.  After paging is on we jump high, zero .bss, set a stack in
 * kernel memory and call kmain().
 */
.code32
.section .boot, "awx"
.globl kernel_entry
kernel_entry:
	cli
	movb	$0x4b, %al
	outb	%al, $0xe9
	movw	$0x10, %ax
	movw	%ax, %ds
	movw	%ax, %es
	movw	%ax, %fs
	movw	%ax, %gs
	movw	%ax, %ss
	movl	$boot_stack_top, %esp

	movl	%ebx, boot_mmap_ptr

	/* Zero the page directory. */
	movl	$boot_pd, %edi
	movl	$1024, %ecx
	xorl	%eax, %eax
	rep	stosl

	/* Identity map the first 4 MiB (one 4 MiB page) for the trampoline. */
	movl	$boot_pd, %edi
	movl	$0x00000083, (%edi)

	/* Direct map 0xC0000000..0xCFFFFFFF -> physical 0..256 MiB. */
	movl	$boot_pd + (768 * 4), %edi
	movl	$0, %eax
	movl	$64, %ecx
1:
	movl	%eax, %edx
	orl	$0x00000083, %edx		/* present, writable, 4 MiB, global */
	movl	%edx, (%edi)
	addl	$0x00400000, %eax
	addl	$4, %edi
	decl	%ecx
	jnz	1b

	movl	$boot_pd, %eax
	movl	%eax, %cr3
	movl	%cr4, %eax
	orl	$0x00000010, %eax		/* CR4.PSE */
	movl	%eax, %cr4
	movl	%cr0, %eax
	orl	$0x80000001, %eax		/* CR0.PG | CR0.PE */
	movl	%eax, %cr0

	/* Paging is on: continue at the high virtual address. */
	ljmp	$0x08, $high_entry

.align 16
boot_stack:
	.skip	4096
boot_stack_top:

boot_mmap_ptr:
	.long	0

/* Master page directory (4 KiB, page aligned). */
.align	4096
boot_pd:
	.skip	4096

/* ------------------------------------------------------------------ */
.section .text
.globl high_entry
high_entry:
	movb	$0x48, %al
	outb	%al, $0xe9
	movw	$0x10, %ax
	movw	%ax, %ds
	movw	%ax, %es
	movw	%ax, %fs
	movw	%ax, %gs
	movw	%ax, %ss

	/* Zero .bss (the loader does not load NOBITS sections). */
	movl	$__bss_start, %edi
	movl	$__bss_end, %ecx
	subl	%edi, %ecx
	xorl	%eax, %eax
	rep	stosb

	movl	$kernel_stack_top, %esp
	xorl	%ebp, %ebp
	movl	%ebx, boot_info

	movb	$0x30, %al
	outb	%al, $0xe9
	pushl	%ebx			/* mmap pointer (physical) */
	call	kmain
	cli
1:	hlt
	jmp	1b

.section .bss
.align	16
.globl boot_info
boot_info:
	.long	0
	.skip	60
.align	16
.globl kernel_stack
kernel_stack:
	.skip	16384
.globl kernel_stack_top
kernel_stack_top:

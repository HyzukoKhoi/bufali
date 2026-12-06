/*
 * Bufali — boot/stage2
 *
 * Runs in real mode at 0x7e00, collects the E820 map, enables A20, then
 * enters 32-bit protected mode for good and loads the kernel with our own
 * ATA PIO driver straight to 0x00100000.  No BIOS disk calls, no unreal mode.
 *
 * Progress messages go to COM1 at 115200 8N1, so the boot can be followed on
 * a serial console even without a display.
 */
.code16
.section .text
.globl _start2

#define KERNEL_LBA   9
#define KERNEL_DEST  0x00100000
#define MMAP_COUNT   0x2000
#define MMAP_ENTRIES 0x2004
#define KERNEL_COUNT 0x00008d00
#define STACK32      0x00090000

_start2:
	cli
	xorw	%ax, %ax
	movw	%ax, %ds
	movw	%ax, %es
	movw	%ax, %ss
	movw	$0x7c00, %sp
	sti
	cld

	/* ---- E820 memory map ------------------------------------------- */
	xorl	%ebp, %ebp
	xorl	%ebx, %ebx
	movl	$MMAP_ENTRIES, %edi
1:
	movl	$0xe820, %eax
	movl	$0x534d4150, %edx		/* 'SMAP' */
	movl	$20, %ecx
	int	$0x15
	jc	2f
	cmpl	$0x534d4150, %eax
	jne	2f
	incl	%ebp
	addl	$20, %edi
	testl	%ebx, %ebx
	jnz	1b
2:
	movl	%ebp, MMAP_COUNT
	testl	%ebp, %ebp
	jz	real_fail

	/* ---- A20 -------------------------------------------------------- */
	inb	$0x92, %al
	orb	$0x02, %al
	andb	$0xfe, %al			/* fast A20, do not reset */
	outb	%al, $0x92

	/* ---- Protected mode --------------------------------------------- */
	cli
	lgdt	gdt_desc
	movl	%cr0, %eax
	orl	$0x01, %eax
	movl	%eax, %cr0
	ljmp	$0x08, $pm_start

real_fail:
	movw	$msg_fail, %si
	call	bios_puts
1:	hlt
	jmp	1b

bios_puts:
	lodsb
	testb	%al, %al
	jz	1f
	movb	$0x0e, %ah
	movw	$0x0007, %bx
	int	$0x10
	jmp	bios_puts
1:	ret

/* ------------------------------------------------------------------ */
.code32
pm_start:
	movw	$0x10, %ax
	movw	%ax, %ds
	movw	%ax, %es
	movw	%ax, %fs
	movw	%ax, %gs
	movw	%ax, %ss
	movl	$STACK32, %esp
	cld

	call	serial_init
	movl	$msg_pm, %esi
	call	serial_puts

	/* Kernel sector count patched into stage 2 by tools/mkimage.py. */
	movl	KERNEL_COUNT, %ebp
	testl	%ebp, %ebp
	jz	panic_nokernel
	movl	$KERNEL_LBA, %ebx
	movl	$KERNEL_DEST, %edi
	call	ata_read

	movl	$msg_ok, %esi
	call	serial_puts
	movl	$MMAP_COUNT, %ebx
	ljmp	$0x08, $0x00100000

/* ------------------------------------------------------------- ATA PIO */
/* EBP sectors remaining, EBX current LBA, EDI destination. */

ata_read:
	testl	%ebp, %ebp
	jz	9f
	movl	%ebp, %esi
	cmpl	$64, %esi
	jbe	1f
	movl	$64, %esi
1:
	/* select master, LBA, high nibble */
	movl	%ebx, %eax
	shrl	$24, %eax
	andl	$0x0f, %eax
	orl	$0xe0, %eax
	movw	$0x1f6, %dx
	outb	%al, %dx
	/* sector count */
	movw	$0x1f2, %dx
	movl	%esi, %eax
	outb	%al, %dx
	/* LBA low, mid, high */
	movw	$0x1f3, %dx
	movl	%ebx, %eax
	outb	%al, %dx
	movw	$0x1f4, %dx
	movl	%ebx, %eax
	shrl	$8, %eax
	outb	%al, %dx
	movw	$0x1f5, %dx
	movl	%ebx, %eax
	shrl	$16, %eax
	outb	%al, %dx
	/* READ SECTORS */
	movw	$0x1f7, %dx
	movb	$0x20, %al
	outb	%al, %dx

2:
	call	ata_wait_ready
	jc	ata_error
	movw	$0x1f0, %dx
	movl	$256, %ecx
	rep	insw
	incl	%ebx
	decl	%esi
	jz	3f
	decl	%ebp
	jmp	2b
3:
	decl	%ebp
	jmp	ata_read
9:
	ret

/* Wait for BSY=0 and DRQ=1.  CF set on timeout or error. */
ata_wait_ready:
	pushl	%ecx
	pushl	%eax
	movl	$4000000, %ecx
1:
	movw	$0x1f7, %dx
	inb	%dx, %al
	testb	$0x80, %al		/* BSY */
	jnz	2f
	testb	$0x08, %al		/* DRQ */
	jnz	3f
	testb	$0x01, %al		/* ERR */
	jnz	4f
2:
	decl	%ecx
	jnz	1b
4:
	stc
	jmp	5f
3:
	clc
5:
	popl	%eax
	popl	%ecx
	ret

ata_error:
	movl	$msg_ata, %esi
	call	serial_puts
1:	hlt
	jmp	1b

panic_nokernel:
	movl	$msg_nokernel, %esi
	call	serial_puts
1:	hlt
	jmp	1b

/* ------------------------------------------------------------- serial */
serial_init:
	movw	$0x3f9, %dx
	xorl	%eax, %eax
	outb	%al, %dx
	movw	$0x3fb, %dx
	movb	$0x80, %al		/* DLAB */
	outb	%al, %dx
	movw	$0x3f8, %dx
	movb	$0x01, %al		/* divisor 1 = 115200 */
	outb	%al, %dx
	movw	$0x3f9, %dx
	xorl	%eax, %eax
	outb	%al, %dx
	movw	$0x3fb, %dx
	movb	$0x03, %al		/* 8N1 */
	outb	%al, %dx
	movw	$0x3fa, %dx
	movb	$0xc7, %al		/* FIFO */
	outb	%al, %dx
	movw	$0x3fc, %dx
	movb	$0x0b, %al
	outb	%al, %dx
	ret

serial_puts:
	lodsb
	testb	%al, %al
	jz	9f
	movb	%al, %bl
	movw	$0x3fd, %dx
1:
	inb	%dx, %al
	testb	$0x20, %al
	jz	1b
	movw	$0x3f8, %dx
	movb	%bl, %al
	outb	%al, %dx
	jmp	serial_puts
9:	ret

/* Kernel sector count lives here (patched by tools/mkimage.py). */
.org	0x0f00
	.long	0

.align	8
gdt:
	.quad	0
	.quad	0x00cf9a000000ffff	/* 0x08: 32-bit code, flat 4 GiB */
	.quad	0x00cf92000000ffff	/* 0x10: 32-bit data, flat 4 GiB */
gdt_end:

gdt_desc:
	.word	gdt_end - gdt - 1
	.long	gdt

msg_pm:		.asciz "Bufali: stage2 - protected mode, loading kernel\n"
msg_ok:		.asciz "Bufali: kernel loaded, jumping to 0xC0100000\n"
msg_ata:	.asciz "Bufali: FATAL - ATA read error\n"
msg_nokernel:	.asciz "Bufali: FATAL - kernel size is zero\n"
msg_fail:	.asciz "Bufali: FATAL - E820 failed\r\n"

/*
 * Bufali — boot/stage1 (MBR)
 *
 * The BIOS loads this sector at 0x7C00.  We do as little as possible here:
 * print a banner, load stage 2 (16 sectors starting at LBA 1) to 0x1000:0000
 * and jump to it.  Keeping stage 1 tiny means less to debug in real mode.
 */
.code16
.section .text
.globl _start

#define STAGE2_ADDR  0x7e00
#define STAGE2_SECTORS 8

_start:
	cli
	movb	$0x31, %al
	outb	%al, $0xe9
	xorw	%ax, %ax
	movw	%ax, %ds
	movw	%ax, %es
	movw	%ax, %ss
	movw	$0x7c00, %sp
	sti
	cld

	/* Remember which drive we booted from for stage 2. */
	movb	%dl, 0x500

	movw	$msg_boot, %si
	call	puts

	/* Load stage 2 at 0x0000:0x7e00 (keeps all its addresses < 64 KiB so
	 * 16-bit relocations work and CS=0 stays valid in protected mode). */
	xorw	%ax, %ax
	movw	%ax, %es
	movw	$STAGE2_ADDR, %bx
	movw	$STAGE2_SECTORS, %cx
	call	disk_read
	jc	boot_fail
	movb	$0x32, %al
	outb	%al, $0xe9
	ljmp	$0x0000, $STAGE2_ADDR

	movb	$0x33, %al
	outb	%al, $0xe9
	ljmp	$0x0000, $STAGE2_ADDR
boot_fail:
	movw	$msg_err, %si
	call	puts
1:	hlt
	jmp	1b

/* print NUL terminated string at DS:SI */
puts:
	lodsb
	testb	%al, %al
	jz	2f
	movb	$0x0e, %ah		/* BIOS teletype */
	movw	$0x0007, %bx
	int	$0x10
	jmp	puts
2:	ret

/*
 * disk_read: read CX sectors starting at LBA stored in DAP into ES:BX.
 * Clobbers AX, SI, DL.  Returns CF set on failure.
 */
disk_read:
	movw	%cx, dap_count
	movw	%bx, dap_off
	movw	%es, dap_seg
	movw	$dap, %si
	movb	0x500, %dl
	movb	$0x42, %ah
	int	$0x13
	ret

.align 4
dap:
	.byte	0x10		/* size of DAP */
	.byte	0
dap_count:
	.word	0
dap_off:
	.word	0
dap_seg:
	.word	0
dap_lba:
	.long	1		/* stage 2 lives right after the MBR */
	.long	0

msg_boot:	.asciz "Bufali: Booting Bufali/ix (stage1)\r\n"
msg_err:	.asciz "Bufali: FATAL - disk read failed\r\n"

/* Keep the boot sector at exactly 512 bytes and add the magic.  The size
 * check lives in tools/mkimage.py, which rejects anything but 512 bytes. */
.org	510
.word	0xaa55

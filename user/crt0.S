/*
 * Bufali — userland crt0.
 *
 * The kernel enters here with the stack holding argc, argv[], NULL, envp[],
 * NULL.  We call main(argc, argv, envp) and exit with its return value.
 */
.code32
.section .text
.globl _start
_start:
	xorl	%ebp, %ebp
	popl	%eax		/* argc */
	movl	%esp, %ebx	/* argv */
	leal	4(%ebx,%eax,4), %ecx	/* envp = &argv[argc + 1] */
	movl	%ecx, environ
	pushl	%ecx
	pushl	%ebx
	pushl	%eax
	call	main
	addl	$12, %esp
	pushl	%eax
	call	exit
1:	hlt
	jmp	1b

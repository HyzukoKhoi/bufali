/* Bufali kernel — higher half at 0xC0100000, loaded at physical 0x00100000. */
OUTPUT_FORMAT("elf32-i386")
ENTRY(kernel_entry)
SECTIONS
{
	/* Physical trampoline: boot loader loads this at 1 MiB. */
	. = 0x00100000;
	.boot : {
		__boot_start = .;
		KEEP(*(.boot))
		__boot_end = .;
	}

	/* Everything else is linked into the kernel half. */
	. += 0xC0000000;

	.text ALIGN(4096) : AT(ADDR(.text) - 0xC0000000)
	{
		__kernel_start = .;
		*(.text*)
	}
	.rodata ALIGN(4096) : AT(ADDR(.rodata) - 0xC0000000)
	{
		*(.rodata*)
	}
	.data ALIGN(4096) : AT(ADDR(.data) - 0xC0000000)
	{
		*(.data*)
	}
	.initramfs ALIGN(4096) : AT(ADDR(.initramfs) - 0xC0000000)
	{
		__initramfs_start = .;
		*(.initramfs)
		__initramfs_end = .;
	}
	.bss ALIGN(4096) : AT(ADDR(.bss) - 0xC0000000)
	{
		__bss_start = .;
		*(COMMON)
		*(.bss*)
		. = ALIGN(4096);
		__bss_end = .;
	}

	__kernel_end = .;
	__kernel_end_phys = __kernel_end - 0xC0000000;

	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}

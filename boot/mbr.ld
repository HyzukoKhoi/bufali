OUTPUT_FORMAT("elf32-i386")
ENTRY(_start)
SECTIONS
{
	. = 0x7c00;
	.text : { *(.text) }
	.data : { *(.data) *(.rodata) }
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}

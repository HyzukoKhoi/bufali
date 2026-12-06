OUTPUT_FORMAT("elf32-i386")
ENTRY(_start2)
SECTIONS
{
	. = 0x7e00;
	.text : { *(.text) }
	.data : { *(.data) *(.rodata) }
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}

/*
 * Bufali — kernel main.
 *
 * "Make computer users both professional and happy."
 */
#include "console.h"
#include "dev.h"
#include "io.h"
#include "mm.h"
#include "string.h"
#include "task.h"
#include "vfs.h"
#include "x86.h"

void serial_input_init(void);

static void banner(void)
{
	console_clear();
	console_write("\033[96m", 5);
	console_write("  ____              _ _ \n", 24);
	console_write(" | __ ) _   _ / _f | | |\n", 24);
	console_write(" |  _ \\| | | | |_  | | |\n", 24);
	console_write(" | |_) | |_| |  _| | | |\n", 24);
	console_write(" |____/ \\__,_|_|   |_|_|\n", 24);
	console_write("\033[0m", 4);
	kprintf("  Bufali %s — a Unix-like kernel written from scratch\n",
		BUFALI_VERSION);
	kprintf("  \"professional and happy\"\n\n");
}

static void make_dirs(void)
{
	const char *dirs[] = {"/dev", "/proc", "/tmp", "/home",
			      "/home/root", "/bin", "/sbin", "/etc",
			      "/disk"};
	for (unsigned i = 0; i < ARRAY_SIZE(dirs); i++)
		vfs_mkdir_p(dirs[i], 0755);
}

void kmain(u32 mmap_phys)
{
	serial_init();
	banner();

	kprintf("bufali: booting on %s\n", BUFALI_MACHINE);

	gdt_init();
	idt_init();
	pic_init();
	kprintf("cpu: GDT, IDT, TSS and PIC ready (ring 0 + ring 3)\n");

	pmm_init(mmap_phys);
	heap_init();
	vmm_init();

	tty_init();
	pit_init(100);
	keyboard_init();
	serial_input_init();

	vfs_init();
	if (ramfs_init() != 0)
		panic("cannot initialise root filesystem");
	make_dirs();

	ata_init();
	pci_init();

	if (devfs_init() != 0)
		panic("cannot mount /dev");
	if (vfs_mount("/proc", &procfs_type, "proc") != 0)
		panic("cannot mount /proc");
	if (vfs_mount("/disk", &bufs_type, "ata0") != 0)
		kprintf("bufs: no BufaliFS image on disk, /disk is empty\n");

	initramfs_unpack();

	task_init();

	kprintf("\nbufali: starting init\n");
	interrupts_enable();

	char *argv[] = {"/sbin/init", NULL};
	char *envp[] = {"HOME=/", "PATH=/bin:/sbin", "USER=root",
			"SHELL=/bin/sh", "TERM=bufali", NULL};
	pid_t init = task_spawn("/sbin/init", argv, envp);
	if (init < 0) {
		panic("cannot start /sbin/init (%d)", init);
	}
	tty_foreground(init);

	/* The boot context becomes the idle task. */
	for (;;) {
		__asm__ volatile("sti; hlt");
	}
}

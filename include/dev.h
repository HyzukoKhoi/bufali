#ifndef BUFALI_DEV_H
#define BUFALI_DEV_H

#include "types.h"

/* TTY / console input */
void tty_init(void);
void tty_input(char c);
ssize_t tty_read(char *buf, size_t n);
ssize_t tty_write(const char *buf, size_t n);
void *tty_wait_chan(void);
void tty_foreground(int fg);
int tty_is_fg(void);

/* ATA PIO */
int ata_init(void);
u32 ata_disk_size(void);
int ata_read(u32 lba, void *buf, u32 sectors);
int ata_write(u32 lba, const void *buf, u32 sectors);

/* PCI */
struct pci_device {
	u8 bus, slot, func;
	u16 vendor, device;
	u8 class, subclass, progif;
	u8 header_type;
} __attribute__((packed));

int pci_init(void);
int pci_count(void);
const struct pci_device *pci_device_at(int i);
u32 pci_read32(u8 bus, u8 slot, u8 func, u8 off);
int pci_find_class(u8 class, u8 subclass, struct pci_device *out);

/* initramfs */
int initramfs_unpack(void);
extern u8 __initramfs_start[], __initramfs_end[];

#endif

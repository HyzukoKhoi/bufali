/*
 * Bufali — ATA PIO driver for the primary master disk.
 *
 * Polled 28-bit LBA PIO.  It is not fast, but it is small, dependency free
 * and works on every PC with an IDE/SATA controller in legacy mode.
 */
#include "abi.h"
#include "console.h"
#include "dev.h"
#include "io.h"
#include "mm.h"
#include "string.h"

#define ATA_IO 0x1F0
#define ATA_CTRL 0x3F6

#define ATA_REG_DATA 0
#define ATA_REG_ERROR 1
#define ATA_REG_SECCOUNT 2
#define ATA_REG_LBA0 3
#define ATA_REG_LBA1 4
#define ATA_REG_LBA2 5
#define ATA_REG_DRIVE 6
#define ATA_REG_STATUS 7
#define ATA_REG_COMMAND 7

#define ATA_SR_BSY 0x80
#define ATA_SR_DRDY 0x40
#define ATA_SR_DF 0x20
#define ATA_SR_DRQ 0x08
#define ATA_SR_ERR 0x01

static u32 disk_sectors;
static char model[41];
static int present;

static int ata_wait(int want_drq)
{
	for (u32 i = 0; i < 10000000; i++) {
		u8 st = inb(ATA_IO + ATA_REG_STATUS);
		if (st & ATA_SR_BSY)
			continue;
		if (st & (ATA_SR_ERR | ATA_SR_DF))
			return -EIO;
		if (!want_drq)
			return 0;
		if (st & ATA_SR_DRQ)
			return 0;
	}
	return -EIO;
}

static int ata_select(u32 lba, u32 count)
{
	if (count > 128)
		count = 128;
	if (ata_wait(0))
		return -EIO;
	outb(ATA_CTRL, 0x00); /* interrupts disabled, we poll */
	outb(ATA_IO + ATA_REG_DRIVE,
	     0xE0 | ((lba >> 24) & 0x0F));
	outb(ATA_IO + ATA_REG_SECCOUNT, (u8)count);
	outb(ATA_IO + ATA_REG_LBA0, (u8)lba);
	outb(ATA_IO + ATA_REG_LBA1, (u8)(lba >> 8));
	outb(ATA_IO + ATA_REG_LBA2, (u8)(lba >> 16));
	return 0;
}

int ata_read(u32 lba, void *buf, u32 sectors)
{
	if (!present)
		return -ENODEV;
	u8 *p = buf;
	while (sectors) {
		u32 chunk = sectors > 128 ? 128 : sectors;
		if (ata_select(lba, chunk))
			return -EIO;
		outb(ATA_IO + ATA_REG_COMMAND, 0x20);
		for (u32 s = 0; s < chunk; s++) {
			if (ata_wait(1))
				return -EIO;
			__asm__ volatile(
			    "movw $0x10, %%ax\n"
			    "movw %%ax, %%es\n"
			    "rep insw\n"
			    :
			    : "D"(p), "d"((u16)(ATA_IO + ATA_REG_DATA)),
			      "c"(256)
			    : "eax", "memory");
			p += 512;
		}
		lba += chunk;
		sectors -= chunk;
	}
	return 0;
}

int ata_write(u32 lba, const void *buf, u32 sectors)
{
	if (!present)
		return -ENODEV;
	const u8 *p = buf;
	while (sectors) {
		u32 chunk = sectors > 128 ? 128 : sectors;
		if (ata_select(lba, chunk))
			return -EIO;
		outb(ATA_IO + ATA_REG_COMMAND, 0x30);
		for (u32 s = 0; s < chunk; s++) {
			if (ata_wait(1))
				return -EIO;
			__asm__ volatile(
			    "movw $0x10, %%ax\n"
			    "movw %%ax, %%es\n"
			    "rep outsw\n"
			    :
			    : "S"(p), "d"((u16)(ATA_IO + ATA_REG_DATA)),
			      "c"(256)
			    : "eax", "memory");
			p += 512;
		}
		if (ata_wait(0))
			return -EIO;
		outb(ATA_IO + ATA_REG_COMMAND, 0xE7); /* flush cache */
		if (ata_wait(0))
			return -EIO;
		lba += chunk;
		sectors -= chunk;
	}
	return 0;
}

int ata_init(void)
{
	present = 0;
	disk_sectors = 0;
	model[0] = 0;

	outb(ATA_CTRL, 0x00);
	if (ata_wait(0))
		return -1;
	outb(ATA_IO + ATA_REG_DRIVE, 0xA0);
	u8 cl = inb(ATA_IO + ATA_REG_LBA1);
	u8 ch = inb(ATA_IO + ATA_REG_LBA2);
	if (cl == 0xFF && ch == 0xFF)
		return -1;

	outb(ATA_IO + ATA_REG_SECCOUNT, 0);
	outb(ATA_IO + ATA_REG_LBA0, 0);
	outb(ATA_IO + ATA_REG_LBA1, 0);
	outb(ATA_IO + ATA_REG_LBA2, 0);
	outb(ATA_IO + ATA_REG_COMMAND, 0xEC); /* IDENTIFY */
	if (ata_wait(1))
		return -1;

	u16 id[256];
	__asm__ volatile(
	    "movw $0x10, %%ax\n"
	    "movw %%ax, %%es\n"
	    "rep insw\n"
	    :
	    : "D"(id), "d"((u16)(ATA_IO + ATA_REG_DATA)), "c"(256)
	    : "eax", "memory");

	for (int i = 0; i < 20; i++) {
		model[i * 2] = (char)(id[27 + i] >> 8);
		model[i * 2 + 1] = (char)(id[27 + i] & 0xFF);
	}
	model[40] = 0;
	for (int i = 39; i >= 0 && model[i] == ' '; i--)
		model[i] = 0;

	disk_sectors = (u32)id[60] | ((u32)id[61] << 16);
	if (!disk_sectors)
		return -1;
	present = 1;
	kprintf("ata: %s, %u sectors (%u KiB)\n", model, disk_sectors,
		disk_sectors / 2);
	return 0;
}

u32 ata_disk_size(void)
{
	return disk_sectors;
}

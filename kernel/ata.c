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

/*
 * Wait until the drive is idle: BSY clear and no pending PIO data.  A
 * completed transfer may still report DRQ for a few hundred nanoseconds, and
 * issuing a command in that window is silently dropped by the drive, so every
 * new command goes through here first.
 */
static u16 ata_drain[256];

static void ata_drain_sector(void)
{
	__asm__ volatile(
	    "movw $0x10, %%ax\n"
	    "movw %%ax, %%es\n"
	    "rep insw\n"
	    :
	    : "D"(ata_drain), "d"((u16)(ATA_IO + ATA_REG_DATA)), "c"(256)
	    : "eax", "memory");
}

/*
 * Wait until the drive is idle: BSY clear and no pending PIO data.  A finished
 * transfer can still report DRQ for a short while, and a command issued in
 * that window is silently dropped, so every command starts here.
 */
static int ata_wait_idle(void)
{
	for (int round = 0; round < 8; round++) {
		u8 st = 0;
		for (u32 i = 0; i < 200000; i++) {
			st = inb(ATA_IO + ATA_REG_STATUS);
			inb(ATA_CTRL);
			if (!(st & (ATA_SR_BSY | ATA_SR_DRQ)))
				return 0;
			if (st & (ATA_SR_ERR | ATA_SR_DF))
				return -EIO;
		}
		if (!(st & ATA_SR_DRQ))
			return -EIO;
		ata_drain_sector(); /* discard leftover PIO data */
	}
	return -EIO;
}

static int ata_command(u32 lba, u32 count, u8 cmd)
{
	if (ata_wait_idle())
		return -EIO;
	outb(ATA_CTRL, 0x00); /* interrupts disabled, we poll */
	outb(ATA_IO + ATA_REG_DRIVE, 0xE0 | ((lba >> 24) & 0x0F));
	inb(ATA_CTRL);
	inb(ATA_CTRL);
	inb(ATA_CTRL);
	inb(ATA_CTRL);
	outb(ATA_IO + ATA_REG_SECCOUNT, (u8)count);
	outb(ATA_IO + ATA_REG_LBA0, (u8)lba);
	outb(ATA_IO + ATA_REG_LBA1, (u8)(lba >> 8));
	outb(ATA_IO + ATA_REG_LBA2, (u8)(lba >> 16));
	outb(ATA_IO + ATA_REG_COMMAND, cmd);
	return 0;
}

/*
 * One command per sector: the READ/WRITE SECTORS state machine on emulated and
 * real drives is easier to get right this way, and the cost is irrelevant for
 * the small files this kernel handles.
 */
int ata_read(u32 lba, void *buf, u32 sectors)
{
	if (!present)
		return -ENODEV;
	u8 *p = buf;
	for (u32 s = 0; s < sectors; s++) {
		if (ata_command(lba + s, 1, 0x20))
			return -EIO;
		if (ata_wait(1))
			return -EIO;
		__asm__ volatile(
		    "movw $0x10, %%ax\n"
		    "movw %%ax, %%es\n"
		    "rep insw\n"
		    :
		    : "D"(p), "d"((u16)(ATA_IO + ATA_REG_DATA)), "c"(256)
		    : "eax", "memory");
		p += 512;
		if (ata_wait_idle())
			return -EIO;
	}
	return 0;
}

int ata_write(u32 lba, const void *buf, u32 sectors)
{
	if (!present)
		return -ENODEV;
	const u8 *p = buf;
	for (u32 s = 0; s < sectors; s++) {
		if (ata_command(lba + s, 1, 0x30))
			return -EIO;
		if (ata_wait(1))
			return -EIO;
		__asm__ volatile(
		    "movw $0x10, %%ax\n"
		    "movw %%ax, %%es\n"
		    "rep outsw\n"
		    :
		    : "S"(p), "d"((u16)(ATA_IO + ATA_REG_DATA)), "c"(256)
		    : "eax", "memory");
		p += 512;
		if (ata_wait_idle())
			return -EIO;
	}
	if (ata_command(lba, 1, 0xE7)) /* flush cache */
		return -EIO;
	if (ata_wait_idle())
		return -EIO;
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

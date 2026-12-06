/*
 * Bufali — PCI configuration space access and enumeration.
 */
#include "abi.h"
#include "console.h"
#include "dev.h"
#include "io.h"

#define PCI_CONFIG_ADDRESS 0xCF8
#define PCI_CONFIG_DATA 0xCFC
#define MAX_PCI_DEVICES 48

static struct pci_device devices[MAX_PCI_DEVICES];
static int ndevices;

u32 pci_read32(u8 bus, u8 slot, u8 func, u8 off)
{
	u32 address = 0x80000000u | ((u32)bus << 16) | ((u32)slot << 11) |
		      ((u32)func << 8) | (off & 0xFC);
	outl(PCI_CONFIG_ADDRESS, address);
	return inl(PCI_CONFIG_DATA);
}

static void pci_write32(u8 bus, u8 slot, u8 func, u8 off, u32 val)
{
	u32 address = 0x80000000u | ((u32)bus << 16) | ((u32)slot << 11) |
		      ((u32)func << 8) | (off & 0xFC);
	outl(PCI_CONFIG_ADDRESS, address);
	outl(PCI_CONFIG_DATA, val);
}

int pci_init(void)
{
	ndevices = 0;
	for (int bus = 0; bus < 8; bus++) {
		for (int slot = 0; slot < 32; slot++) {
			for (int func = 0; func < 8; func++) {
				u32 id = pci_read32((u8)bus, (u8)slot,
						    (u8)func, 0);
				u16 vendor = (u16)(id & 0xFFFF);
				if (vendor == 0xFFFF)
					continue;
				if (ndevices >= MAX_PCI_DEVICES)
					return 0;
				struct pci_device *d = &devices[ndevices++];
				d->bus = (u8)bus;
				d->slot = (u8)slot;
				d->func = (u8)func;
				d->vendor = vendor;
				d->device = (u16)(id >> 16);
				u32 cls = pci_read32((u8)bus, (u8)slot,
						     (u8)func, 0x08);
				d->progif = (u8)(cls >> 8);
				d->subclass = (u8)(cls >> 16);
				d->class = (u8)(cls >> 24);
				u32 ht = pci_read32((u8)bus, (u8)slot,
						    (u8)func, 0x0C);
				d->header_type = (u8)(ht >> 16);
				if (func == 0 && !(d->header_type & 0x80))
					break; /* single function device */
			}
		}
	}
	kprintf("pci: %d device(s)\n", ndevices);
	for (int i = 0; i < ndevices; i++) {
		struct pci_device *d = &devices[i];
		kprintf("  %02x:%02x.%x %04x:%04x class %02x:%02x\n", d->bus,
			d->slot, d->func, d->vendor, d->device, d->class,
			d->subclass);
	}
	return ndevices;
}

int pci_count(void)
{
	return ndevices;
}

const struct pci_device *pci_device_at(int i)
{
	if (i < 0 || i >= ndevices)
		return 0;
	return &devices[i];
}

int pci_find_class(u8 class, u8 subclass, struct pci_device *out)
{
	for (int i = 0; i < ndevices; i++) {
		if (devices[i].class == class &&
		    devices[i].subclass == subclass) {
			if (out)
				*out = devices[i];
			return 0;
		}
	}
	return -1;
}

void pci_enable_bus_master(u8 bus, u8 slot, u8 func)
{
	u32 cmd = pci_read32(bus, slot, func, 0x04);
	cmd |= 0x00000007; /* I/O, memory, bus master */
	pci_write32(bus, slot, func, 0x04, cmd);
}

# Bufali — build system
#
#   make          build build/bufali.img (bootable raw disk image)
#   make run      boot the image in QEMU with a serial console
#   make clean
#
# The toolchain is plain gcc/ld in 32-bit mode.  No cross-compiler needed.

BUILD     := build
CC        := gcc
LD        := ld
OBJCOPY   := objcopy

CFLAGS    := -m32 -std=gnu11 -ffreestanding -fno-builtin -fno-pic -fno-pie \
             -fno-stack-protector -fno-asynchronous-unwind-tables \
             -fno-unwind-tables -fno-omit-frame-pointer \
             -mno-80387 -mno-mmx -mno-sse -mno-sse2 \
             -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare \
             -O2 -g -Iinclude -Ikernel -MMD -MP
ASFLAGS   := -m32 -g -Iinclude -Ikernel
LDFLAGS   := -m elf_i386 -nostdlib -static -T kernel/link.ld --build-id=none

USER_CFLAGS := -m32 -std=gnu11 -ffreestanding -fno-builtin -fno-pic -fno-pie \
               -fno-stack-protector -fno-asynchronous-unwind-tables \
               -fno-unwind-tables -mno-sse -mno-sse2 -mno-mmx -mno-80387 \
               -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare \
               -O2 -g -Iinclude -Iuser -MMD -MP
USER_LDFLAGS := -m elf_i386 -nostdlib -static -s -T user/user.ld --build-id=none

KERNEL_C  := $(wildcard kernel/*.c kernel/*/*.c)
KERNEL_S  := $(wildcard kernel/*.S kernel/*/*.S)
KOBJS     := $(patsubst %.c,$(BUILD)/%.o,$(KERNEL_C)) \
             $(patsubst %.S,$(BUILD)/%.o,$(KERNEL_S))

PROGS     := sh ls cat echo mkdir rm touch pwd ps kill sleep uname uptime \
             free mount dmesg clear wc grep head tail chmod pci selftest
USER_BINS := $(addprefix $(BUILD)/user/bin/,$(PROGS))

.PHONY: all run clean

all: $(BUILD)/bufali.img

# --------------------------------------------------------------- kernel
$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: %.S
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c $< -o $@

$(BUILD)/mbr.bin: boot/mbr.S boot/mbr.ld
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c boot/mbr.S -o $(BUILD)/mbr.o
	$(LD) -m elf_i386 -T boot/mbr.ld --oformat binary -o $@ $(BUILD)/mbr.o

$(BUILD)/stage2.bin: boot/stage2.S boot/stage2.ld $(BUILD)/kernel.bin
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c boot/stage2.S -o $(BUILD)/stage2.o
	$(LD) -m elf_i386 -T boot/stage2.ld --oformat binary -o $@ $(BUILD)/stage2.o

$(BUILD)/kernel/initramfs_blob.o: $(BUILD)/initramfs.cpio

$(BUILD)/kernel.elf: $(KOBJS) kernel/link.ld
	@mkdir -p $(dir $@)
	$(LD) $(LDFLAGS) -o $@ $(KOBJS)

$(BUILD)/kernel.bin: $(BUILD)/kernel.elf
	$(OBJCOPY) -O binary $< $@

$(BUILD)/fs.img: tools/mkfs.py
	@mkdir -p $(dir $@)
	python3 tools/mkfs.py $@

$(BUILD)/bufali.img: $(BUILD)/mbr.bin $(BUILD)/stage2.bin $(BUILD)/kernel.bin \
                     $(BUILD)/fs.img tools/mkimage.py
	python3 tools/mkimage.py $(BUILD)/mbr.bin $(BUILD)/stage2.bin \
		$(BUILD)/kernel.bin $(BUILD)/fs.img $@

# --------------------------------------------------------------- userland
$(BUILD)/user/bin/%.o: user/bin/%.c
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(BUILD)/user/crt0.o: user/crt0.S
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(BUILD)/user/libc.o: user/libc.c user/libc.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(BUILD)/user/bin/%: $(BUILD)/user/bin/%.o $(BUILD)/user/crt0.o \
                     $(BUILD)/user/libc.o user/user.ld
	@mkdir -p $(dir $@)
	$(LD) $(USER_LDFLAGS) -o $@ $(BUILD)/user/crt0.o $< $(BUILD)/user/libc.o

$(BUILD)/initramfs.cpio: $(USER_BINS) $(BUILD)/user/bin/init tools/mkcpio.py
	@rm -rf $(BUILD)/root
	@mkdir -p $(BUILD)/root/bin $(BUILD)/root/sbin $(BUILD)/root/etc \
	          $(BUILD)/root/home/root $(BUILD)/root/tmp
	@cp $(BUILD)/user/bin/init $(BUILD)/root/sbin/init
	@for p in $(PROGS); do cp $(BUILD)/user/bin/$$p $(BUILD)/root/bin/$$p; done
	@printf 'Bufali/ix — professional and happy.\n' > $(BUILD)/root/etc/motd
	python3 tools/mkcpio.py $@ $(BUILD)/root

# ------------------------------------------------------------------- run
QEMU := ./tools/qemu.sh

run: $(BUILD)/bufali.img
	$(QEMU) -m 256M -nic none -drive format=raw,file=$(BUILD)/bufali.img \
		-serial stdio -display none -no-reboot -no-shutdown

clean:
	rm -rf $(BUILD)

-include $(KOBJS:.o=.d)

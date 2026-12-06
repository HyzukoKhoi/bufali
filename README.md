# Bufali

**Bufali** la mot he dieu hanh ho Unix duoc viet **tu dau bang C va assembly i386** — khong dua tren ma nguon Linux, khong dung bootloader cua nguoi khac. Toan bo chuoi khoi dong, nhan, he thong tap tin, bo cap phat bo nho, bo dinh thoi, driver va userland deu nam trong kho luu tru nay.

> "Lam cho nguoi dung may tinh vua chuyen nghiep vua hanh phuc."

## Tinh nang

- Bootloader rieng (MBR stage1 + stage2, ATA PIO), vao protected mode 32-bit
- Kernel higher-half `0xC0100000`, direct map 256 MiB, paging rieng tung process
- Ring 3 that, syscall `int $0x80` voi ABI rieng (khong dung so syscall Linux)
- Scheduler round-robin, PIT 100 Hz, `fork`/`execve`/`waitpid`/`exit`, signal, pipe, `dup2`
- VFS inode/superblock: ramfs (goc), devfs (`/dev`), procfs (`/proc`), pipe
- Driver: ATA PIO, PS/2 keyboard, serial 16550, PCI, VGA text + ANSI
- initramfs newc cpio, toan bo userland tinh
- 24 chuong trinh userland, shell co pipe / redirect / background jobs
- `selftest`: 20 phep kiem tra trong khong gian nguoi dung (20/20 PASS)

## Build & chay

```sh
make                 # tao build/bufali.img
make run             # khoi dong trong QEMU
```

Yeu cau: gcc/ld 32-bit (gcc-multilib), python3, qemu-system-i386.

## Cau truc

```
boot/     stage1 (MBR), stage2, linker scripts
kernel/   mm, sched, vfs, drivers, syscall, trap, console
include/  header dung chung (abi.h, vfs.h, task.h, mm.h, x86.h, ...)
user/     crt0, libc rieng, /bin programs
tools/    mkcpio.py, mkimage.py, qemu.sh
```

## Syscall ABI

`eax` = so hieu, `ebx ecx edx esi edi ebp` = tham so 1..6, ket qua trong `eax` (am la -errno).
Bang day du nam trong `include/abi.h`.

## Giay phep

MIT. Xem `LICENSE`.

> Ban day du bang tieng Viet cua README dang duoc cap nhat.

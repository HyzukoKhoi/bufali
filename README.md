# Bufali

**Bufali** la mot he dieu hanh ho Unix viet tu dau bang **C va assembly i386**: khong dua tren nhan Linux, khong dung bootloader cua nguoi khac. Bootloader (MBR + stage2), nhan, VFS, bo cap phat bo nho, scheduler, driver va toan bo userland deu nam trong kho nay.

> *"Lam cho nguoi dung may tinh vua chuyen nghiep vua hanh phuc."*

## Da chay duoc

- Bootloader rieng: stage1 512 B + stage2 dung ATA PIO nap nhan, vao protected mode 32-bit
- Kernel higher-half `0xC0100000`, direct map 256 MiB, page directory rieng cho tung process
- Ring 3 that, syscall `int $0x80` voi ABI rieng (khong dung so syscall Linux)
- Scheduler round-robin + PIT 100 Hz; `fork` / `execve` / `waitpid` / `exit`
- Signal (`kill`, handler, SIGCHLD), pipe, `dup` / `dup2`, job control co ban
- VFS inode/superblock: ramfs (goc), devfs (`/dev`), procfs (`/proc`), pipe
- Driver: ATA PIO, PS/2 keyboard, serial 16550, PCI, VGA text + ANSI
- initramfs newc cpio; toan bo userland tinh, libc viet rieng
- 24 chuong trinh: sh, init, ls, cat, grep, wc, ps, mount, selftest, ...
- `selftest`: **20/20 PASS** (syscall, VFS, heap, pipe, fork/waitpid, procfs)

## Build

```sh
make        # -> build/bufali.img (~304 KB)
make run    # khoi dong trong QEMU
```

Yeu cau: `gcc`/`ld` 32-bit (`gcc-multilib`), `python3`, `qemu-system-i386` (hoac wrapper `tools/qemu.sh`).

## Cau truc

```
boot/     stage1 (MBR), stage2, linker scripts
kernel/   mm, sched, vfs, drivers, syscall, trap, console
include/  header dung chung (abi.h, vfs.h, task.h, mm.h, x86.h, ...)
user/     crt0, libc rieng, cac chuong trinh /bin
tools/    mkcpio.py, mkimage.py, qemu.sh
```

## Syscall ABI

`eax` = so hieu syscall, `ebx ecx edx esi edi ebp` = tham so 1..6, ket qua trong `eax` (am la `-errno`). Dinh nghia day du o `include/abi.h`.

## Giay phep

MIT, xem `LICENSE`.

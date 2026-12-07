# Bufali

**Bufali** is a Unix-like operating system written **from scratch in C and 32-bit x86 assembly**. It does not derive from the Linux kernel, does not use Linux code, and does not rely on a third-party bootloader. The boot chain, kernel, virtual file system, physical memory allocator, scheduler, device drivers and userland all live in this repository.

> *"Professional and happy."*

Bufali boots on QEMU and on i386-compatible PC hardware into 32-bit protected mode, enters **real ring 3**, and starts `init` → shell → the familiar Unix toolset (`ls`, `cat`, `grep`, `wc`, `ps`, `mount`, ...). It implements **fork/exec/waitpid, pipes, signals and basic job control**, a layered virtual file system (`ramfs` + `devfs` + `procfs`), a **writable on-disk filesystem (BufaliFS)** mounted at `/disk`, and a built-in self-test suite.

```
  ____              _ _
 | __ ) _   _ / _f | | |
 |  _ \| | | | |_  | | |
 | |_) | |_| |  _| | | |
 |____/ \__,_|_|   |_|_|
  Bufali 0.2.0 - a Unix-like kernel written from scratch
```

---

## 1. Features

### Kernel

| Component | Status | Notes |
|---|---|---|
| Custom bootloader (MBR + stage 2) | Yes | 512-byte stage 1; stage 2 loads the kernel through a hand-written ATA PIO driver - no BIOS disk services, no GRUB |
| 32-bit protected mode, GDT/IDT/TSS | Yes | Separate user code/data segments; TSS for ring 3 |
| Paging | Yes | Higher-half kernel at `0xC0100000`, 256 MiB direct map at `0xC0000000`, per-process page directory |
| Ring 3 + `int $0x80` syscalls | Yes | Custom ABI; syscall numbers are unrelated to Linux |
| Physical page allocator | Yes | Driven by the E820 memory map collected in stage 2 |
| Kernel heap (`kmalloc`, `kfree`, `kzalloc`, `krealloc`) | Yes | First-fit over 256 KiB chunks with block coalescing |
| Timer (PIT, 100 Hz) | Yes | Tick-based preemption, `sleep`, `uptime` |
| Scheduler | Yes | Round-robin; RUNNING/READY/BLOCKED/ZOMBIE states; wakeups by channel and by deadline |
| Processes: `fork`, `execve`, `waitpid`, `exit` | Yes | Copy-on-fork page copying; static ELF32 loaded at `0x08048000` |
| Signals | Yes | `SIGKILL`, `SIGTERM`, `SIGINT`, `SIGSEGV`, `SIGCHLD`, ...; user-defined handlers; `kill` |
| Pipes + `dup`/`dup2` | Yes | Blocking pipes with channel wakeups |
| VFS inodes and superblocks | Yes | `ramfs` (root), `devfs` (`/dev`), `procfs` (`/proc`), pipes |
| initramfs (newc cpio) | Yes | Unpacked by the kernel at boot; provides `/bin`, `/etc`, `/sbin` |
| On-disk filesystem (BufaliFS) | Yes | Writable, mounted at `/disk`; data, directory entries and metadata are written through to the ATA disk and survive a reboot |
| ATA PIO | Yes | Sector read/write; detects the QEMU HARDDISK |
| PS/2 keyboard | Yes | IRQ1, US layout, shift/caps lock |
| 16550 UART (COM1) | Yes | Console mirrored to VGA text and serial, ANSI escape handling |
| PCI | Yes | Bus 0 scan; reports vendor/device/class (`pci`) |
| TTY line discipline + job control | Yes | Canonical mode; single foreground process group |

### Userland

The userland is entirely **static** and links against a minimal home-grown libc (`user/libc.c`). No glibc, no dynamic linking.

- `/sbin/init` - first process (PID 1); mounts `/dev` and `/proc`, then runs the shell.
- `/bin/sh` - shell with **pipes (`|`), redirection (`>`, `<`, `>>`), background jobs (`&`)**, environment variables, `cd`, `export`, `unset` and `exit`.
- 23 additional programs in `/bin`: `ls cat echo mkdir rm touch pwd ps kill sleep uname uptime free mount dmesg clear wc grep head tail chmod pci selftest` (24 with `sh`).
- `selftest` - a userspace test suite covering syscalls, the VFS, the heap, pipes, fork/waitpid and procfs.

---

## 2. Architecture

### Memory map

```
0x00000000 - 0x000FFFFF   low memory (BIOS, VGA at 0xB8000, stage 1/2)
0x00100000 - ...          physical kernel, heap and page tables (dynamically allocated)
0xC0000000 - 0xCFFFFFFF   direct map of the low 256 MiB of physical memory
0xC0100000                virtual kernel base (higher half), entry point
0x08048000                default user ELF load address
0xBFFFFFFF                top of the 3 GiB user address space
```

### Boot sequence

1. **`boot/mbr.S`** - 512 bytes, loaded by the BIOS at `0x7C00`. Reads stage 2 to `0x7E00` with `int 0x13` and jumps to it.
2. **`boot/stage2.S`** - enables A20, collects the E820 memory map, enters 32-bit protected mode and loads the kernel to physical `0x00100000` with the hand-written **ATA PIO driver**, then jumps there with the memory-map pointer in `ebx`.
3. **`kernel/entry.S`** - builds the master page directory (one 4 MiB identity page for the trampoline plus the 256 MiB direct map at `0xC0000000`), enables PSE and paging, jumps to the higher-half entry at `0xC0100000`, zeroes `.bss`, sets up the kernel stack and calls `kmain(mmap_phys)`.
4. **`kernel/kmain.c`** - initializes serial/console -> GDT/IDT/PIC -> PMM -> heap -> paging -> TTY -> PIT -> keyboard -> `ramfs` root -> ATA -> PCI -> `devfs` and `procfs` -> initramfs -> scheduler, then spawns `/sbin/init`.

### Syscall ABI

Every system call is issued with `int $0x80`:

```
eax                            syscall number
ebx, ecx, edx, esi, edi, ebp   arguments 1..6
eax                            return value; negative values encode -errno
```

| # | Name | # | Name | # | Name |
|---|---|---|---|---|---|
| 0 | `exit` | 11 | `chdir` | 22 | `dup2` |
| 1 | `read` | 12 | `getcwd` | 23 | `sbrk` |
| 2 | `write` | 13 | `fork` | 24 | `sleep` |
| 3 | `open` | 14 | `execve` | 25 | `uptime` |
| 4 | `close` | 15 | `waitpid` | 26 | `uname` |
| 5 | `lseek` | 16 | `getpid` | 27 | `mount` |
| 6 | `stat` | 17 | `getppid` | 28 | `umount` |
| 7 | `fstat` | 18 | `kill` | 29 | `chmod` |
| 8 | `mkdir` | 19 | `signal` | 30 | `getuid` |
| 9 | `unlink` | 20 | `pipe` | 31 | `getgid` |
| 10 | `getdents` | 21 | `dup` | 32 | `setfg` |

The complete definitions - errno values, `open` flags, `struct stat`, `struct dirent` and `struct utsname` - are in [`include/abi.h`](include/abi.h), shared by the kernel and the userland.

### Repository layout

```
boot/        stage 1 (MBR), stage 2, linker scripts
kernel/      kernel: memory management, scheduler, VFS, drivers, syscalls, traps, console
include/     shared headers (abi.h, vfs.h, task.h, x86.h, mm.h, ...)
user/        crt0, the libc implementation, linker script and /bin programs
tools/       mkcpio.py, mkfs.py, mkimage.py, qemu.sh
```

### On-disk layout

```
LBA 0        stage 1 (MBR)
LBA 1..8     stage 2
LBA 9..      kernel flat binary
LBA 1024..   BufaliFS image (4 MiB)
```

The filesystem region starts at a fixed LBA, so the kernel can mount it without
any extra boot protocol. `tools/mkfs.py` generates an empty filesystem and
`tools/mkimage.py` appends it to the disk image.

---

## 3. Building

### Requirements

- `gcc`, `ld` and `objcopy` with **32-bit** support (on Debian/Ubuntu: `gcc-multilib`)
- `python3` (initramfs and disk image generation)
- `qemu-system-i386` or `qemu-system-x86_64` to run the system

No cross-compiler, no NASM and no GRUB are required.

```sh
make            # build build/bufali.img (bootable raw disk image)
make run        # boot the image in QEMU with a serial console
make clean
```

`make` compiles the kernel (`-m32 -ffreestanding`), compiles the whole userland, packs the root directory into a newc cpio initramfs with `tools/mkcpio.py`, and assembles stage 1 + stage 2 + kernel + initramfs into `build/bufali.img`.

Typical output sizes: `build/kernel.bin` ~305 KB, `build/fs.img` 4 MiB, `build/bufali.img` ~4.5 MiB.

### Running

With a system-wide QEMU installation:

```sh
qemu-system-i386 -m 256M -drive format=raw,file=build/bufali.img \
                 -serial stdio -display none -no-reboot
```

The repository also ships a wrapper, `tools/qemu.sh`, which prefers a bundled QEMU when no system installation is available:

```sh
tools/qemu.sh -m 256M -nic none -drive format=raw,file=build/bufali.img \
              -serial stdio -display none -no-reboot -no-shutdown
```

The console is mirrored to **both VGA text and COM1**. Press `Ctrl-A X` (or close QEMU) to exit.

---

## 4. Trying it out

```
root@bufali:/$ help
root@bufali:/$ ls /
root@bufali:/$ cat /proc/version
root@bufali:/$ mkdir /tmp/d
root@bufali:/$ echo hello > /tmp/d/note
root@bufali:/$ cat /tmp/d/note
root@bufali:/$ ls /bin | wc -l
root@bufali:/$ ls /bin | grep sh
root@bufali:/$ sleep 2 &
root@bufali:/$ ps
root@bufali:/$ kill <pid>
root@bufali:/$ mount
root@bufali:/$ mkdir /disk/docs
root@bufali:/$ echo hello > /disk/docs/note.txt
root@bufali:/$ cat /disk/docs/note.txt
root@bufali:/$ selftest
```

`selftest` runs 20 checks in userspace and reports the results:

```
  PASS  open(O_CREAT)        PASS  pipe                PASS  fork
  PASS  write                PASS  pipe write          PASS  waitpid returns child
  PASS  lseek                PASS  pipe read           PASS  child exit status
  PASS  read                 PASS  pipe data matches   PASS  open /proc/version
  PASS  file contents match  PASS  sbrk                PASS  read /proc/version
  PASS  fstat size           PASS  heap memory is readable/writable
  PASS  unlink               PASS  version mentions Bufali
  PASS  unlink removes file
----------------
20 passed, 0 failed
```

---

## 5. The on-disk filesystem (BufaliFS)

`/disk` is a real filesystem stored on the ATA disk. Unlike the RAM-backed root,
files created there survive a reboot. The filesystem is deliberately small:

- 4 KiB blocks, 1024 blocks per image, 512 inodes of 128 bytes
- inodes with 12 direct block pointers and one single-indirect block (files up to ~4 MiB)
- fixed 64-byte directory entries, a block bitmap and an inode bitmap
- every write is followed by an ATA cache flush, so no dirty data is left behind

Because `make` regenerates `build/fs.img`, a fresh image starts empty; to keep
data, boot the existing image without rebuilding (for example
`make run` on a previously built `build/bufali.img`).

---

## 6. Deliberate differences from Linux

- **No Linux source code.** The bootloader, paging code, scheduler, VFS, ATA/PS2/serial/PCI drivers and libc are all original work.
- **Custom syscall numbers** - there is no binary compatibility with Linux.
- **No demand paging and no swap.** `fork` copies pages and `execve` loads a static ELF; shared objects (`.so`) are not supported.
- **Single CPU.** No SMP and no fine-grained locking; critical sections simply disable interrupts.
- **The root is RAM-backed.** The kernel unpacks the initramfs into `ramfs`, so changes outside `/disk` live in RAM and are lost on shutdown. Persistent storage is provided by BufaliFS on `/disk`.
- **No networking, USB, APIC/ACPI, or FPU/SSE for userland.**

---

## 7. Roadmap

- [x] Writable on-disk file system (BufaliFS)
- [ ] Move the root filesystem onto BufaliFS and grow it beyond a fixed 4 MiB image
- [ ] `mmap`, demand paging and copy-on-write `fork`
- [ ] Dynamic ELF support and an `ld.so` loader
- [ ] APIC/ACPI and SMP
- [ ] NIC driver and a minimal TCP/IP stack
- [ ] An `apt`-style package tool for Bufali
- [ ] Ports of real Unix tools (vim, gcc) - requiring a more complete libc

---

## 8. License

MIT - see [`LICENSE`](LICENSE).

Release history is in [`CHANGELOG.md`](CHANGELOG.md).

Bufali is an educational and hobby project whose goal is to show that a complete, readable and extensible Unix-like system can be written from scratch. Contributions of any kind - drivers, syscalls, userland programs, documentation - are welcome.

# Bufali

**Bufali** là một hệ điều hành họ Unix được viết **từ đầu bằng C và assembly i386** — không dựa trên mã nguồn Linux, không dùng nhân Linux, không dùng bootloader của người khác. Toàn bộ chuỗi khởi động, nhân, hệ thống tập tin, bộ cấp phát bộ nhớ, bộ định thời, driver và userland đều nằm trong kho lưu trữ này.

> **"Làm cho người dùng máy tính vừa chuyên nghiệp vừa hạnh phúc."**

Bufali chạy được trên QEMU (và phần cứng PC tương thích i386), khởi động vào chế độ bảo vệ 32-bit, vào được **ring 3** thật, chạy `init` → shell → các chương trình Unix quen thuộc (`ls`, `cat`, `grep`, `wc`, `ps`, `mount`, …), hỗ trợ **fork/exec/waitpid, pipe, signal, job control cơ bản**, hệ thống tập tin ảo nhiều tầng (ramfs + devfs + procfs) và một bộ kiểm thử tự động trong nhân (`selftest`).

```
  ____              _ _
 | __ ) _   _ / _f | | |
 |  _ \| | | | |_  | | |
 | |_) | |_| |  _| | | |
 |____/ \__,_|_|   |_|_|
  Bufali 0.1.0 — a Unix-like kernel written from scratch
```

---

## 1. Tính năng

### Nhân (kernel)

| Thành phần | Trạng thái | Ghi chú |
|---|---|---|
| Bootloader riêng (MBR + stage2) | ✅ | 512 B stage1, stage2 nạp nhân bằng ATA PIO tự viết, không dùng BIOS disk/GRUB |
| Chế độ bảo vệ 32-bit, GDT/IDT/TSS | ✅ | GDT có phân đoạn user code/data, TSS cho ring 3 |
| Phân trang (paging) | ✅ | Higher-half `0xC0100000`, direct map 256 MiB tại `0xC0000000`, page directory riêng cho từng process |
| Ring 3 + syscall `int $0x80` | ✅ | ABI riêng, không dùng số syscall Linux |
| Bộ cấp phát trang vật lý | ✅ | Đọc bản đồ bộ nhớ E820 từ stage2 |
| Heap nhân (`kmalloc`/`kfree`/`kzalloc`/`krealloc`) | ✅ | First-fit trên các chunk 256 KiB, có gộp khối |
| Bộ định thời (PIT 100 Hz) | ✅ | Tiếp quản (preemption) theo tick, `sleep`, `uptime` |
| Scheduler | ✅ | Round-robin, trạng thái RUNNING/READY/BLOCKED/ZOMBIE, wakeup theo channel và theo thời gian |
| Process: `fork`, `execve`, `waitpid`, `exit` | ✅ | Copy page khi fork, nạp ELF32 tĩnh tại `0x08048000` |
| Signal | ✅ | `SIGKILL`, `SIGTERM`, `SIGINT`, `SIGSEGV`, `SIGCHLD`, … handler tự định nghĩa, `kill` |
| Pipe + `dup`/`dup2` | ✅ | Pipe có blocking + đánh thức theo channel |
| VFS inode/superblock | ✅ | `ramfs` (gốc), `devfs` (`/dev`), `procfs` (`/proc`), pipe |
| initramfs (newc cpio) | ✅ | Nhân giải nén initramfs lúc khởi động, chứa toàn bộ `/bin`, `/etc`, `/sbin` |
| ATA PIO | ✅ | Đọc/ghi sector, phát hiện đĩa QEMU HARDDISK |
| PS/2 keyboard | ✅ | IRQ1, bàn phím US, shift/caps |
| Serial 16550 (COM1) | ✅ | Console song song VGA text + serial, ANSI escape |
| PCI | ✅ | Quét bus 0, liệt kê vendor/device/class (`pci`) |
| TTY canonical + job control | ✅ | Line discipline, foreground process group đơn giản |

### Userland

Toàn bộ userland là **tĩnh**, liên kết với một libc tối giản viết riêng (`user/libc.c`), không dùng glibc, không động.

- `/sbin/init` — process đầu tiên (PID 1), mount `/dev`, `/proc`, chạy shell
- `/bin/sh` — shell với **pipe `|`, chuyển hướng `>` `<` `>>`, chạy nền `&`**, biến môi trường, `cd`, `export`, `unset`, `exit`
- 24 chương trình: `ls cat echo mkdir rm touch pwd ps kill sleep uname uptime free mount dmesg clear wc grep head tail chmod pci selftest`
- `selftest` — bộ kiểm thử chạy trong không gian người dùng, kiểm tra syscall, VFS, heap, pipe, fork/waitpid, procfs

---

## 2. Kiến trúc

### Bản đồ bộ nhớ

```
0x00000000 - 0x000FFFFF   vùng thấp (BIOS, VGA 0xB8000, stage1/stage2)
0x00100000 - ...          nhân vật lý + heap + page table (được cấp phát động)
0xC0000000 - 0xCFFFFFFF   direct map 256 MiB vùng vật lý thấp
0xC0100000                nhân ảo (higher half), entry point
0x08048000                điểm nạp ELF user mặc định
0xBFFFFFFF                giới hạn không gian người dùng (3 GiB)
```

### Chuỗi khởi động

1. **`boot/mbr.S`** — 512 byte, được BIOS nạp tại `0x7C00`. Nạp stage2 vào `0x7E00` bằng `int 0x13` rồi nhảy tới đó.
2. **`boot/stage2.S`** — bật A20, đọc bản đồ E820, dùng **driver ATA PIO tự viết** để nạp nhân từ đĩa vào vùng đệm `0x9000`/`0x100000`, dựng page directory tĩnh, bật paging, nhảy vào `0xC0100000`.
3. **`kernel/entry.S`** — đặt stack nhân, gọi `kmain(mmap_phys)`.
4. **`kernel/kmain.c`** — khởi tạo serial/console → GDT/IDT/PIC → PMM → heap → paging → TTY → PIT → bàn phím → ATA → PCI → VFS (`ramfs`, `devfs`, `procfs`) → giải nén initramfs → scheduler → `task_spawn("/sbin/init")`.

### Syscall ABI

Mọi syscall dùng `int $0x80`:

```
eax = số hiệu syscall
ebx, ecx, edx, esi, edi, ebp = tham số 1..6
kết quả trả về trong eax; giá trị âm là -errno
```

| # | Tên | # | Tên | # | Tên |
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

Định nghĩa đầy đủ (errno, cờ `open`, `struct stat`, `struct dirent`, `struct utsname`) nằm trong [`include/abi.h`](include/abi.h) — dùng chung cho cả nhân và userland.

### Cấu trúc thư mục

```
boot/        stage1 (MBR), stage2, linker script
kernel/      nhân: mm, sched, vfs, driver, syscall, trap, console
  lib/       string/memory helpers của nhân
include/     header dùng chung (abi.h, vfs.h, task.h, x86.h, mm.h, ...)
user/        crt0, libc riêng, linker script, các chương trình /bin
tools/       mkcpio.py, mkimage.py, qemu.sh
```

---

## 3. Build

### Yêu cầu

- `gcc`/`ld`/`objcopy` hỗ trợ **32-bit** (trên Debian/Ubuntu: `gcc-multilib`)
- `python3` (tạo initramfs và ảnh đĩa)
- `qemu-system-i386` hoặc `qemu-system-x86_64` để chạy

Không cần cross-compiler, không cần NASM, không cần GRUB.

```sh
make            # tạo build/bufali.img (ảnh đĩa raw khởi động được)
make run        # khởi động trong QEMU với console serial
make clean
```

`make` biên dịch nhân (`-m32 -ffreestanding`), biên dịch toàn bộ userland, đóng gói initramfs newc bằng `tools/mkcpio.py`, rồi ghép stage1 + stage2 + nhân + initramfs thành `build/bufali.img`.

Kết quả tham khảo: `build/kernel.bin` ~300 KB, `build/bufali.img` ~304 KB.

### Chạy

Nếu đã cài QEMU trong hệ thống:

```sh
qemu-system-i386 -m 256M -drive format=raw,file=build/bufali.img \
                 -serial stdio -display none -no-reboot
```

Trong kho lưu trữ có sẵn wrapper `tools/qemu.sh` dùng bản QEMU cục bộ (khi không có quyền cài đặt hệ thống):

```sh
tools/qemu.sh -m 256M -nic none -drive format=raw,file=build/bufali.img \
              -serial stdio -display none -no-reboot -no-shutdown
```

Console xuất hiện trên **cả VGA text và COM1**. Nhấn `Ctrl-A X` (hoặc đóng QEMU) để thoát.

---

## 4. Dùng thử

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
root@bufali:/$ selftest
```

`selftest` chạy 20 phép kiểm tra trong không gian người dùng và in kết quả:

```
  PASS  open(O_CREAT)        PASS  pipe write          PASS  fork
  PASS  write                PASS  pipe read           PASS  waitpid returns child
  PASS  lseek                PASS  pipe data matches   PASS  child exit status
  PASS  read                 PASS  unlink               PASS  open /proc/version
  PASS  file contents match  PASS  unlink removes file  PASS  read /proc/version
  PASS  fstat size           PASS  sbrk                 PASS  version mentions Bufali
  PASS  heap memory is readable/writable
----------------
20 passed, 0 failed
```

---

## 5. Những điểm cố ý khác Linux

- **Không có mã nguồn Linux.** Bootloader, paging, scheduler, VFS, driver ATA/PS2/serial/PCI, libc đều viết mới.
- **Số syscall riêng**, không tương thích nhị phân với Linux.
- **Không có demand paging/swap**: `fork` sao chép page, `execve` nạp ELF tĩnh; chương trình động (`.so`) chưa hỗ trợ.
- **Một CPU**, chưa có SMP, chưa có khoá chống tranh chấp mịn (chỉ tắt ngắt trong vùng tới hạn).
- **initramfs chỉ đọc** ở mức thực tế: nhân giải nén vào ramfs, mọi thay đổi nằm trong RAM và mất khi tắt máy. Chưa có driver ghi đĩa cho filesystem (ATA PIO đọc/ghi sector đã có, chưa có FS trên đĩa).
- **Chưa có mạng** (không có driver NIC), chưa có USB, chưa có APIC/ACPI, chưa có FPU/SSE cho userland.

---

## 6. Lộ trình

- [ ] Filesystem ghi được trên đĩa (BufaliFS hoặc ext2 đơn giản)
- [ ] `mmap`, demand paging, copy-on-write cho `fork`
- [ ] ELF động + loader `ld.so`
- [ ] APIC/ACPI, SMP
- [ ] Driver NIC + network stack (TCP/IP tối giản)
- [ ] `apt`-like package tool cho Bufali
- [ ] Cổng một số công cụ Unix thực thụ (vim, gcc) — cần libc đầy đủ hơn

---

## 7. Giấy phép

MIT — xem [`LICENSE`](LICENSE).

Bufali là dự án giáo dục/hobby nhằm chứng minh một hệ Unix hoàn chỉnh có thể viết từ đầu, dễ đọc, dễ mở rộng. Mọi đóng góp (driver, syscall, chương trình userland, tài liệu) đều được chào đón.

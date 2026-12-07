# Changelog

All notable changes to Bufali are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project uses
[semantic versioning](https://semver.org/).

## [0.2.0] - 2026-12-07

The first release with persistent storage: Bufali can now keep files on the
disk across reboots.

### Added

- **BufaliFS (`kernel/bufs.c`)** — a new on-disk filesystem written from
  scratch, mounted at `/disk`.
  - 4 KiB blocks, 1024 blocks (4 MiB) per image, 512 inodes of 128 bytes.
  - Inodes with 12 direct block pointers plus one single-indirect block, so a
    file can grow to ~4 MiB.
  - Block bitmap and inode bitmap for allocation, fixed 64-byte directory
    entries, `nlink` tracking for files and directories.
  - Operations: `lookup`, `create`, `mkdir`, `unlink` (with empty-directory
    check), `read`, `write`, `truncate`, `readdir`, `mount`.
  - Writes are written through to the disk and followed by an ATA cache flush,
    so data survives a reboot or a power cut.
- **`tools/mkfs.py`** — generates an empty BufaliFS image (superblock at block
  0, block bitmap, inode bitmap, 16 inode-table blocks, then data blocks).
- **`tools/mkimage.py`** — takes a fifth argument and appends the filesystem
  image at LBA 1024, with a check that the kernel does not overlap it.
- `make` now builds `build/fs.img` and embeds it into `build/bufali.img`.
- `/disk` is created at boot and BufaliFS is mounted there from the ATA disk.
- `mount(2)` understands the `"bufs"` filesystem type.
- Documentation: an "On-disk layout" section and a chapter on BufaliFS in
  `README.md`.

### Changed

- **ATA PIO driver (`kernel/ata.c`)** rewritten for reliability: one command
  per sector, an explicit `ata_wait_idle()` before every command (bus not busy
  and no pending PIO data, with leftover sectors drained) and a 400 ns delay
  after selecting the drive. Sector count and LBA are programmed in the order
  real drives expect.
- The boot image is now 4.5 MiB (4 MiB filesystem at LBA 1024).

### Fixed

- **`vfs_lookup()` reference counting (`kernel/vfs.c`)** — the resolver always
  returns an inode with one reference owned by the caller, including `/`, `..`
  and the root of a mounted filesystem. Previously the mount root was returned
  without an extra reference, so callers freed it and the heap was corrupted
  (`heap: bad free`, then a page fault on the first `ls`).
- `bufs_create_common()` now stores the new directory inode before linking it,
  so a freshly created directory is readable after a reboot.

### Verified

- Built with `make` (gcc/ld, 32-bit, no cross-compiler).
- Booted on QEMU i386 with a 256 MiB machine:
  - `mount` lists `bufali on /disk type bufs`;
  - `mkdir /disk/docs`, `echo ... > /disk/docs/note.txt`, `>>` append and
    `cat` return the expected contents;
  - `ls /disk`, `ls /disk/docs` list the new objects;
  - copying `/bin/sh` (12 640 bytes) to `/disk/copy` and reading it back with
    `wc -c` matches byte for byte;
  - rebooting the same image (without rebuilding) keeps both the file and the
    directory, and `selftest` still reports 20/20 passing checks.

## [0.1.0] - 2026-12-06

First public snapshot of the system.

### Added

- Custom boot chain: 512-byte MBR stage 1 plus a stage 2 that enables A20,
  collects the E820 map, enters protected mode and loads the kernel with its
  own ATA PIO driver. No GRUB, no BIOS disk services.
- 32-bit higher-half kernel at `0xC0100000` with a 256 MiB direct map at
  `0xC0000000`, paging (PSE), GDT/IDT/TSS and ring 3.
- Custom syscall ABI over `int $0x80` (33 calls, own numbering, `-errno`).
- Physical page allocator driven by the E820 map, kernel heap with
  `kmalloc`/`kzalloc`/`krealloc`/`kfree` and block coalescing.
- Preemptive round-robin scheduler with blocking channels and timer wakeups;
  `fork`, `execve` (static ELF32 at `0x08048000`), `waitpid`, `exit`.
- Signals (including user handlers), pipes, `dup`/`dup2`, `sbrk`.
- VFS with `ramfs` root, `devfs` on `/dev`, `procfs` on `/proc`, pipes and
  mount/umount; initramfs (newc cpio) unpacked by the kernel.
- Drivers: ATA PIO, PS/2 keyboard, 16550 UART (console mirrored to VGA and
  COM1), PIT at 100 Hz, PCI bus scan.
- TTY line discipline with canonical mode and job control.
- Userland: `/sbin/init`, a shell with pipes, redirection, background jobs and
  environment variables, and 23 utilities in `/bin` (`ls`, `cat`, `grep`,
  `wc`, `ps`, `mount`, `dmesg`, `pci`, `selftest`, ...), all static against a
  small home-grown libc.
- `selftest`: 20 userspace checks over file I/O, the heap, pipes,
  fork/waitpid and procfs.

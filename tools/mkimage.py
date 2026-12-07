#!/usr/bin/env python3
"""Assemble a raw bootable Bufali disk image.

Layout (LBA):
    0            stage 1 (boot sector, 512 bytes)
    1..8         stage 2 (4 KiB, padded)
    9..K         kernel flat binary (padded to a whole number of sectors)
    1024..       BufaliFS image (see tools/mkfs.py)

The filesystem region starts at a fixed LBA so the kernel can find it without
any extra boot protocol; keep FS_BASE_LBA in sync with kernel/bufs.c.
"""
import pathlib
import sys

SECTOR = 512
STAGE2_SECTORS = 8
KERNEL_COUNT_OFFSET = 0x0F00  # inside stage 2
FS_BASE_LBA = 1024


def read(path: str) -> bytes:
    return pathlib.Path(path).read_bytes()


def main(argv: list[str]) -> int:
    if len(argv) != 6:
        print(f"usage: {argv[0]} MBR STAGE2 KERNEL FS OUTPUT", file=sys.stderr)
        return 2
    _, mbr_path, stage2_path, kernel_path, fs_path, out_path = argv

    mbr = read(mbr_path)
    stage2 = bytearray(read(stage2_path))
    kernel = read(kernel_path)
    fs = read(fs_path)

    if len(mbr) != SECTOR:
        print(f"error: stage1 must be exactly {SECTOR} bytes (got {len(mbr)})", file=sys.stderr)
        return 1
    if len(stage2) > SECTOR * STAGE2_SECTORS:
        print(f"error: stage2 must not exceed {SECTOR * STAGE2_SECTORS} bytes", file=sys.stderr)
        return 1
    if not kernel:
        print("error: empty kernel", file=sys.stderr)
        return 1
    if len(fs) % SECTOR:
        print(f"error: filesystem image must be sector aligned (got {len(fs)} bytes)", file=sys.stderr)
        return 1

    kernel_sectors = (len(kernel) + SECTOR - 1) // SECTOR
    if 9 + kernel_sectors > FS_BASE_LBA:
        print(
            f"error: kernel ({kernel_sectors} sectors) overlaps the filesystem "
            f"region at LBA {FS_BASE_LBA}",
            file=sys.stderr,
        )
        return 1

    stage2 += b"\0" * (SECTOR * STAGE2_SECTORS - len(stage2))
    stage2[KERNEL_COUNT_OFFSET:KERNEL_COUNT_OFFSET + 4] = kernel_sectors.to_bytes(4, "little")
    kernel_padded = kernel + b"\0" * (kernel_sectors * SECTOR - len(kernel))

    image = bytearray(mbr + bytes(stage2) + kernel_padded)
    image += b"\0" * (FS_BASE_LBA * SECTOR - len(image))
    image += fs

    pathlib.Path(out_path).write_bytes(image)
    print(
        f"built {out_path}: {len(image)} bytes, kernel {len(kernel)} bytes "
        f"({kernel_sectors} sectors), filesystem {len(fs)} bytes at LBA {FS_BASE_LBA}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))

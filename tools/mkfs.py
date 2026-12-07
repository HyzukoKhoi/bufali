#!/usr/bin/env python3
"""Create an empty BufaliFS image.

Layout of the 4 MiB image (4 KiB blocks):

    block 0              superblock
    block 1              block bitmap
    block 2              inode bitmap
    blocks 3..18         inode table (512 inodes, 128 bytes each)
    blocks 19..1023      data blocks

The image is stored on disk at LBA 1024 by tools/mkimage.py; the kernel
mounts it at /disk.  Keep BUFS_BASE_LBA in sync with kernel/bufs.c.
"""
import pathlib
import struct
import sys

MAGIC = b"BUFALIFS"
VERSION = 1
BLOCK_SIZE = 4096
BLOCK_COUNT = 1024
INODE_COUNT = 512
ROOT_INO = 1
BMAP_BLOCK = 1
IMAP_BLOCK = 2
ITABLE_BLOCK = 3
ITABLE_BLOCKS = 16

S_IFDIR = 0o040000


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print(f"usage: {argv[0]} OUTPUT", file=sys.stderr)
        return 2
    out = argv[1]

    image = bytearray(BLOCK_SIZE * BLOCK_COUNT)
    image[0:8] = MAGIC
    struct.pack_into(
        "<IIIIIIIII",
        image, 8,
        VERSION, BLOCK_SIZE, BLOCK_COUNT, INODE_COUNT, ROOT_INO,
        BMAP_BLOCK, IMAP_BLOCK, ITABLE_BLOCK, ITABLE_BLOCKS,
    )

    # Reserve the metadata blocks in the block bitmap.
    for blk in range(ITABLE_BLOCK + ITABLE_BLOCKS):
        image[BMAP_BLOCK * BLOCK_SIZE + (blk >> 3)] |= 1 << (blk & 7)

    # Inode 1 (bit 0) belongs to the root directory.
    image[IMAP_BLOCK * BLOCK_SIZE] |= 1

    # Root inode: directory, 0755, size 0.
    struct.pack_into("<HHI", image, ITABLE_BLOCK * BLOCK_SIZE, S_IFDIR | 0o755, 2, 0)

    pathlib.Path(out).write_bytes(image)
    print(f"built {out}: BufaliFS, {BLOCK_COUNT} blocks of {BLOCK_SIZE} bytes")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))

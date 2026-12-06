#!/usr/bin/env python3
"""Build a newc (SVR4) cpio archive for the Bufali initramfs."""
import os
import pathlib
import stat
import sys

CPIO_MAGIC = b"070701"


def hex8(value: int) -> bytes:
    return f"{value & 0xFFFFFFFF:08x}".encode()


def write_entry(out, name: str, mode: int, data: bytes, ino: int, nlink: int):
    name_bytes = name.encode() + b"\0"
    fields = [
        ino, mode, 0, 0, nlink, 0,
        len(data), 0, 0, 0, 0, len(name_bytes), 0,
    ]
    header = CPIO_MAGIC + b"".join(hex8(f) for f in fields)
    assert len(header) == 110
    out.write(header)
    out.write(name_bytes)
    pad = (-(110 + len(name_bytes))) % 4
    out.write(b"\0" * pad)
    out.write(data)
    out.write(b"\0" * ((-len(data)) % 4))


def main(argv):
    if len(argv) != 3:
        print(f"usage: {argv[0]} OUTPUT.cpio ROOTDIR", file=sys.stderr)
        return 2
    out_path = pathlib.Path(argv[1])
    root = pathlib.Path(argv[2])
    ino = 1
    with out_path.open("wb") as out:
        for path in sorted(root.rglob("*")):
            rel = path.relative_to(root).as_posix()
            st = path.lstat()
            if stat.S_ISDIR(st.st_mode):
                write_entry(out, rel + "/", 0o040755, b"", ino, 2)
            elif stat.S_ISREG(st.st_mode):
                write_entry(out, rel, 0o100000 | (st.st_mode & 0o777),
                            path.read_bytes(), ino, 1)
            else:
                continue
            ino += 1
        write_entry(out, "TRAILER!!!", 0, b"", 0, 1)
    total = out_path.stat().st_size
    print(f"initramfs: {out_path} ({total} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))

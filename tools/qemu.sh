#!/bin/sh
# Boot build/bufali.img.  Uses the bundled QEMU under tools/root when present
# (nothing is installed system-wide), otherwise falls back to the system QEMU.
ROOT=$(cd "$(dirname "$0")" && pwd)

if [ -x "$ROOT/root/usr/bin/qemu-system-x86_64" ]; then
	export LD_LIBRARY_PATH="$ROOT/root/lib/x86_64-linux-gnu:$ROOT/root/usr/lib/x86_64-linux-gnu:$ROOT/root/usr/lib/x86_64-linux-gnu/glib-2.0"
	export QEMU_MODULE_DIR="$ROOT/root/usr/lib/x86_64-linux-gnu/qemu"
	exec "$ROOT/root/usr/bin/qemu-system-x86_64" -L "$ROOT/share" \
		-bios "$ROOT/root/usr/share/seabios/bios-256k.bin" "$@"
fi

if command -v qemu-system-i386 >/dev/null 2>&1; then
	exec qemu-system-i386 "$@"
fi
exec qemu-system-x86_64 "$@"

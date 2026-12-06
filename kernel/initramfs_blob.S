/* Bufali — embeds build/initramfs.cpio into the kernel image. */
.section .initramfs, "a"
.incbin "build/initramfs.cpio"

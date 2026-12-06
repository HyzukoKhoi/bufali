#ifndef BUFALI_TYPES_H
#define BUFALI_TYPES_H

typedef unsigned char u8;
typedef signed char s8;
typedef unsigned short u16;
typedef signed short s16;
typedef unsigned int u32;
typedef signed int s32;
typedef unsigned long long u64;
typedef signed long long s64;

typedef u32 size_t;
typedef s32 ssize_t;
typedef s32 pid_t;
typedef u32 uid_t;
typedef u32 gid_t;
typedef u32 mode_t;
typedef u32 dev_t;
typedef s32 off_t;

#define NULL ((void *)0)
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))

#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define ALIGN_UP(x, a) (((x) + (a) - 1) & ~((a) - 1))
#define ALIGN_DOWN(x, a) ((x) & ~((a) - 1))

#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)

typedef __builtin_va_list va_list;
#define va_start(v, l) __builtin_va_start(v, l)
#define va_arg(v, t) __builtin_va_arg(v, t)
#define va_end(v) __builtin_va_end(v)
#define va_copy(d, s) __builtin_va_copy(d, s)

/* User space boundary: everything below is user addressable. */
#define USER_LIMIT 0xC0000000u
#define KERNEL_BASE 0xC0000000u
#define PHYS(addr) ((void *)((u32)(addr) + KERNEL_BASE))
#define PHYS_TO_VIRT(p) ((void *)((u32)(p) + KERNEL_BASE))
#define VIRT_TO_PHYS(v) ((u32)(v) - KERNEL_BASE)

#endif

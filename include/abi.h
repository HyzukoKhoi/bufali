/*
 * Bufali — system call ABI shared by the kernel and userland.
 *
 * Bufali does not use the Linux syscall numbers: this is its own ABI.  All
 * system calls are issued with `int $0x80` and use the registers
 *
 *      eax = syscall number
 *      ebx, ecx, edx, esi, edi, ebp = arguments 1..6
 *
 * The result is returned in eax.  Negative values are -errno.
 */
#ifndef BUFALI_ABI_H
#define BUFALI_ABI_H

#include "types.h"

/* ---- system calls ---------------------------------------------------- */
#define SYS_EXIT      0
#define SYS_READ      1
#define SYS_WRITE     2
#define SYS_OPEN      3
#define SYS_CLOSE     4
#define SYS_LSEEK     5
#define SYS_STAT      6
#define SYS_FSTAT     7
#define SYS_MKDIR     8
#define SYS_UNLINK    9
#define SYS_GETDENTS  10
#define SYS_CHDIR     11
#define SYS_GETCWD    12
#define SYS_FORK      13
#define SYS_EXECVE    14
#define SYS_WAITPID   15
#define SYS_GETPID    16
#define SYS_GETPPID   17
#define SYS_KILL      18
#define SYS_SIGNAL    19
#define SYS_PIPE      20
#define SYS_DUP       21
#define SYS_DUP2      22
#define SYS_SBRK      23
#define SYS_SLEEP     24
#define SYS_UPTIME    25
#define SYS_UNAME     26
#define SYS_MOUNT     27
#define SYS_UMOUNT    28
#define SYS_CHMOD     29
#define SYS_GETUID    30
#define SYS_GETGID    31
#define SYS_SETFG     32

/* ---- errno ----------------------------------------------------------- */
#define EPERM   1
#define ENOENT  2
#define ESRCH   3
#define EINTR   4
#define EIO     5
#define ENXIO   6
#define E2BIG   7
#define ENOEXEC 8
#define EBADF   9
#define ECHILD  10
#define EAGAIN  11
#define ENOMEM  12
#define EACCES  13
#define EFAULT  14
#define EEXIST  17
#define ENODEV  19
#define ENOTDIR 20
#define EISDIR  21
#define EINVAL  22
#define ENFILE  23
#define EMFILE  24
#define ENOSPC  28
#define ESPIPE  29
#define EPIPE   32
#define ENAMETOOLONG 36
#define ENOSYS  38
#define ENOTEMPTY 39

/* ---- open flags ------------------------------------------------------ */
#define O_RDONLY    0x000
#define O_WRONLY    0x001
#define O_RDWR      0x002
#define O_ACCMODE   0x003
#define O_CREAT     0x040
#define O_EXCL      0x080
#define O_TRUNC     0x200
#define O_APPEND    0x400
#define O_DIRECTORY 0x10000

/* ---- seek ------------------------------------------------------------ */
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

/* ---- file types ------------------------------------------------------ */
#define S_IFMT  0170000
#define S_IFREG 0100000
#define S_IFDIR 0040000
#define S_IFCHR 0020000
#define S_IFBLK 0060000
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
#define S_ISCHR(m) (((m) & S_IFMT) == S_IFCHR)
#define S_ISBLK(m) (((m) & S_IFMT) == S_IFBLK)

#define S_IRUSR 00400
#define S_IWUSR 00200
#define S_IXUSR 00100
#define S_IRGRP 00040
#define S_IWGRP 00020
#define S_IXGRP 00010
#define S_IROTH 00004
#define S_IWOTH 00002
#define S_IXOTH 00001

#define DT_UNKNOWN 0
#define DT_DIR     4
#define DT_CHR     2
#define DT_BLK     6
#define DT_REG     8

/* ---- waitpid --------------------------------------------------------- */
#define WNOHANG 1

/* ---- signals --------------------------------------------------------- */
#define SIGHUP   1
#define SIGINT   2
#define SIGQUIT  3
#define SIGILL   4
#define SIGABRT  6
#define SIGFPE   8
#define SIGKILL  9
#define SIGSEGV  11
#define SIGPIPE  13
#define SIGALRM  14
#define SIGTERM  15
#define SIGCHLD  17
#define SIGCONT  18
#define SIGSTOP  19

#define SIG_DFL ((void *)0)
#define SIG_IGN ((void *)1)
#define NSIG 32

/* ---- stat ------------------------------------------------------------ */
struct stat {
	u32 st_dev;
	u32 st_ino;
	u16 st_mode;
	u16 st_nlink;
	u32 st_uid;
	u32 st_gid;
	u32 st_size;
	u32 st_blksize;
	u32 st_blocks;
	u32 st_atime;
	u32 st_mtime;
	u32 st_ctime;
};

/* ---- directory entries ----------------------------------------------- */
struct dirent {
	u32 d_ino;
	u32 d_off;
	u16 d_reclen;
	u8 d_type;
	char d_name[];
};

/* ---- uname ----------------------------------------------------------- */
struct utsname {
	char sysname[16];
	char nodename[16];
	char release[16];
	char version[32];
	char machine[16];
};

/* ---- misc ------------------------------------------------------------ */
#define BUFALI_VERSION "0.2.0"
#define BUFALI_RELEASE "0.2"
#define BUFALI_MACHINE "i386"

#endif

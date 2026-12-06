#ifndef BUFALI_LIBC_H
#define BUFALI_LIBC_H

#include "abi.h"

#define NULL ((void *)0)

typedef unsigned int size_t;
typedef int ssize_t;
typedef int off_t;

extern char **environ;

/* syscalls */
void exit(int status) __attribute__((noreturn));
int read(int fd, void *buf, unsigned n);
int write(int fd, const void *buf, unsigned n);
int open(const char *path, int flags, int mode);
int close(int fd);
int lseek(int fd, int off, int whence);
int stat(const char *path, struct stat *st);
int fstat(int fd, struct stat *st);
int mkdir(const char *path, int mode);
int unlink(const char *path);
int getdents(int fd, void *buf, unsigned n);
int chdir(const char *path);
int getcwd(char *buf, unsigned n);
int fork(void);
int execve(const char *path, char *const argv[], char *const envp[]);
int waitpid(int pid, int *status, int options);
int getpid(void);
int getppid(void);
int kill(int pid, int sig);
void *signal(int sig, void *handler);
int pipe(int fds[2]);
int dup(int fd);
int dup2(int oldfd, int newfd);
void *sbrk(int delta);
int sleep_ms(unsigned ms);
unsigned uptime_ms(void);
int uname(struct utsname *u);
int mount(const char *src, const char *target, const char *type, int flags);
int umount(const char *target);
int chmod(const char *path, int mode);
int getuid(void);
int getgid(void);
int setfg(int pid);

/* strings and memory */
void *memset(void *d, int c, unsigned n);
void *memcpy(void *d, const void *s, unsigned n);
int memcmp(const void *a, const void *b, unsigned n);
unsigned strlen(const char *s);
int strcmp(const char *a, const char *b);
int strncmp(const char *a, const char *b, unsigned n);
char *strcpy(char *d, const char *s);
char *strncpy(char *d, const char *s, unsigned n);
char *strcat(char *d, const char *s);
char *strchr(const char *s, int c);
char *strrchr(const char *s, int c);
char *strtok(char *s, const char *delim);
int atoi(const char *s);

/* stdio */
int printf(const char *fmt, ...);
int fprintf_fd(int fd, const char *fmt, ...);
int snprintf(char *buf, unsigned n, const char *fmt, ...);
int puts(const char *s);
int putchar(int c);
char *getenv(const char *name);
int setenv(const char *name, const char *value);
int unsetenv(const char *name);

/* memory allocation (bump allocator on top of sbrk) */
void *malloc(unsigned n);
void free(void *p);
void *calloc(unsigned n, unsigned size);

/* convenience */
void perror(const char *msg, int err);
int isatty_fd(int fd);

#endif

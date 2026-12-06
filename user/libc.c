/*
 * Bufali — userland C library (syscall wrappers, strings, printf, malloc).
 */
#include "libc.h"

char **environ;

static inline int sc0(int n)
{
	int r;
	__asm__ volatile("int $0x80" : "=a"(r) : "a"(n) : "memory");
	return r;
}
static inline int sc1(int n, int a)
{
	int r;
	__asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a) : "memory");
	return r;
}
static inline int sc2(int n, int a, int b)
{
	int r;
	__asm__ volatile("int $0x80"
			 : "=a"(r)
			 : "a"(n), "b"(a), "c"(b)
			 : "memory");
	return r;
}
static inline int sc3(int n, int a, int b, int c)
{
	int r;
	__asm__ volatile("int $0x80"
			 : "=a"(r)
			 : "a"(n), "b"(a), "c"(b), "d"(c)
			 : "memory");
	return r;
}

void exit(int status)
{
	sc1(SYS_EXIT, status);
	for (;;)
		;
}

int read(int fd, void *buf, unsigned n)
{
	return sc3(SYS_READ, fd, (int)buf, (int)n);
}
int write(int fd, const void *buf, unsigned n)
{
	return sc3(SYS_WRITE, fd, (int)buf, (int)n);
}
int open(const char *path, int flags, int mode)
{
	return sc3(SYS_OPEN, (int)path, flags, mode);
}
int close(int fd)
{
	return sc1(SYS_CLOSE, fd);
}
int lseek(int fd, int off, int whence)
{
	return sc3(SYS_LSEEK, fd, off, whence);
}
int stat(const char *path, struct stat *st)
{
	return sc2(SYS_STAT, (int)path, (int)st);
}
int fstat(int fd, struct stat *st)
{
	return sc2(SYS_FSTAT, fd, (int)st);
}
int mkdir(const char *path, int mode)
{
	return sc2(SYS_MKDIR, (int)path, mode);
}
int unlink(const char *path)
{
	return sc1(SYS_UNLINK, (int)path);
}
int getdents(int fd, void *buf, unsigned n)
{
	return sc3(SYS_GETDENTS, fd, (int)buf, (int)n);
}
int chdir(const char *path)
{
	return sc1(SYS_CHDIR, (int)path);
}
int getcwd(char *buf, unsigned n)
{
	return sc2(SYS_GETCWD, (int)buf, (int)n);
}
int fork(void)
{
	return sc0(SYS_FORK);
}
int execve(const char *path, char *const argv[], char *const envp[])
{
	return sc3(SYS_EXECVE, (int)path, (int)argv, (int)envp);
}
int waitpid(int pid, int *status, int options)
{
	return sc3(SYS_WAITPID, pid, (int)status, options);
}
int getpid(void)
{
	return sc0(SYS_GETPID);
}
int getppid(void)
{
	return sc0(SYS_GETPPID);
}
int kill(int pid, int sig)
{
	return sc2(SYS_KILL, pid, sig);
}
void *signal(int sig, void *handler)
{
	return (void *)sc2(SYS_SIGNAL, sig, (int)handler);
}
int pipe(int fds[2])
{
	return sc1(SYS_PIPE, (int)fds);
}
int dup(int fd)
{
	return sc1(SYS_DUP, fd);
}
int dup2(int oldfd, int newfd)
{
	return sc2(SYS_DUP2, oldfd, newfd);
}
void *sbrk(int delta)
{
	return (void *)sc1(SYS_SBRK, delta);
}
int sleep_ms(unsigned ms)
{
	return sc1(SYS_SLEEP, (int)ms);
}
unsigned uptime_ms(void)
{
	return (unsigned)sc0(SYS_UPTIME);
}
int uname(struct utsname *u)
{
	return sc1(SYS_UNAME, (int)u);
}
int mount(const char *src, const char *target, const char *type, int flags)
{
	int r;
	__asm__ volatile("int $0x80"
			 : "=a"(r)
			 : "a"(SYS_MOUNT), "b"((int)src), "c"((int)target),
			   "d"((int)type), "S"(flags)
			 : "memory");
	return r;
}
int umount(const char *target)
{
	return sc1(SYS_UMOUNT, (int)target);
}
int chmod(const char *path, int mode)
{
	return sc2(SYS_CHMOD, (int)path, mode);
}
int getuid(void)
{
	return sc0(SYS_GETUID);
}
int getgid(void)
{
	return sc0(SYS_GETGID);
}
int setfg(int pid)
{
	return sc1(SYS_SETFG, pid);
}

/* -------------------------------------------------------------- strings */

void *memset(void *d, int c, unsigned n)
{
	unsigned char *p = d;
	while (n--)
		*p++ = (unsigned char)c;
	return d;
}
void *memcpy(void *d, const void *s, unsigned n)
{
	unsigned char *a = d;
	const unsigned char *b = s;
	while (n--)
		*a++ = *b++;
	return d;
}
int memcmp(const void *a, const void *b, unsigned n)
{
	const unsigned char *x = a, *y = b;
	while (n--) {
		if (*x != *y)
			return (int)*x - (int)*y;
		x++;
		y++;
	}
	return 0;
}
unsigned strlen(const char *s)
{
	unsigned n = 0;
	while (s[n])
		n++;
	return n;
}
int strcmp(const char *a, const char *b)
{
	while (*a && *a == *b) {
		a++;
		b++;
	}
	return (unsigned char)*a - (unsigned char)*b;
}
int strncmp(const char *a, const char *b, unsigned n)
{
	while (n && *a && *a == *b) {
		a++;
		b++;
		n--;
	}
	if (!n)
		return 0;
	return (unsigned char)*a - (unsigned char)*b;
}
char *strcpy(char *d, const char *s)
{
	char *r = d;
	while ((*d++ = *s++))
		;
	return r;
}
char *strncpy(char *d, const char *s, unsigned n)
{
	unsigned i = 0;
	for (; i < n && s[i]; i++)
		d[i] = s[i];
	for (; i < n; i++)
		d[i] = 0;
	return d;
}
char *strcat(char *d, const char *s)
{
	strcpy(d + strlen(d), s);
	return d;
}
char *strchr(const char *s, int c)
{
	while (*s) {
		if (*s == (char)c)
			return (char *)s;
		s++;
	}
	return c == 0 ? (char *)s : NULL;
}
char *strrchr(const char *s, int c)
{
	const char *last = NULL;
	while (*s) {
		if (*s == (char)c)
			last = s;
		s++;
	}
	return c == 0 ? (char *)s : (char *)last;
}
char *strtok(char *s, const char *delim)
{
	static char *save;
	if (s)
		save = s;
	if (!save)
		return NULL;
	while (*save && strchr(delim, *save))
		save++;
	if (!*save) {
		save = NULL;
		return NULL;
	}
	char *start = save;
	while (*save && !strchr(delim, *save))
		save++;
	if (*save) {
		*save = 0;
		save++;
	} else {
		save = NULL;
	}
	return start;
}
int atoi(const char *s)
{
	int neg = 0, v = 0;
	while (*s == ' ')
		s++;
	if (*s == '-') {
		neg = 1;
		s++;
	}
	while (*s >= '0' && *s <= '9')
		v = v * 10 + (*s++ - '0');
	return neg ? -v : v;
}

/* --------------------------------------------------------------- printf */

struct out {
	char *buf;
	unsigned size, pos;
	int fd;
};

static void out_char(struct out *o, char c)
{
	if (o->fd >= 0) {
		write(o->fd, &c, 1);
	} else if (o->pos + 1 < o->size) {
		o->buf[o->pos] = c;
	}
	o->pos++;
}

static void out_str(struct out *o, const char *s)
{
	if (!s)
		s = "(null)";
	while (*s)
		out_char(o, *s++);
}

static void out_num(struct out *o, unsigned v, int base, int width, char pad,
		    int neg)
{
	char tmp[32];
	const char *digits = "0123456789abcdef";
	int n = 0;
	if (!v)
		tmp[n++] = '0';
	while (v) {
		tmp[n++] = digits[v % (unsigned)base];
		v /= (unsigned)base;
	}
	if (neg)
		tmp[n++] = '-';
	while (n < width) {
		tmp[n++] = pad;
		width--;
	}
	while (n)
		out_char(o, tmp[--n]);
}

static void fmt(struct out *o, const char *f, __builtin_va_list ap)
{
	while (*f) {
		if (*f != '%') {
			out_char(o, *f++);
			continue;
		}
		f++;
		int width = 0, zero = 0, lng = 0;
		if (*f == '0') {
			zero = 1;
			f++;
		}
		while (*f >= '0' && *f <= '9') {
			width = width * 10 + (*f - '0');
			f++;
		}
		if (*f == 'l') {
			lng = 1;
			f++;
			if (*f == 'l') {
				lng = 2;
				f++;
			}
		}
		if (*f == 'z') {
			lng = 2;
			f++;
		}
		switch (*f) {
		case 'd':
		case 'i': {
			int v = __builtin_va_arg(ap, int);
			out_num(o, v < 0 ? (unsigned)-v : (unsigned)v, 10,
				width, zero ? '0' : ' ', v < 0);
			break;
		}
		case 'u':
			out_num(o, __builtin_va_arg(ap, unsigned), 10, width,
				zero ? '0' : ' ', 0);
			break;
		case 'x':
			out_num(o, __builtin_va_arg(ap, unsigned), 16, width,
				zero ? '0' : ' ', 0);
			break;
		case 'o':
			out_num(o, __builtin_va_arg(ap, unsigned), 8, width,
				zero ? '0' : ' ', 0);
			break;
		case 'p': {
			out_str(o, "0x");
			out_num(o, (unsigned)(size_t)__builtin_va_arg(ap, void *),
				16, 8, '0', 0);
			break;
		}
		case 'c':
			out_char(o, (char)__builtin_va_arg(ap, int));
			break;
		case 's':
			out_str(o, __builtin_va_arg(ap, const char *));
			break;
		case '%':
			out_char(o, '%');
			break;
		default:
			out_char(o, '%');
			out_char(o, *f);
			break;
		}
		if (lng)
			;
		f++;
	}
}

int fprintf_fd(int fd, const char *fmt_str, ...)
{
	struct out o = {NULL, 0, 0, fd};
	__builtin_va_list ap;
	__builtin_va_start(ap, fmt_str);
	fmt(&o, fmt_str, ap);
	__builtin_va_end(ap);
	return (int)o.pos;
}

int printf(const char *fmt_str, ...)
{
	struct out o = {NULL, 0, 0, 1};
	__builtin_va_list ap;
	__builtin_va_start(ap, fmt_str);
	fmt(&o, fmt_str, ap);
	__builtin_va_end(ap);
	return (int)o.pos;
}

int snprintf(char *buf, unsigned n, const char *fmt_str, ...)
{
	struct out o = {buf, n, 0, -1};
	__builtin_va_list ap;
	__builtin_va_start(ap, fmt_str);
	fmt(&o, fmt_str, ap);
	__builtin_va_end(ap);
	if (n)
		buf[o.pos < n ? o.pos : n - 1] = 0;
	return (int)o.pos;
}

int puts(const char *s)
{
	write(1, s, strlen(s));
	write(1, "\n", 1);
	return 0;
}

int putchar(int c)
{
	char ch = (char)c;
	write(1, &ch, 1);
	return c;
}

/* ---------------------------------------------------------- environment */

static char *find_env(const char *name, unsigned namelen)
{
	if (!environ)
		return NULL;
	for (int i = 0; environ[i]; i++) {
		if (!strncmp(environ[i], name, namelen) &&
		    environ[i][namelen] == '=')
			return environ[i] + namelen + 1;
	}
	return NULL;
}

char *getenv(const char *name)
{
	return find_env(name, strlen(name));
}

static char envbuf[64][128];
static int envcount;

int setenv(const char *name, const char *value)
{
	unsigned nl = strlen(name);
	for (int i = 0; environ && environ[i]; i++) {
		if (!strncmp(environ[i], name, nl) && environ[i][nl] == '=') {
			snprintf(environ[i], 128, "%s=%s", name, value);
			return 0;
		}
	}
	if (envcount >= 64)
		return -1;
	snprintf(envbuf[envcount], sizeof(envbuf[0]), "%s=%s", name, value);
	{
		int n = 0;
		while (environ && environ[n])
			n++;
		if (!environ)
			return -1;
		environ[n] = envbuf[envcount];
		environ[n + 1] = NULL;
	}
	envcount++;
	return 0;
}

int unsetenv(const char *name)
{
	unsigned nl = strlen(name);
	if (!environ)
		return -1;
	for (int i = 0; environ[i]; i++) {
		if (!strncmp(environ[i], name, nl) && environ[i][nl] == '=') {
			for (int j = i; environ[j]; j++)
				environ[j] = environ[j + 1];
			return 0;
		}
	}
	return 0;
}

/* -------------------------------------------------------------- malloc */

static char *heap_ptr;
static char *heap_end;

void *malloc(unsigned n)
{
	n = (n + 7) & ~7u;
	if (!heap_ptr || heap_ptr + n > heap_end) {
		unsigned chunk = n + 65536;
		char *p = sbrk((int)chunk);
		if (p == (char *)-1)
			return NULL;
		heap_ptr = p;
		heap_end = p + chunk;
	}
	void *r = heap_ptr;
	heap_ptr += n;
	return r;
}

void free(void *p)
{
	(void)p;
}

void *calloc(unsigned n, unsigned size)
{
	void *p = malloc(n * size);
	if (p)
		memset(p, 0, n * size);
	return p;
}

void perror(const char *msg, int err)
{
	if (err < 0)
		err = -err;
	printf("%s: error %d\n", msg, err);
}

int isatty_fd(int fd)
{
	struct stat st;
	if (fstat(fd, &st))
		return 0;
	return S_ISCHR(st.st_mode);
}

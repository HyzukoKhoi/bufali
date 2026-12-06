/*
 * Bufali — selftest: exercises the syscall surface from user space.
 */
#include "libc.h"

static int passed, failed;

static void check(int cond, const char *name)
{
	if (cond) {
		passed++;
		printf("  PASS  %s\n", name);
	} else {
		failed++;
		printf("  FAIL  %s\n", name);
	}
}

static void test_files(void)
{
	int fd = open("/tmp/selftest.txt", O_RDWR | O_CREAT | O_TRUNC, 0644);
	check(fd >= 0, "open(O_CREAT)");
	if (fd < 0)
		return;
	const char *msg = "bufali selftest";
	check(write(fd, msg, strlen(msg)) == (int)strlen(msg), "write");
	check(lseek(fd, 0, SEEK_SET) == 0, "lseek");
	char buf[64] = {0};
	check(read(fd, buf, sizeof(buf)) == (int)strlen(msg), "read");
	check(!strcmp(buf, msg), "file contents match");
	struct stat st;
	check(fstat(fd, &st) == 0 && (int)st.st_size == (int)strlen(msg),
	      "fstat size");
	close(fd);
	check(unlink("/tmp/selftest.txt") == 0, "unlink");
	check(open("/tmp/selftest.txt", O_RDONLY, 0) < 0, "unlink removes file");
}

static void test_memory(void)
{
	char *p = sbrk(8192);
	check(p != (void *)-1, "sbrk");
	if (p != (void *)-1) {
		memset(p, 0x5a, 8192);
		int ok = 1;
		for (int i = 0; i < 8192; i++)
			if ((unsigned char)p[i] != 0x5a)
				ok = 0;
		check(ok, "heap memory is readable/writable");
	}
}

static void test_pipe(void)
{
	int fds[2] = {-1, -1};
	check(pipe(fds) == 0, "pipe");
	if (fds[0] < 0)
		return;
	const char *msg = "through the pipe";
	check(write(fds[1], msg, strlen(msg)) == (int)strlen(msg), "pipe write");
	char buf[64] = {0};
	check(read(fds[0], buf, sizeof(buf)) == (int)strlen(msg), "pipe read");
	check(!strcmp(buf, msg), "pipe data matches");
	close(fds[0]);
	close(fds[1]);
}

static void test_fork(void)
{
	int pid = fork();
	if (pid == 0) {
		exit(42);
	}
	check(pid > 0, "fork");
	int status = 0;
	int r = waitpid(pid, &status, 0);
	check(r == pid, "waitpid returns child");
	check(status == 42, "child exit status");
}

static void test_proc(void)
{
	int fd = open("/proc/version", O_RDONLY, 0);
	check(fd >= 0, "open /proc/version");
	if (fd < 0)
		return;
	char buf[128] = {0};
	int n = read(fd, buf, sizeof(buf) - 1);
	check(n > 0, "read /proc/version");
	check(strchr(buf, 'B') != NULL, "version mentions Bufali");
	close(fd);
}

int main(void)
{
	printf("Bufali selftest\n");
	printf("----------------\n");
	test_files();
	test_memory();
	test_pipe();
	test_fork();
	test_proc();
	printf("----------------\n%d passed, %d failed\n", passed, failed);
	return failed ? 1 : 0;
}

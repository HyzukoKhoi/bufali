#include "libc.h"

int main(void)
{
	int fd = open("/proc/tasks", O_RDONLY, 0);
	if (fd < 0) {
		printf("ps: cannot read /proc/tasks\n");
		return 1;
	}
	char buf[2048];
	int n = read(fd, buf, sizeof(buf) - 1);
	if (n > 0) {
		buf[n] = 0;
		write(1, buf, (unsigned)n);
	}
	close(fd);
	return 0;
}

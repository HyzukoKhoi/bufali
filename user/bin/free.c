#include "libc.h"

int main(void)
{
	int fd = open("/proc/meminfo", O_RDONLY, 0);
	if (fd < 0) {
		printf("free: cannot read /proc/meminfo\n");
		return 1;
	}
	char buf[1024];
	int n = read(fd, buf, sizeof(buf) - 1);
	if (n > 0) {
		buf[n] = 0;
		write(1, buf, (unsigned)n);
	}
	close(fd);
	return 0;
}

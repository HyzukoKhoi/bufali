#include "libc.h"

int main(void)
{
	int fd = open("/proc/kmsg", O_RDONLY, 0);
	if (fd < 0) {
		printf("dmesg: cannot read /proc/kmsg\n");
		return 1;
	}
	char buf[4096];
	int n;
	while ((n = read(fd, buf, sizeof(buf))) > 0)
		write(1, buf, (unsigned)n);
	close(fd);
	return 0;
}

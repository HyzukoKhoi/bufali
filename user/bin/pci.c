#include "libc.h"

int main(void)
{
	int fd = open("/proc/pci", O_RDONLY, 0);
	if (fd < 0) {
		printf("pci: cannot read /proc/pci\n");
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

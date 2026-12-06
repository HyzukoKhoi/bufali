#include "libc.h"

static int cat_fd(int fd)
{
	char buf[1024];
	int n;
	while ((n = read(fd, buf, sizeof(buf))) > 0)
		write(1, buf, (unsigned)n);
	return n < 0 ? n : 0;
}

int main(int argc, char **argv)
{
	if (argc < 2)
		return cat_fd(0);
	int rc = 0;
	for (int i = 1; i < argc; i++) {
		int fd = open(argv[i], O_RDONLY, 0);
		if (fd < 0) {
			printf("cat: %s: cannot open (%d)\n", argv[i], fd);
			rc = 1;
			continue;
		}
		if (cat_fd(fd) < 0)
			rc = 1;
		close(fd);
	}
	return rc;
}

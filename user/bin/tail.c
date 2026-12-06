#include "libc.h"

int main(int argc, char **argv)
{
	int lines = 10;
	int i = 1;
	if (argc > 2 && !strcmp(argv[1], "-n")) {
		lines = atoi(argv[2]);
		i = 3;
	}
	int fd = 0;
	if (i < argc) {
		fd = open(argv[i], O_RDONLY, 0);
		if (fd < 0) {
			printf("tail: %s: cannot open\n", argv[i]);
			return 1;
		}
	}
	static char data[8192];
	int n = read(fd, data, sizeof(data) - 1);
	if (n < 0)
		n = 0;
	data[n] = 0;
	int start = n;
	int seen = 0;
	while (start > 0 && seen < lines) {
		start--;
		if (data[start] == '\n')
			seen++;
	}
	if (start > 0)
		start++;
	write(1, data + start, (unsigned)(n - start));
	if (i < argc)
		close(fd);
	return 0;
}

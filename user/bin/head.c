#include "libc.h"

int main(int argc, char **argv)
{
	int lines = 10;
	int bytes = 0;
	int i = 1;
	if (argc > 2 && !strcmp(argv[1], "-n")) {
		lines = atoi(argv[2]);
		i = 3;
	} else if (argc > 2 && !strcmp(argv[1], "-c")) {
		bytes = atoi(argv[2]);
		i = 3;
	}
	int fd = 0;
	if (i < argc) {
		fd = open(argv[i], O_RDONLY, 0);
		if (fd < 0) {
			printf("head: %s: cannot open\n", argv[i]);
			return 1;
		}
	}
	char c;
	int count = 0;
	if (bytes) {
		while (count < bytes && read(fd, &c, 1) == 1) {
			write(1, &c, 1);
			count++;
		}
	} else {
		while (count < lines && read(fd, &c, 1) == 1) {
			write(1, &c, 1);
			if (c == '\n')
				count++;
		}
	}
	if (i < argc)
		close(fd);
	return 0;
}

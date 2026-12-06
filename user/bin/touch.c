#include "libc.h"

int main(int argc, char **argv)
{
	if (argc < 2) {
		printf("usage: touch FILE...\n");
		return 1;
	}
	int rc = 0;
	for (int i = 1; i < argc; i++) {
		int fd = open(argv[i], O_WRONLY | O_CREAT, 0644);
		if (fd < 0) {
			printf("touch: %s: error %d\n", argv[i], fd);
			rc = 1;
		} else {
			close(fd);
		}
	}
	return rc;
}

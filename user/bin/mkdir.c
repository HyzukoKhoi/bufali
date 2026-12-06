#include "libc.h"

int main(int argc, char **argv)
{
	if (argc < 2) {
		printf("usage: mkdir DIR...\n");
		return 1;
	}
	int rc = 0;
	for (int i = 1; i < argc; i++) {
		int r = mkdir(argv[i], 0755);
		if (r) {
			printf("mkdir: %s: error %d\n", argv[i], r);
			rc = 1;
		}
	}
	return rc;
}

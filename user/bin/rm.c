#include "libc.h"

int main(int argc, char **argv)
{
	int rc = 0;
	if (argc < 2) {
		printf("usage: rm FILE...\n");
		return 1;
	}
	for (int i = 1; i < argc; i++) {
		int r = unlink(argv[i]);
		if (r) {
			printf("rm: %s: error %d\n", argv[i], r);
			rc = 1;
		}
	}
	return rc;
}

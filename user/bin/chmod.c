#include "libc.h"

int main(int argc, char **argv)
{
	if (argc < 3) {
		printf("usage: chmod OCTAL FILE...\n");
		return 1;
	}
	int mode = 0;
	for (const char *p = argv[1]; *p >= '0' && *p <= '7'; p++)
		mode = mode * 8 + (*p - '0');
	int rc = 0;
	for (int i = 2; i < argc; i++) {
		int r = chmod(argv[i], mode);
		if (r) {
			printf("chmod: %s: error %d\n", argv[i], r);
			rc = 1;
		}
	}
	return rc;
}

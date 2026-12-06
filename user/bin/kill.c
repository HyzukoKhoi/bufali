#include "libc.h"

int main(int argc, char **argv)
{
	int sig = SIGTERM;
	int start = 1;
	if (argc > 1 && argv[1][0] == '-') {
		sig = atoi(argv[1] + 1);
		start = 2;
	}
	if (start >= argc) {
		printf("usage: kill [-SIGNAL] PID...\n");
		return 1;
	}
	int rc = 0;
	for (int i = start; i < argc; i++) {
		int r = kill(atoi(argv[i]), sig);
		if (r) {
			printf("kill: %s: error %d\n", argv[i], r);
			rc = 1;
		}
	}
	return rc;
}

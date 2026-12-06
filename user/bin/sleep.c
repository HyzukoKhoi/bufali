#include "libc.h"

int main(int argc, char **argv)
{
	if (argc < 2) {
		printf("usage: sleep MILLISECONDS\n");
		return 1;
	}
	int ms = atoi(argv[1]);
	if (ms < 0)
		ms = 0;
	sleep_ms((unsigned)ms);
	return 0;
}

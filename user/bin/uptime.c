#include "libc.h"

int main(void)
{
	unsigned ms = uptime_ms();
	printf("up %u.%02u seconds\n", ms / 1000, (ms / 10) % 100);
	return 0;
}

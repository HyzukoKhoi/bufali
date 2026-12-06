#include "libc.h"

int main(int argc, char **argv)
{
	if (argc == 1) {
		int fd = open("/proc/mounts", O_RDONLY, 0);
		if (fd >= 0) {
			char buf[1024];
			int n = read(fd, buf, sizeof(buf) - 1);
			if (n > 0) {
				buf[n] = 0;
				write(1, buf, (unsigned)n);
			}
			close(fd);
		}
		return 0;
	}
	if (argc < 3) {
		printf("usage: mount SOURCE TARGET [TYPE]\n");
		return 1;
	}
	const char *type = argc > 3 ? argv[3] : "ramfs";
	int r = mount(argv[1], argv[2], type, 0);
	if (r) {
		printf("mount: %s on %s: error %d\n", argv[1], argv[2], r);
		return 1;
	}
	return 0;
}

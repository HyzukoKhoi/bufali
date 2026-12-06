#include "libc.h"

static int match(const char *line, const char *pat)
{
	if (!*pat)
		return 1;
	for (; *line; line++) {
		const char *l = line, *p = pat;
		while (*l && *p && *l == *p) {
			l++;
			p++;
		}
		if (!*p)
			return 1;
	}
	return 0;
}

int main(int argc, char **argv)
{
	if (argc < 2) {
		printf("usage: grep PATTERN [FILE...]\n");
		return 1;
	}
	const char *pat = argv[1];
	int fd = 0;
	int rc = 1;
	if (argc > 2) {
		fd = open(argv[2], O_RDONLY, 0);
		if (fd < 0) {
			printf("grep: %s: cannot open\n", argv[2]);
			return 2;
		}
	}
	char line[512];
	int n = 0;
	char c;
	while (read(fd, &c, 1) == 1) {
		if (n < (int)sizeof(line) - 1)
			line[n++] = c;
		if (c == '\n') {
			line[n] = 0;
			if (match(line, pat)) {
				write(1, line, (unsigned)n);
				rc = 0;
			}
			n = 0;
		}
	}
	if (n) {
		line[n] = 0;
		if (match(line, pat)) {
			write(1, line, (unsigned)n);
			write(1, "\n", 1);
			rc = 0;
		}
	}
	if (argc > 2)
		close(fd);
	return rc;
}

#include "libc.h"

static void count(int fd, unsigned *lines, unsigned *words, unsigned *bytes)
{
	char buf[512];
	int n;
	int in_word = 0;
	while ((n = read(fd, buf, sizeof(buf))) > 0) {
		for (int i = 0; i < n; i++) {
			(*bytes)++;
			if (buf[i] == '\n')
				(*lines)++;
			if (buf[i] == ' ' || buf[i] == '\n' || buf[i] == '\t') {
				in_word = 0;
			} else if (!in_word) {
				in_word = 1;
				(*words)++;
			}
		}
	}
}

int main(int argc, char **argv)
{
	unsigned lines = 0, words = 0, bytes = 0;
	int show_l = 0, show_w = 0, show_c = 0;
	int i = 1;
	for (; i < argc && argv[i][0] == '-'; i++) {
		for (const char *f = argv[i] + 1; *f; f++) {
			if (*f == 'l')
				show_l = 1;
			else if (*f == 'w')
				show_w = 1;
			else if (*f == 'c')
				show_c = 1;
		}
	}
	if (!show_l && !show_w && !show_c)
		show_l = show_w = show_c = 1;
	if (i >= argc) {
		count(0, &lines, &words, &bytes);
	} else {
		for (; i < argc; i++) {
			int fd = open(argv[i], O_RDONLY, 0);
			if (fd < 0) {
				printf("wc: %s: cannot open\n", argv[i]);
				return 1;
			}
			count(fd, &lines, &words, &bytes);
			close(fd);
		}
	}
	if (show_l)
		printf("%u ", lines);
	if (show_w)
		printf("%u ", words);
	if (show_c)
		printf("%u", bytes);
	printf("\n");
	return 0;
}

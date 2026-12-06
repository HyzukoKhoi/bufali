#include "libc.h"

static void mode_string(unsigned mode, char *out)
{
	out[0] = S_ISDIR(mode) ? 'd' : S_ISCHR(mode) ? 'c' : S_ISBLK(mode) ? 'b' : '-';
	const char *rwx = "rwxrwxrwx";
	for (int i = 0; i < 9; i++)
		out[i + 1] = (mode & (1u << (8 - i))) ? rwx[i] : '-';
	out[10] = 0;
}

static int list_dir(const char *path, int longfmt, int show_hidden)
{
	int fd = open(path, O_RDONLY | O_DIRECTORY, 0);
	if (fd < 0) {
		printf("ls: %s: cannot open (%d)\n", path, fd);
		return 1;
	}
	char buf[1024];
	int n;
	while ((n = getdents(fd, buf, sizeof(buf))) > 0) {
		int off = 0;
		while (off < n) {
			struct dirent *d = (struct dirent *)(buf + off);
			if (d->d_reclen == 0)
				break;
			if (!show_hidden && d->d_name[0] == '.') {
				off += d->d_reclen;
				continue;
			}
			if (longfmt) {
				char mp[16];
				char full[512];
				struct stat st;
				snprintf(full, sizeof(full), "%s/%s", path,
					 d->d_name);
				unsigned long sz = 0;
				if (stat(full, &st) == 0) {
					mode_string(st.st_mode, mp);
					sz = st.st_size;
				} else {
					strcpy(mp, "??????????");
				}
				printf("%s %6u %s\n", mp, sz, d->d_name);
			} else {
				printf("%s%s\n", d->d_name,
				       d->d_type == DT_DIR ? "/" : "");
			}
			off += d->d_reclen;
		}
	}
	if (!longfmt)
		printf("\n");
	close(fd);
	return 0;
}

int main(int argc, char **argv)
{
	int longfmt = 0, all = 0, i = 1;
	while (i < argc && argv[i][0] == '-') {
		if (strchr(argv[i], 'l'))
			longfmt = 1;
		if (strchr(argv[i], 'a'))
			all = 1;
		i++;
	}
	if (i >= argc)
		return list_dir(".", longfmt, all);
	int rc = 0;
	for (; i < argc; i++) {
		struct stat st;
		if (stat(argv[i], &st) == 0 && !S_ISDIR(st.st_mode)) {
			printf("%s\n", argv[i]);
			continue;
		}
		if (rc == 0 && i + 1 < argc)
			printf("%s:\n", argv[i]);
		rc |= list_dir(argv[i], longfmt, all);
	}
	return rc;
}

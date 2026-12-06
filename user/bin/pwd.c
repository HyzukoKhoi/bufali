#include "libc.h"

int main(void)
{
	char cwd[256];
	if (getcwd(cwd, sizeof(cwd)) < 0) {
		printf("pwd: cannot determine directory\n");
		return 1;
	}
	printf("%s\n", cwd);
	return 0;
}

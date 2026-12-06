/*
 * Bufali — init (PID 1).
 *
 * Starts a shell and restarts it when it exits.  This is the only task the
 * kernel starts on its own.
 */
#include "libc.h"

int main(int argc, char **argv, char **envp)
{
	(void)argc;
	(void)argv;
	environ = envp;

	printf("\n");
	printf("  Welcome to Bufali/ix %s\n", BUFALI_VERSION);
	printf("  \"professional and happy\"\n\n");
	printf("  Type 'help' for commands, 'selftest' to run the kernel test suite.\n\n");

	for (;;) {
		int pid = fork();
		if (pid == 0) {
			char *args[] = {"/bin/sh", NULL};
			execve("/bin/sh", args, environ);
			printf("init: cannot execute /bin/sh\n");
			exit(127);
		}
		if (pid < 0) {
			printf("init: fork failed (%d)\n", pid);
			sleep_ms(1000);
			continue;
		}
		setfg(pid);
		int status = 0;
		waitpid(pid, &status, 0);
		setfg(getpid());
		printf("\ninit: shell exited with status %d, restarting\n", status);
		sleep_ms(200);
	}
}

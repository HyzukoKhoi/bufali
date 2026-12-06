/*
 * Bufali — sh, a small POSIX-flavoured shell.
 *
 * Supports pipelines, redirection (<, >, >>), background jobs (&) and the
 * builtins cd, exit, export, unset, help.
 */
#include "libc.h"

#define MAXARGS 16
#define MAXCMDS 8

struct cmd {
	char *argv[MAXARGS + 1];
	int argc;
	char *in;
	char *out;
	int append;
};

static char line[512];
static char buf[4096];
static char *cursor;

static int read_line(char *dst, int max)
{
	int n = 0;
	for (;;) {
		char c;
		int r = read(0, &c, 1);
		if (r <= 0)
			return n ? n : -1;
		if (c == '\n') {
			dst[n] = 0;
			return n;
		}
		if ((c == 0x7f || c == 8)) {
			if (n) {
				n--;
				write(1, "\b \b", 3);
			}
			continue;
		}
		if (c == 0x1b) { /* swallow simple escape sequences */
			char a, b;
			if (read(0, &a, 1) <= 0)
				continue;
			if (a == '[' && read(0, &b, 1) > 0)
				continue;
			continue;
		}
		if (n < max - 1) {
			dst[n++] = c;
		}
	}
}

static char *take_token(void)
{
	while (*cursor == ' ' || *cursor == '\t')
		cursor++;
	if (!*cursor || *cursor == '|' || *cursor == '>' || *cursor == '<' ||
	    *cursor == '&')
		return NULL;
	char *start;
	if (*cursor == '\'' || *cursor == '"') {
		char q = *cursor++;
		start = cursor;
		while (*cursor && *cursor != q)
			cursor++;
		if (*cursor)
			*cursor++ = 0;
		return start;
	}
	start = cursor;
	while (*cursor && *cursor != ' ' && *cursor != '\t' &&
	       *cursor != '|' && *cursor != '>' && *cursor != '<' &&
	       *cursor != '&')
		cursor++;
	if (*cursor)
		*cursor++ = 0;
	return start;
}

static int parse(char *s, struct cmd cmds[MAXCMDS])
{
	int n = 0;
	cursor = s;
	memset(cmds, 0, sizeof(struct cmd) * MAXCMDS);

	for (;;) {
		while (*cursor == ' ' || *cursor == '\t')
			cursor++;
		if (!*cursor)
			break;
		if (n >= MAXCMDS)
			break;
		struct cmd *c = &cmds[n];
		for (;;) {
			while (*cursor == ' ' || *cursor == '\t')
				cursor++;
			if (*cursor == '|' || *cursor == '&' || !*cursor)
				break;
			if (*cursor == '>') {
				cursor++;
				if (*cursor == '>') {
					c->append = 1;
					cursor++;
				}
				c->out = take_token();
				continue;
			}
			if (*cursor == '<') {
				cursor++;
				c->in = take_token();
				continue;
			}
			char *tok = take_token();
			if (!tok)
				break;
			if (c->argc < MAXARGS)
				c->argv[c->argc++] = tok;
		}
		c->argv[c->argc] = NULL;
		n++;
		if (*cursor == '|') {
			cursor++;
			continue;
		}
		break;
	}
	return n;
}

static int is_builtin(const char *name)
{
	return !strcmp(name, "cd") || !strcmp(name, "exit") ||
	       !strcmp(name, "export") || !strcmp(name, "unset") ||
	       !strcmp(name, "help") || !strcmp(name, "jobs") ||
	       !strcmp(name, "pwd");
}

static void run_builtin(struct cmd *c)
{
	if (!strcmp(c->argv[0], "cd")) {
		const char *dir = c->argc > 1 ? c->argv[1] : getenv("HOME");
		if (!dir)
			dir = "/";
		int r = chdir(dir);
		if (r)
			printf("sh: cd: %s: error %d\n", dir, r);
		return;
	}
	if (!strcmp(c->argv[0], "exit"))
		exit(c->argc > 1 ? atoi(c->argv[1]) : 0);
	if (!strcmp(c->argv[0], "export")) {
		for (int i = 1; i < c->argc; i++) {
			char *eq = strchr(c->argv[i], '=');
			if (!eq) {
				printf("export: usage: export NAME=VALUE\n");
				continue;
			}
			*eq = 0;
			setenv(c->argv[i], eq + 1);
			*eq = '=';
		}
		return;
	}
	if (!strcmp(c->argv[0], "unset")) {
		for (int i = 1; i < c->argc; i++)
			unsetenv(c->argv[i]);
		return;
	}
	if (!strcmp(c->argv[0], "pwd")) {
		char cwd[256];
		if (getcwd(cwd, sizeof(cwd)) >= 0)
			printf("%s\n", cwd);
		return;
	}
	if (!strcmp(c->argv[0], "jobs"))
		printf("sh: no job control yet (background jobs are reaped)\n");
	if (!strcmp(c->argv[0], "help")) {
		printf("Bufali shell builtins:\n");
		printf("  cd [dir]  exit [n]  export NAME=VALUE  unset NAME  pwd  help\n");
		printf("Commands (in /bin):\n");
		printf("  ls cat echo mkdir rm touch ps kill sleep uname uptime free\n");
		printf("  mount dmesg clear wc grep head tail selftest chmod pci\n");
		printf("Pipelines, redirection and & are supported.\n");
	}
}

static char *resolve(const char *name, char *out, unsigned outsz)
{
	if (strchr(name, '/')) {
		strncpy(out, name, outsz);
		return out;
	}
	snprintf(out, outsz, "/bin/%s", name);
	int fd = open(out, O_RDONLY, 0);
	if (fd >= 0) {
		close(fd);
		return out;
	}
	snprintf(out, outsz, "/sbin/%s", name);
	return out;
}

static void exec_command(struct cmd *c)
{
	char path[128];
	resolve(c->argv[0], path, sizeof(path));
	if (c->in) {
		int fd = open(c->in, O_RDONLY, 0);
		if (fd < 0) {
			printf("sh: %s: cannot open\n", c->in);
			exit(1);
		}
		dup2(fd, 0);
		close(fd);
	}
	if (c->out) {
		int flags = O_WRONLY | O_CREAT | (c->append ? O_APPEND : O_TRUNC);
		int fd = open(c->out, flags, 0644);
		if (fd < 0) {
			printf("sh: %s: cannot create\n", c->out);
			exit(1);
		}
		dup2(fd, 1);
		close(fd);
	}
	execve(path, c->argv, environ);
	printf("sh: %s: command not found\n", c->argv[0]);
	exit(127);
}

static int run_pipeline(struct cmd *cmds, int n)
{
	int infd = -1;
	int pids[MAXCMDS];
	int npids = 0;

	for (int i = 0; i < n; i++) {
		int pfd[2] = {-1, -1};
		if (i < n - 1) {
			if (pipe(pfd) < 0) {
				printf("sh: pipe failed\n");
				return 1;
			}
		}
		int pid = fork();
		if (pid == 0) {
			if (infd >= 0) {
				dup2(infd, 0);
				close(infd);
			}
			if (pfd[1] >= 0) {
				dup2(pfd[1], 1);
				close(pfd[0]);
				close(pfd[1]);
			}
			if (i == 0 && n == 1 && cmds[i].argc > 0 &&
			    is_builtin(cmds[i].argv[0]) && !cmds[i].in &&
			    !cmds[i].out) {
				exit(0);
			}
			exec_command(&cmds[i]);
		}
		if (pid < 0) {
			printf("sh: fork failed\n");
			return 1;
		}
		setfg(pid);
		pids[npids++] = pid;
		if (infd >= 0)
			close(infd);
		if (pfd[1] >= 0) {
			close(pfd[1]);
			infd = pfd[0];
		}
	}
	if (infd >= 0)
		close(infd);
	int status = 0;
	for (int i = 0; i < npids; i++)
		waitpid(pids[i], &status, 0);
	setfg(getpid());
	return status;
}

int main(int argc, char **argv, char **envp)
{
	(void)argc;
	(void)argv;
	environ = envp;

	for (;;) {
		char cwd[256];
		if (getcwd(cwd, sizeof(cwd)) < 0)
			strcpy(cwd, "?");
		printf("\033[92m%s\033[0m@\033[96mbufali\033[0m:\033[93m%s\033[0m$ ",
		       getenv("USER") ? getenv("USER") : "root", cwd);
		if (read_line(line, sizeof(line)) < 0)
			break;
		if (!line[0])
			continue;
		strcpy(buf, line);
		struct cmd cmds[MAXCMDS];
		int n = parse(buf, cmds);
		if (!n)
			continue;

		int background = 0;
		char *amp = strrchr(line, '&');
		if (amp && amp[1] == 0)
			background = 1;

		if (n == 1 && cmds[0].argc && is_builtin(cmds[0].argv[0]) &&
		    !cmds[0].in && !cmds[0].out) {
			run_builtin(&cmds[0]);
			continue;
		}

		if (background) {
			int pid = fork();
			if (pid == 0) {
				run_pipeline(cmds, n);
				exit(0);
			}
			if (pid > 0)
				printf("[bg] %d\n", pid);
			continue;
		}
		run_pipeline(cmds, n);
	}
	exit(0);
}

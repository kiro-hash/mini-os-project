/*
 * Operating Systems - Final Project: Mini Shell
 * executor.c: runs the command table.
 *
 * Helpers you can call (already written, see command.c):
 *   int  open_input_file(name)           -> fd or -1
 *   int  open_output_file(name, append)  -> fd or -1
 *   void exec_simple_command(sc)         -> run program in child, never returns
 *   void log_child_exit(pid, status)     -> append a line to shell.log
 */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <dirent.h>
#include <fnmatch.h>
#include <sys/wait.h>

#include "command.h"

void log_init(void);
int  yyparse(void);

/* ================================================================== */
/* PART 2 - Execute the command table                                  */
/* ================================================================== */

/*
 * Runs every command in the table (single command, redirection, pipes).
 *
 * The shell temporarily rewires its OWN fds 0/1/2 before each fork, so the
 * child inherits them, and restores them at the end. For a pipeline the
 * parent's fd 0/1 are replaced on every iteration, which also closes the
 * old pipe ends, so no stray copy of a write end stays open in the shell.
 */
static void run_command_table(Command *c)
{
	int saved_in  = dup(0);
	int saved_out = dup(1);
	int saved_err = dup(2);
	int in_fd = -1, out_fd = -1, err_fd = -1;
	int fdin = -1;
	int ok = 1;
	pid_t last_pid = -1;
	int i;

	fflush(stdout);

	/* Open the redirection files once, up front. */
	if (c->in_file) {
		in_fd = open_input_file(c->in_file);
		if (in_fd < 0)
			ok = 0;
	}
	if (ok && c->out_file) {
		out_fd = open_output_file(c->out_file, c->append);
		if (out_fd < 0)
			ok = 0;
	}
	if (ok && c->err_file) {
		if (c->out_file && out_fd >= 0 && strcmp(c->out_file, c->err_file) == 0) {
			/* ">&" / ">>&": stdout and stderr share one open file
			 * (same offset), so their output does not overwrite itself. */
			err_fd = dup(out_fd);
		} else {
			err_fd = open_output_file(c->err_file, c->append);
		}
		if (err_fd < 0)
			ok = 0;
	}

	if (ok) {
		fdin = (in_fd >= 0) ? in_fd : dup(saved_in);
		in_fd = -1;   /* ownership moved to fdin */

		for (i = 0; i < c->count; i++) {
			int last = (i == c->count - 1);
			int fdout;
			int pipefd[2];
			pid_t pid;

			/* stdin for this command */
			dup2(fdin, 0);
			close(fdin);

			if (last) {
				/* stdout: the output file, or the shell's real stdout */
				if (out_fd >= 0) {
					fdout = out_fd;
					out_fd = -1;
				} else {
					fdout = dup(saved_out);
				}
				/* stderr redirection applies to the last command */
				if (err_fd >= 0) {
					dup2(err_fd, 2);
					close(err_fd);
					err_fd = -1;
				}
			} else {
				if (pipe(pipefd) < 0) {
					perror("pipe");
					break;
				}
				fdin  = pipefd[0];   /* next command reads here */
				fdout = pipefd[1];   /* this command writes here */
			}

			dup2(fdout, 1);
			close(fdout);

			pid = fork();
			if (pid < 0) {
				perror("fork");
				if (!last)
					close(fdin);
				break;
			}

			if (pid == 0) {
				/* Child: drop everything it does not need. */
				close(saved_in);
				close(saved_out);
				close(saved_err);
				if (!last)
					close(fdin);
				if (out_fd >= 0)
					close(out_fd);
				if (err_fd >= 0)
					close(err_fd);
				exec_simple_command(c->cmds[i]);
				_exit(1);   /* only reached if exec_simple_command returns */
			}

			if (last)
				last_pid = pid;
		}
	}

	/* Close anything still open (error paths). */
	if (in_fd >= 0)  close(in_fd);
	if (out_fd >= 0) close(out_fd);
	if (err_fd >= 0) close(err_fd);

	/* Restore the shell's own stdin/stdout/stderr. */
	dup2(saved_in, 0);
	dup2(saved_out, 1);
	dup2(saved_err, 2);
	close(saved_in);
	close(saved_out);
	close(saved_err);

	/* Wait only for the LAST command, unless it runs in the background. */
	if (last_pid > 0 && !c->background) {
		int status;
		pid_t r;

		do {
			r = waitpid(last_pid, &status, 0);
		} while (r < 0 && errno == EINTR);

		/* r < 0 with ECHILD means the SIGCHLD handler already reaped
		 * (and logged) it, so only log when we collected it ourselves. */
		if (r == last_pid)
			log_child_exit(r, status);
	}
}

void command_execute(Command *c)
{
	/* Empty line: nothing to do. */
	if (c->count == 0) {
		prompt();
		return;
	}

	/* exit and cd run inside the shell itself (Part 3). */
	if (handle_builtin(c)) {
		command_clear(c);
		prompt();
		return;
	}

	run_command_table(c);

	command_clear(c);
	prompt();
}

/* ================================================================== */
/* PART 3 - Built-in commands                                          */
/* ================================================================== */

/* Return 1 if the command was a built-in (and was handled), else 0. */
int handle_builtin(Command *c)
{
	char **args;

	/* Built-ins only make sense as a standalone command, not in a pipe. */
	if (c->count != 1)
		return 0;

	args = c->cmds[0]->args;
	if (args == NULL || args[0] == NULL)
		return 0;

	if (strcmp(args[0], "exit") == 0) {
		printf("Good bye!!\n");
		exit(0);
	}

	if (strcmp(args[0], "cd") == 0) {
		const char *dir = args[1] ? args[1] : getenv("HOME");

		if (dir == NULL)
			fprintf(stderr, "cd: HOME not set\n");
		else if (chdir(dir) != 0)
			perror("cd");
		return 1;
	}

	return 0;
}

/* ================================================================== */
/* PART 3 - Signals                                                    */
/* ================================================================== */

static void sigchld_handler(int sig)
{
	(void)sig;
	int saved_errno = errno;
	int status;
	pid_t pid;

	/* Reap every finished child and log it. */
	while ((pid = waitpid(-1, &status, WNOHANG)) > 0)
		log_child_exit(pid, status);

	errno = saved_errno;
}

void setup_signals(void)
{
	struct sigaction sa;

	/* The shell ignores Ctrl-C (exec_simple_command restores it for programs). */
	signal(SIGINT, SIG_IGN);

	sa.sa_handler = sigchld_handler;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
	sigaction(SIGCHLD, &sa, NULL);
}

/* ================================================================== */
/* BONUS - Wildcards                                                   */
/* ================================================================== */

static int compare_names(const void *a, const void *b)
{
	return strcmp(*(char *const *)a, *(char *const *)b);
}

/*
 * Called by the parser for every argument after the command name.
 * Wildcards (* and ?) are supported in the last path component only,
 * e.g. "*.c", "/etc/p*". A pattern with no match is passed through as is.
 */
void add_arg_with_wildcards(SimpleCommand *sc, char *arg)
{
	char *slash;
	const char *pattern;
	char *dirpath;
	size_t plen;
	DIR *d;
	struct dirent *e;
	char **names = NULL;
	size_t n = 0, cap = 0, i;

	if (strpbrk(arg, "*?") == NULL) {
		simple_command_add_arg(sc, arg);
		return;
	}

	slash = strrchr(arg, '/');
	pattern = slash ? slash + 1 : arg;

	/* Wildcards in the directory part are not supported. */
	if (slash) {
		const char *p;
		for (p = arg; p < slash; p++) {
			if (*p == '*' || *p == '?') {
				simple_command_add_arg(sc, arg);
				return;
			}
		}
	}

	if (slash == NULL)
		dirpath = strdup(".");
	else if (slash == arg)
		dirpath = strdup("/");
	else
		dirpath = strndup(arg, (size_t)(slash - arg));

	plen = slash ? (size_t)(slash - arg) + 1 : 0;   /* prefix kept on matches */

	d = dirpath ? opendir(dirpath) : NULL;
	free(dirpath);
	if (d == NULL) {
		simple_command_add_arg(sc, arg);
		return;
	}

	while ((e = readdir(d)) != NULL) {
		char *full;

		if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
			continue;
		/* FNM_PERIOD: a leading '.' only matches if the pattern has one. */
		if (fnmatch(pattern, e->d_name, FNM_PERIOD) != 0)
			continue;

		if (n == cap) {
			size_t newcap = cap ? cap * 2 : 16;
			char **tmp = realloc(names, newcap * sizeof(char *));
			if (tmp == NULL)
				break;
			names = tmp;
			cap = newcap;
		}

		full = malloc(plen + strlen(e->d_name) + 1);
		if (full == NULL)
			break;
		memcpy(full, arg, plen);
		strcpy(full + plen, e->d_name);
		names[n++] = full;
	}
	closedir(d);

	if (n == 0) {
		free(names);
		simple_command_add_arg(sc, arg);
		return;
	}

	qsort(names, n, sizeof(char *), compare_names);
	for (i = 0; i < n; i++)
		simple_command_add_arg(sc, names[i]);   /* sc now owns each name */

	free(names);
	free(arg);
}

/* ================================================================== */

int main(void)
{
	log_init();
	setup_signals();
	prompt();
	yyparse();
	printf("\nGood bye!!\n");   /* reached on Ctrl-D (end of input) */
	return 0;
}
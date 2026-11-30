/*
 * Operating Systems - Final Project: Mini Shell
 * executor.c: runs the command table.
 *
 * >>> THIS IS THE ONLY FILE YOU NEED TO EDIT. <<<
 *
 * Look for "TODO". Work in this order:
 *   1. command_execute()        Part 2: fork/exec, redirection, pipes, &
 *   2. handle_builtin()         Part 3: exit, cd
 *   3. setup_signals()          Part 3: ignore Ctrl-C, log children
 *   4. add_arg_with_wildcards() Bonus:  * and ?
 *
 * Helpers you can call (already written, see command.c):
 *   int  open_input_file(name)           -> fd or -1
 *   int  open_output_file(name, append)  -> fd or -1
 *   void exec_simple_command(sc)         -> run program in child, never returns
 *   void log_child_exit(pid, status)     -> append a line to shell.log
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <sys/wait.h>

#include "command.h"

void log_init(void);
int  yyparse(void);

/* ================================================================== */
/* PART 2 - Execute the command table                                  */
/* ================================================================== */

void command_execute(Command *c)
{
	/* Empty line: nothing to do. */
	if (c->count == 0) {
		prompt();
		return;
	}

	/* Shows what the parser built. Remove this line once execution works. */
	command_print(c);

	/* exit and cd run inside the shell itself (Part 3). */
	if (handle_builtin(c)) {
		command_clear(c);
		prompt();
		return;
	}

	/*
	 * TODO (Part 2): run c->cmds[0] .. c->cmds[c->count - 1].
	 *
	 * Step A - one command, no redirection:
	 *   fflush(stdout);
	 *   pid = fork();
	 *   in the child:  exec_simple_command(c->cmds[0]);
	 *   in the parent: if (!c->background) and waitpid(pid, &status, 0) == pid,
	 *                  call log_child_exit(pid, status) (Part 3 log)
	 *   Test:  ls -al      ls -al /etc &
	 *
	 * Step B - redirection (c->in_file, c->out_file, c->err_file, c->append):
	 *   1. Save the shell's own fds:  saved_in = dup(0), saved_out = dup(1), saved_err = dup(2)
	 *   2. Open the file with open_input_file() / open_output_file()
	 *   3. dup2(file_fd, 0 or 1 or 2); close(file_fd);
	 *   4. fork + exec as in Step A (the child inherits fds 0/1/2)
	 *   5. Restore: dup2(saved_in, 0) ... then close the saved fds
	 *   Test:  ls -al > out    ls -al >> out    cat < out > out2    ls /tt >>& out2
	 *
	 * Step C - pipes (c->count > 1). For each command i:
	 *   - stdin  = in_file (first cmd only) or the read end of the previous pipe
	 *   - stdout = out_file (last cmd only) or the write end of a new pipe()
	 *   - fork; the child calls exec_simple_command(c->cmds[i])
	 *   - the parent closes the pipe ends it no longer needs
	 *   Wait only for the LAST command's pid.
	 *   Test:  ls -al | grep command | grep command.o > out
	 *
	 * Warning: if any copy of a pipe's write end stays open (also in the
	 * shell!), the reader never sees end-of-file and the shell hangs.
	 */

	command_clear(c);
	prompt();
}

/* ================================================================== */
/* PART 3 - Built-in commands                                          */
/* ================================================================== */

/* Return 1 if the command was a built-in (and was handled), else 0. */
int handle_builtin(Command *c)
{
	char **args = c->cmds[0]->args;
	(void)args;

	/*
	 * TODO (Part 3): exit
	 *   if args[0] is "exit": print "Good bye!!" and exit(0).
	 *
	 * TODO (Part 3): cd [dir]
	 *   if args[0] is "cd":
	 *     dir = args[1], or getenv("HOME") when args[1] is NULL
	 *     if chdir(dir) fails, perror("cd")
	 *     return 1
	 *
	 * Why here and not in a child? A child's exit()/chdir() only affects
	 * the child, not the shell.
	 */

	return 0;
}

/* ================================================================== */
/* PART 3 - Signals                                                    */
/* ================================================================== */

static void sigchld_handler(int sig)
{
	(void)sig;
	int saved_errno = errno;

	/*
	 * TODO (Part 3): reap every finished child and log it.
	 *   loop: pid = waitpid(-1, &status, WNOHANG)
	 *         while pid > 0: log_child_exit(pid, status)
	 *
	 * Note: a child is collected only once. Either this handler gets it
	 * (and logs it), or the waitpid() in command_execute() gets it (and
	 * that code must log it). If the handler wins, the waitpid() fails
	 * with ECHILD, which just means "already finished".
	 */

	errno = saved_errno;
}

void setup_signals(void)
{
	(void)sigchld_handler;

	/*
	 * TODO (Part 3): ignore Ctrl-C in the shell.
	 *   signal(SIGINT, SIG_IGN);
	 *   (exec_simple_command() already restores it for programs.)
	 *
	 * TODO (Part 3): install sigchld_handler for SIGCHLD with sigaction(),
	 *   using sa_flags = SA_RESTART so reading input is not interrupted.
	 */
}

/* ================================================================== */
/* BONUS - Wildcards                                                   */
/* ================================================================== */

/* Called by the parser for every argument after the command name. */
void add_arg_with_wildcards(SimpleCommand *sc, char *arg)
{
	/*
	 * TODO (Bonus): if arg contains '*' or '?':
	 *   - list the directory with opendir()/readdir()/closedir()
	 *   - match names with fnmatch() (or regcomp()/regexec())
	 *   - skip names starting with '.' unless the pattern does
	 *   - sort the matches, add each with simple_command_add_arg(sc, strdup(name))
	 *   - free(arg) if anything matched; otherwise add arg unchanged
	 *   Test:  echo *    echo *.c    echo /etc/p*
	 */

	simple_command_add_arg(sc, arg);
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

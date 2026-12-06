/**
 * @file shell.c
 * @brief Main shell implementation with process control and I/O redirection
 */

#define _POSIX_C_SOURCE 200809L

#include "shell.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static volatile sig_atomic_t g_interrupted = 0;
// Read by the SIGINT handler, so it must be a sig_atomic_t.
static volatile sig_atomic_t g_foreground_pgid = 0;

/**
 * @brief Signal handler for SIGINT (Ctrl+C)
 * @param sig Signal number
 */
static void sigint_handler(int sig) {
  (void)sig;
  g_interrupted = 1;
  if (g_foreground_pgid > 0) {
    kill(-(pid_t)g_foreground_pgid, SIGINT);
  }
}

/**
 * @brief Setup signal handlers for the shell
 */
void setup_signal_handlers(void) {
  struct sigaction sa;
  sa.sa_handler = sigint_handler;
  sigemptyset(&sa.sa_mask);
  sa.sa_flags = SA_RESTART;

  if (sigaction(SIGINT, &sa, NULL) == -1) {
    perror("sigaction");
  }

  // Ignore SIGTSTP (Ctrl+Z) for now
  signal(SIGTSTP, SIG_IGN);
}

/**
 * @brief Setup input redirection for a command
 * @param input_file File path for input redirection
 * @return File descriptor, or -1 on error
 */
static int setup_input_redirection(const char *input_file) {
  if (!input_file)
    return -1;

  int fd = open(input_file, O_RDONLY);
  if (fd == -1) {
    perror(input_file);
    return -1;
  }

  if (dup2(fd, STDIN_FILENO) == -1) {
    perror("dup2");
    close(fd);
    return -1;
  }

  close(fd);
  return 0;
}

/**
 * @brief Setup output redirection for a command
 * @param output_file File path for output redirection
 * @param append Whether to append or truncate
 * @return 0 on success, -1 on error
 */
static int setup_output_redirection(const char *output_file, bool append) {
  if (!output_file)
    return -1;

  int flags = O_WRONLY | O_CREAT;
  if (append) {
    flags |= O_APPEND;
  } else {
    flags |= O_TRUNC;
  }

  int fd = open(output_file, flags, 0644);
  if (fd == -1) {
    perror(output_file);
    return -1;
  }

  if (dup2(fd, STDOUT_FILENO) == -1) {
    perror("dup2");
    close(fd);
    return -1;
  }

  close(fd);
  return 0;
}

/**
 * @brief Close both ends of every pipe in a pipeline
 */
static void close_pipes(int (*pipe_fds)[2], size_t num_pipes) {
  for (size_t i = 0; i < num_pipes; i++) {
    if (pipe_fds[i][0] != -1)
      close(pipe_fds[i][0]);
    if (pipe_fds[i][1] != -1)
      close(pipe_fds[i][1]);
    pipe_fds[i][0] = -1;
    pipe_fds[i][1] = -1;
  }
}

/**
 * @brief Execute a single command with redirection
 * @param cmd Command structure
 * @param input_fd Read end of the pipe feeding this command, or -1
 * @param output_fd Write end of the pipe this command feeds, or -1
 * @param pipe_fds All pipes of the pipeline, closed in the child
 * @param num_pipes Number of pipes
 * @param pgid Process group to join, or 0 to start a new one
 * @return Process ID on success, -1 on error
 */
static pid_t execute_command(const command_t *cmd, int input_fd, int output_fd,
                             int (*pipe_fds)[2], size_t num_pipes, pid_t pgid) {
  if (!cmd || !cmd->argv || !cmd->argv[0])
    return -1;

  // Anything still buffered would be written twice: once by each process.
  fflush(stdout);

  pid_t pid = fork();
  if (pid == -1) {
    perror("fork");
    return -1;
  }

  if (pid == 0) {
    // Child process. All commands of a pipeline share one process group, so
    // that SIGINT reaches every one of them. The parent makes the same
    // setpgid call; whichever runs first wins the race harmlessly.
    setpgid(0, pgid);

    // The shell catches SIGINT and ignores SIGTSTP. Ignored signals stay
    // ignored across exec, so restore the defaults for the new program.
    signal(SIGINT, SIG_DFL);
    signal(SIGTSTP, SIG_DFL);

    if (input_fd != -1 && dup2(input_fd, STDIN_FILENO) == -1) {
      perror("dup2 input");
      _exit(1);
    }
    if (output_fd != -1 && dup2(output_fd, STDOUT_FILENO) == -1) {
      perror("dup2 output");
      _exit(1);
    }

    // Close every pipe descriptor, not only our own two. A copy of a pipe's
    // write end left open in any process means its reader never sees EOF,
    // and a copy of a read end means its writer never gets SIGPIPE.
    close_pipes(pipe_fds, num_pipes);

    // Setup input redirection (overrides pipe input)
    if (cmd->input_file) {
      if (setup_input_redirection(cmd->input_file) == -1) {
        _exit(1);
      }
    }

    // Setup output redirection (overrides pipe output)
    if (cmd->output_file) {
      if (setup_output_redirection(cmd->output_file, cmd->append_output) ==
          -1) {
        _exit(1);
      }
    }

    // Execute command
    execvp(cmd->argv[0], cmd->argv);
    perror(cmd->argv[0]);
    // _exit, not exit: exit would flush stdio buffers copied from the shell.
    _exit(127); // Command not found
  }

  // Parent process
  return pid;
}

/**
 * @brief Execute a pipeline of commands
 * @param pipeline Pipeline structure to execute
 * @return Exit status of the last command in pipeline
 */
int execute_pipeline(pipeline_t *pipeline) {
  if (!pipeline || pipeline->num_commands == 0)
    return 0;

  size_t num_cmds = pipeline->num_commands;
  size_t num_pipes = num_cmds - 1;
  pid_t *pids = calloc(num_cmds, sizeof(pid_t));
  int(*pipe_fds)[2] = calloc(num_pipes > 0 ? num_pipes : 1, sizeof(int[2]));

  if (!pids || !pipe_fds) {
    free(pids);
    free(pipe_fds);
    return 1;
  }
  for (size_t i = 0; i < num_pipes; i++) {
    pipe_fds[i][0] = -1;
    pipe_fds[i][1] = -1;
  }

  // Create pipes for multi-command pipelines
  for (size_t i = 0; i < num_pipes; i++) {
    if (pipe(pipe_fds[i]) == -1) {
      perror("pipe");
      close_pipes(pipe_fds, num_pipes);
      free(pids);
      free(pipe_fds);
      return 1;
    }
  }

  bool background = pipeline->commands[num_cmds - 1].background;
  pid_t pgid = 0;

  // Execute commands
  for (size_t i = 0; i < num_cmds; i++) {
    int input_fd = (i > 0) ? pipe_fds[i - 1][0] : -1;
    int output_fd = (i < num_pipes) ? pipe_fds[i][1] : -1;

    pid_t pid = execute_command(&pipeline->commands[i], input_fd, output_fd,
                                pipe_fds, num_pipes, pgid);
    if (pid == -1) {
      // Close every pipe first, so that the commands already started see
      // EOF or SIGPIPE and exit instead of blocking forever.
      close_pipes(pipe_fds, num_pipes);
      for (size_t j = 0; j < i; j++) {
        waitpid(pids[j], NULL, 0);
      }
      if (!background)
        g_foreground_pgid = 0;
      free(pids);
      free(pipe_fds);
      return 1;
    }

    pids[i] = pid;
    if (pgid == 0)
      pgid = pid; // The first command leads the pipeline's process group
    setpgid(pid, pgid);

    // Only foreground pipelines receive the SIGINT the shell forwards.
    if (!background)
      g_foreground_pgid = pgid;

    // Close pipe file descriptors in parent
    if (input_fd != -1) {
      close(input_fd);
      pipe_fds[i - 1][0] = -1;
    }
    if (output_fd != -1) {
      close(output_fd);
      pipe_fds[i][1] = -1;
    }
  }

  // Wait for all processes
  int exit_status = 0;

  if (!background) {
    // Wait for all processes in foreground
    for (size_t i = 0; i < num_cmds; i++) {
      int status;
      if (waitpid(pids[i], &status, 0) == -1) {
        if (errno != ECHILD) {
          perror("waitpid");
        }
      } else if (i == num_cmds - 1) {
        // Get exit status from last command
        if (WIFEXITED(status)) {
          exit_status = WEXITSTATUS(status);
        } else if (WIFSIGNALED(status)) {
          exit_status = 128 + WTERMSIG(status);
        }
      }
    }
    g_foreground_pgid = 0;
  } else {
    // Background execution - don't wait, just print PID. The job is reaped
    // later by reap_background_jobs().
    printf("[%d]\n", (int)pids[num_cmds - 1]);
    fflush(stdout);
  }

  free(pids);
  free(pipe_fds);
  return exit_status;
}

/**
 * @brief Collect background jobs that have finished
 *
 * Without this, every finished background process would stay a zombie until
 * the shell exits. Called before each prompt, when no foreground job runs.
 */
static void reap_background_jobs(void) {
  int status;
  pid_t pid;
  while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
    printf("[%d] Done\n", (int)pid);
  }
  fflush(stdout);
}

/**
 * @brief Main shell REPL loop
 * @return Exit status
 */
int shell_main(void) {
  char line[MAX_LINE_LEN];
  int exit_status = 0;
  // Like other shells, only prompt when a person is typing. This keeps the
  // output clean when commands come from a file or a pipe.
  bool interactive = isatty(STDIN_FILENO);

  setup_signal_handlers();

  while (1) {
    // Reset interrupt flag
    g_interrupted = 0;

    reap_background_jobs();

    // Print prompt
    if (interactive) {
      printf("shell> ");
      fflush(stdout);
    }

    // Read command line
    if (!fgets(line, sizeof(line), stdin)) {
      if (ferror(stdin) && errno == EINTR) {
        clearerr(stdin); // Ctrl+C at the prompt
        if (interactive)
          printf("\n");
        continue;
      }
      if (ferror(stdin))
        perror("fgets");
      if (interactive)
        printf("\n");
      break; // EOF (Ctrl+D) or read error
    }

    // Remove newline
    size_t len = strlen(line);
    if (len > 0 && line[len - 1] == '\n') {
      line[len - 1] = '\0';
    } else if (!feof(stdin)) {
      // The line did not fit in the buffer: discard the rest of it rather
      // than running its tail as a separate command.
      int c;
      while ((c = getchar()) != EOF && c != '\n') {
      }
      fprintf(stderr, "Line too long (limit %d characters)\n",
              MAX_LINE_LEN - 1);
      exit_status = 1;
      continue;
    }

    // Skip empty lines
    if (strlen(line) == 0)
      continue;

    // Handle built-in commands
    if (strcmp(line, "exit") == 0) {
      break;
    }

    // Parse command
    pipeline_t pipeline;
    if (parse_command(line, &pipeline) == -1) {
      fprintf(stderr, "Parse error\n");
      exit_status = 2;
      continue;
    }

    if (pipeline.num_commands == 0) {
      continue;
    }

    // Execute pipeline
    exit_status = execute_pipeline(&pipeline);
    free_pipeline(&pipeline);

    // Check for interrupt
    if (g_interrupted) {
      g_interrupted = 0;
    }
  }

  return exit_status;
}

/**
 * @brief Main entry point
 */
int main(void) { return shell_main(); }

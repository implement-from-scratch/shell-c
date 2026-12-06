# Process Groups

Process groups are a Unix mechanism for organizing related processes. They're essential for signal delivery and job control. When you press Ctrl+C, the terminal sends a signal to the entire foreground process group, not just one process. This chapter explains how process groups work and how the shell uses them.

## What is a Process Group

A process group is a collection of related processes that share a common process group ID (PGID). Processes in the same group can receive signals together. This is useful for pipelines: when you interrupt a pipeline, you want all processes in it to stop, not just one.

Each process belongs to exactly one process group. The process group ID is just a number, typically the process ID of the group leader (the first process in the group). Process groups are independent of the process hierarchy: a parent and child can be in different groups.

The kernel uses process groups to determine which processes should receive terminal generated signals. When you press Ctrl+C, the terminal driver sends SIGINT to the foreground process group. All processes in that group receive the signal.

## Creating Process Groups

The shell creates a new process group for each pipeline. The first process in the pipeline becomes the group leader, and every later command joins its group:

```258:265:src/shell.c
    pids[i] = pid;
    if (pgid == 0)
      pgid = pid; // The first command leads the pipeline's process group
    setpgid(pid, pgid);

    // Only foreground pipelines receive the SIGINT the shell forwards.
    if (!background)
      g_foreground_pgid = pgid;
```

The `setpgid(pid, pgid)` call moves process `pid` into group `pgid`. For the first command `pgid` is its own process ID, which makes it the leader of a new group.

There is a race: after `fork()`, either the parent or the child may run first. If the child runs `exec` before the parent has called `setpgid`, the new program starts in the wrong group for a moment. The standard solution, used here, is to make the same call in both processes. Whichever runs first does the work, and the second call changes nothing.

## Process Group Inheritance

When a process forks, the child initially belongs to the same process group as the parent. This is why the shell must explicitly create new groups. Without `setpgid()`, all child processes would remain in the shell's process group, and Ctrl+C would kill the shell itself.

The child therefore joins the group itself, first thing after `fork()`, and resets its signal handling:

```148:157:src/shell.c
  if (pid == 0) {
    // Child process. All commands of a pipeline share one process group, so
    // that SIGINT reaches every one of them. The parent makes the same
    // setpgid call; whichever runs first wins the race harmlessly.
    setpgid(0, pgid);

    // The shell catches SIGINT and ignores SIGTSTP. Ignored signals stay
    // ignored across exec, so restore the defaults for the new program.
    signal(SIGINT, SIG_DFL);
    signal(SIGTSTP, SIG_DFL);
```

`setpgid(0, 0)` (for the first command, where `pgid` is still 0) means "make me the leader of a new group". Resetting the signals matters because `exec` keeps signals that are ignored as ignored. Without it, every program started by the shell would ignore Ctrl+Z, just as the shell does.

## Foreground vs Background Groups

Background pipelines get their own process group too, but the shell never records it in `g_foreground_pgid`. When the user presses Ctrl+C, the shell forwards SIGINT only to the foreground group, so background jobs keep running.

Finished background jobs are collected before each prompt with `waitpid(-1, &status, WNOHANG)`, which prints `[pid] Done`. Without this, each finished background process would remain a zombie until the shell exits.

A more complete implementation would also track background groups in a job table. This would enable job control features like bringing background jobs to the foreground.

## Signal Delivery to Process Groups

When the user presses Ctrl+C, the terminal sends SIGINT to the foreground process group. The shell's signal handler then forwards this signal:

```27:33:src/shell.c
static void sigint_handler(int sig) {
  (void)sig;
  g_interrupted = 1;
  if (g_foreground_pgid > 0) {
    kill(-(pid_t)g_foreground_pgid, SIGINT);
  }
}
```

The `kill(-g_foreground_pgid, SIGINT)` call sends SIGINT to all processes in the group. The negative process group ID tells `kill()` to send to the entire group, not just one process.

This ensures that all processes in a pipeline receive the interrupt signal. If only one process received it, the others would continue running, which is not the desired behavior.

## Process Group Lifecycle

Process groups are created when a foreground pipeline starts and destroyed when all processes in the group exit. The kernel automatically cleans up empty process groups.

The shell tracks the foreground group ID in `g_foreground_pgid`. This is set when the first process in a foreground pipeline is created and cleared when the pipeline completes:

```298:302:src/shell.c
    g_foreground_pgid = 0;
  } else {
    // Background execution - don't wait, just print PID. The job is reaped
    // later by reap_background_jobs().
    printf("[%d]\n", (int)pids[num_cmds - 1]);
```

After waiting for foreground processes, the shell clears the foreground group ID. This ensures the signal handler doesn't try to signal a group that no longer exists. A background pipeline never sets it.

## Job Control Concepts

Full job control would require more sophisticated process group management. A job is a pipeline or command that can be managed as a unit. Jobs can be:
- Brought to the foreground
- Sent to the background
- Suspended and resumed
- Listed and tracked

The current implementation doesn't provide job control, but process groups are the foundation for it. To implement job control, you'd need to:
- Track all process groups (foreground and background)
- Maintain a job table
- Implement `fg` and `bg` built-in commands
- Handle SIGTSTP (Ctrl+Z) to suspend jobs
- Manage terminal ownership

This is beyond the scope of the basic shell, but understanding process groups is the first step toward implementing these features.

## Terminal Control

Process groups are also used for terminal control. The terminal has a notion of the foreground process group, which is the group that currently "owns" the terminal. Only the foreground group can read from the terminal.

When a process group becomes foreground, it receives SIGCONT if it was stopped. When it loses foreground status, it receives SIGHUP if the terminal disconnects. The shell doesn't implement these features, but they rely on process groups.

## Race Conditions

There's a subtle race condition in process group setup. The parent calls `setpgid()` on the child, but the child might also need to call it. If they both call it at the same time, they might conflict.

The standard solution is to call `setpgid()` in both parent and child, but use the child's actual PID (which is 0 in the child). This ensures they're both trying to set the same group ID, and the kernel handles any conflicts.

The current implementation avoids this by only calling `setpgid()` in the parent. This works because the parent waits a bit before the child starts executing, but it's not ideal. A more robust implementation would call it in both places.

## Process Group IDs

Process group IDs are just numbers. They're typically the process ID of the group leader, but this isn't required. Any process ID can be used as a group ID, as long as a process with that ID exists or existed.

When the group leader exits, the group ID doesn't change. The group continues to exist as long as any process remains in it. This allows processes to outlive their group leader, which is useful for daemons and background jobs.

## Why Process Groups Matter

Process groups enable coordinated signal delivery. Without them, you'd have to send signals to each process individually, and you'd risk missing some or sending to the wrong ones. With process groups, one signal goes to all processes in the group automatically.

They also enable job control, which is a powerful feature for managing long running tasks. Even though the current shell doesn't implement full job control, the process group infrastructure is in place.

Process groups are one of those Unix features that seem simple but enable complex behaviors. They're the foundation for signal delivery, job control, and terminal management. Understanding them is essential for building robust shell implementations.

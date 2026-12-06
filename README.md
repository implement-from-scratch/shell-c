# Unix-Style Shell Implementation

A minimal Unix-style shell implementation in C supporting pipes, I/O redirection, background execution, and signal handling.

## Architecture Overview

The shell consists of three main components:

- **Parser** (`src/parser.c`): Tokenizes command lines and builds pipeline structures
- **Shell Core** (`src/shell.c`): Implements REPL loop, process execution, and I/O redirection
- **Header** (`include/shell.h`): Defines data structures and function interfaces

The shell uses standard Unix process control primitives (`fork`, `execvp`, `waitpid`) to execute commands and manage pipelines.

## Read-Eval-Print Loop (REPL) Flowchart

```
                    ┌─────────────────┐
                    │   Shell Start   │
                    └────────┬────────┘
                             │
                             ▼
                    ┌─────────────────┐
                    │ Setup Signal    │
                    │   Handlers      │
                    └────────┬────────┘
                             │
                             ▼
                    ┌─────────────────┐
                    │  Print Prompt   │
                    │   "shell> "     │
                    └────────┬────────┘
                             │
                             ▼
                    ┌─────────────────┐
                    │  Read Command   │
                    │   Line (fgets)  │
                    └────────┬────────┘
                             │
                ┌────────────┴────────────┐
                │                         │
                ▼                         ▼
        ┌───────────────┐        ┌──────────────┐
        │   EOF (Ctrl+D)│        │  Read Error  │
        └───────┬───────┘        └──────┬───────┘
                │                       │
                │                       │
                └───────────┬───────────┘
                            │
                            ▼
                    ┌─────────────────┐
                    │  Remove Newline │
                    └────────┬────────┘
                             │
                             ▼
                    ┌─────────────────┐
                    │  Empty Line?    │
                    └────────┬────────┘
                             │
                ┌────────────┴────────────┐
                │                         │
                YES                       NO
                │                         │
                │                         ▼
                │                ┌─────────────────┐
                │                │  Built-in cmd?  │
                │                │  (e.g., exit)  │
                │                └────────┬────────┘
                │                         │
                │            ┌────────────┴────────────┐
                │            │                         │
                │            YES                       NO
                │            │                         │
                │            │                         ▼
                │            │                ┌─────────────────┐
                │            │                │  Parse Command  │
                │            │                │  (parse_command)│
                │            │                └────────┬────────┘
                │            │                         │
                │            │            ┌────────────┴────────────┐
                │            │            │                         │
                │            │            Parse Error              Success
                │            │            │                         │
                │            │            │                         ▼
                │            │            │                ┌─────────────────┐
                │            │            │                │  Execute        │
                │            │            │                │  Pipeline       │
                │            │            │                │(execute_pipeline)│
                │            │            │                └────────┬────────┘
                │            │            │                         │
                │            │            │                         ▼
                │            │            │                ┌─────────────────┐
                │            │            │                │  Create Pipes   │
                │            │            │                │  (N-1 pipes for │
                │            │            │                │   N commands)   │
                │            │            │                └────────┬────────┘
                │            │            │                         │
                │            │            │                         ▼
                │            │            │                ┌─────────────────┐
                │            │            │                │  For Each Cmd:  │
                │            │            │                │  - fork()       │
                │            │            │                │  - dup2() pipes │
                │            │            │                │  - setup I/O    │
                │            │            │                │  - execvp()     │
                │            │            │                └────────┬────────┘
                │            │            │                         │
                │            │            │                         ▼
                │            │            │                ┌─────────────────┐
                │            │            │                │  Background?    │
                │            │            │                └────────┬────────┘
                │            │            │                         │
                │            │            │            ┌────────────┴────────────┐
                │            │            │            │                         │
                │            │            │            YES                       NO
                │            │            │            │                         │
                │            │            │            │                         ▼
                │            │            │            │                ┌─────────────────┐
                │            │            │            │                │  waitpid() for  │
                │            │            │            │                │  all children   │
                │            │            │            │                └────────┬────────┘
                │            │            │            │                         │
                │            │            │            │                         ▼
                │            │            │            │                ┌─────────────────┐
                │            │            │            │                │  Get Exit       │
                │            │            │            │                │  Status         │
                │            │            │            │                └────────┬────────┘
                │            │            │            │                         │
                │            │            │            │                         │
                │            │            │            └────────────┬────────────┘
                │            │            │                         │
                │            │            │                         │
                │            │            └────────────┬────────────┘
                │            │                         │
                │            │                         │
                │            └────────────┬────────────┘
                │                         │
                │                         │
                └─────────────┬───────────┘
                              │
                              │
                              ▼
                    ┌─────────────────┐
                    │  Check SIGINT   │
                    │  (Ctrl+C)       │
                    └────────┬────────┘
                             │
                             │
                             ▼
                    ┌─────────────────┐
                    │  Loop Back to   │
                    │  Print Prompt   │
                    └─────────────────┘
```

## Memory Layout

```
┌─────────────────────────────────────────────────────────┐
│                    Stack Segment                         │
│  ┌───────────────────────────────────────────────────┐  │
│  │  shell_main() stack frame                         │  │
│  │  - line[MAX_LINE_LEN] (4096 bytes)                │  │
│  │  - pipeline_t structure                           │  │
│  │  - Local variables                                │  │
│  └───────────────────────────────────────────────────┘  │
│                                                          │
│  ┌───────────────────────────────────────────────────┐  │
│  │  execute_pipeline() stack frame                   │  │
│  │  - pids[] array (pointer to heap)                 │  │
│  │  - pipe_fds[][] array (pointer to heap)           │  │
│  └───────────────────────────────────────────────────┘  │
└─────────────────────────────────────────────────────────┘
                            │
                            ▼
┌─────────────────────────────────────────────────────────┐
│                    Heap Segment                          │
│  ┌───────────────────────────────────────────────────┐  │
│  │  pipeline_t.commands[]                            │  │
│  │  ┌─────────────┐  ┌─────────────┐  ┌───────────┐ │  │
│  │  │ command_t   │  │ command_t   │  │ command_t │ │  │
│  │  │ - argv[]    │  │ - argv[]    │  │ - argv[]  │ │  │
│  │  │ - input_f   │  │ - input_f   │  │ - input_f │ │  │
│  │  │ - output_f  │  │ - output_f  │  │ - output_f│ │  │
│  │  └─────────────┘  └─────────────┘  └───────────┘ │  │
│  └───────────────────────────────────────────────────┘  │
│                                                          │
│  ┌───────────────────────────────────────────────────┐  │
│  │  Token strings (from parser)                      │  │
│  │  - argv[0], argv[1], ... (char*)                  │  │
│  │  - input_file, output_file (char*)                │  │
│  └───────────────────────────────────────────────────┘  │
│                                                          │
│  ┌───────────────────────────────────────────────────┐  │
│  │  Process ID arrays                                │  │
│  │  - pids[] (pid_t*)                                 │  │
│  │  - pipe_fds[][] (int[2]*)                         │  │
│  └───────────────────────────────────────────────────┘  │
└─────────────────────────────────────────────────────────┘
                            │
                            ▼
┌─────────────────────────────────────────────────────────┐
│              Kernel Space (File Descriptors)             │
│  ┌───────────────────────────────────────────────────┐  │
│  │  Process File Descriptor Table                   │  │
│  │  0: stdin  → terminal                             │  │
│  │  1: stdout → terminal (or pipe/file)              │  │
│  │  2: stderr → terminal                             │  │
│  │  3: pipe[0] → read end                            │  │
│  │  4: pipe[1] → write end                            │  │
│  │  ...                                               │  │
│  └───────────────────────────────────────────────────┘  │
└─────────────────────────────────────────────────────────┘
```

## How it Works

### 1. Command Parsing

The parser tokenizes the input line and identifies:
- Command arguments (space-separated tokens)
- Pipe operators (`|`)
- Redirection operators (`<`, `>`, `>>`)
- Background execution (`&`)

The parser builds a `pipeline_t` structure containing an array of `command_t` structures.

### 2. Pipeline Execution

For a pipeline like `cmd1 | cmd2 | cmd3`:

1. **Create Pipes**: Allocate N-1 pipes for N commands
2. **Fork Processes**: Create child process for each command; all of them join one process group led by the first
3. **Setup I/O**: Use `dup2()` to redirect stdin/stdout through pipes, then close every pipe descriptor (a stray copy of a pipe end keeps readers from seeing EOF and writers from getting SIGPIPE)
4. **Execute**: Call `execvp()` to replace child process image
5. **Wait**: Parent closes its pipe ends and waits for all children (unless background)

### 3. I/O Redirection

- **Input** (`<`): Opens file and duplicates to `STDIN_FILENO`
- **Output** (`>`): Opens file (truncate) and duplicates to `STDOUT_FILENO`
- **Append** (`>>`): Opens file (append) and duplicates to `STDOUT_FILENO`

Redirection takes precedence over pipes when both are specified.

### 4. Signal Handling

- **SIGINT (Ctrl+C)**: Handler forwards the signal to the foreground pipeline's process group, so every command in the pipeline stops
- The shell itself keeps running and continues the REPL loop
- Background pipelines have their own process group and are not affected by Ctrl+C
- Children restore default handling of SIGINT and SIGTSTP before `exec`

### 5. Background Execution

Commands ending with `&` execute in background:
- Parent does not wait for completion
- Process ID is printed
- Shell immediately returns to prompt
- Finished background jobs are reaped before the next prompt and reported as `[pid] Done`

## Building and Testing

Linux or macOS. Requires a C11 compiler and `make`. CI runs on Ubuntu.

```bash
make build                # ./shell
make run                  # start the shell
make test                 # unit tests in tests/test_*.c
make test-one T=parser    # one unit test
make integration-test     # run ./shell on scripted input
make check                # format-check, cppcheck, unit and integration tests
make sanitize             # tests under ASan and UBSan
make valgrind             # tests and the shell under valgrind
make docker-check         # check and sanitize inside the Dockerfile's image (Linux, CI tools)
```

Formatting uses `clang-format` 18.1.8 (`pipx install clang-format==18.1.8`), the version CI pins.

Example session:

```
shell> ls -la
shell> echo hello | grep h
shell> ls > output.txt
shell> sort < output.txt | head -n 3
shell> sleep 5 &
shell> exit
```

The prompt is only printed when standard input is a terminal, so `./shell < script.txt` runs a file of commands and prints only their output. The shell exits with the status of the last command.

## Features

- Process control (`fork`, `execvp`, `waitpid`)
- Pipeline execution (`|`)
- Input redirection (`<`)
- Output redirection (`>`, `>>`)
- Background execution (`&`)
- Signal handling (SIGINT/Ctrl+C)
- Command parsing and tokenization

## Limitations

This is a teaching shell. Some things it deliberately leaves out:

- Quotes group words into one argument but are not removed: `echo "a b"` prints `"a b"`.
- Operators must be separated by spaces: `ls|wc` is one word, `ls | wc` is a pipeline.
- The only built-in is `exit`. There is no `cd`, variables, globbing, or `;`, `&&`, `||`.
- No job control: no `fg`, `bg`, or `jobs`, and the terminal is never handed to a job with `tcsetpgrp()`.

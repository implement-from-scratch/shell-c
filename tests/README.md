# Tests

- `test_parser.c`, `test_memory.c`: unit tests for `src/parser.c`, including
  inputs that must be rejected (`ls |`, `ls | | wc`, `cat <`) without leaking.
  `make sanitize` runs them with LeakSanitizer.
- `integration.sh`: runs `./shell` on scripted input and checks output, exit
  status, and behaviour: pipelines of two and three commands, `yes | head -n 1`
  finishing (it hangs if any process holds a stray pipe end), redirection,
  unknown commands (status 127), parse errors, `exit`, background jobs being
  reaped, and SIGINT stopping every command of a pipeline while the shell
  keeps running.

```bash
make test                 # all unit tests
make test-one T=parser    # only tests/test_parser.c
make integration-test     # integration.sh against ./shell
make sanitize             # everything under ASan and UBSan
make valgrind             # unit tests and the shell under valgrind
```

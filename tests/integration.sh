#!/bin/sh
# Integration tests: feed command lines to the shell and check what it does.
# Usage: tests/integration.sh ./shell [wrapper...]
# A wrapper (for example "valgrind --error-exitcode=1") runs the shell.
set -u

SHELL_BIN=$1
shift
case "$SHELL_BIN" in
    /*) ;;
    *) SHELL_BIN="$(pwd)/$SHELL_BIN" ;;
esac

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
cd "$WORK" || exit 1

failures=0
fail() {
    echo "FAIL: $1"
    failures=$((failures + 1))
}
pass() {
    echo "ok:   $1"
}

expect_out() {
    desc=$1
    expected=$2
    if [ "$STATUS" -eq 124 ]; then
        fail "$desc: shell did not finish"
    elif [ "$OUT" = "$expected" ]; then
        pass "$desc"
    else
        fail "$desc: expected '$expected', got '$OUT' (stderr: '$ERR')"
    fi
}

# launch: run the shell (under the wrapper, if one was given) on script.txt.
# It is always started as "launch &", and exec makes the background subshell
# become the shell, so $! is the shell's own process ID (needed to signal it).
if [ $# -gt 0 ]; then
    WRAPPER="$*"
    eval "launch() { exec $WRAPPER \"\$SHELL_BIN\" < script.txt > out.txt 2> err.txt; }"
else
    launch() { exec "$SHELL_BIN" < script.txt > out.txt 2> err.txt; }
fi

# Run the shell on a script with a time limit in seconds.
# Sets OUT, ERR, and STATUS (124 if the shell had to be killed).
run_shell() {
    limit=$1
    printf '%s\n' "$2" > script.txt
    launch &
    pid=$!
    waited=0
    while kill -0 "$pid" 2> /dev/null; do
        if [ "$waited" -ge $((limit * 10)) ]; then
            pkill -9 -P "$pid" 2> /dev/null
            kill -9 "$pid" 2> /dev/null
            wait "$pid" 2> /dev/null
            STATUS=124
            OUT=$(cat out.txt)
            ERR=$(cat err.txt)
            return
        fi
        sleep 0.1
        waited=$((waited + 1))
    done
    wait "$pid"
    STATUS=$?
    OUT=$(cat out.txt)
    ERR=$(cat err.txt)
}

# --- simple commands -------------------------------------------------------

run_shell 10 "echo hello"
expect_out "runs a command" "hello"

run_shell 10 "echo one two   three"
expect_out "splits arguments on spaces" "one two three"

run_shell 10 "# a comment
echo after comment"
expect_out "skips comment lines" "after comment"

# --- pipelines -------------------------------------------------------------

printf 'pear\napple\nfig\n' > fruit.txt
run_shell 10 "sort < fruit.txt | head -n 2"
expect_out "two-stage pipeline with input redirection" "apple
fig"

seq 1 1000 > numbers.txt
run_shell 10 "cat numbers.txt | grep 7 | wc -l"
# Expected value from the system's own wc: BSD wc pads its output, GNU wc does not.
expect_out "three-stage pipeline" "$(grep 7 numbers.txt | wc -l)"

# If any process keeps a copy of a pipe's read end, yes never gets SIGPIPE
# after head exits, and this never finishes.
run_shell 10 "yes | head -n 1"
expect_out "writer stops when the reader exits" "y"

run_shell 10 "yes | cat | head -n 2"
expect_out "middle stage sees EOF" "y
y"

# --- redirection -----------------------------------------------------------

run_shell 10 "echo first > out1.txt
echo second >> out1.txt
cat < out1.txt"
expect_out "> truncates, >> appends, < reads" "first
second"

run_shell 10 "echo replaced > out1.txt
cat out1.txt"
expect_out "> truncates an existing file" "replaced"

# --- exit status and errors ------------------------------------------------

run_shell 10 "false"
if [ "$STATUS" -eq 1 ]; then pass "exit status of last command"; else fail "exit status: got $STATUS, expected 1"; fi

run_shell 10 "no_such_command_xyz"
if [ "$STATUS" -eq 127 ] && echo "$ERR" | grep -q "no_such_command_xyz"; then
    pass "unknown command reports an error and status 127"
else
    fail "unknown command: status $STATUS, stderr '$ERR'"
fi

run_shell 10 "ls |
echo still running"
if [ "$OUT" = "still running" ] && echo "$ERR" | grep -q "Parse error"; then
    pass "parse error is reported and the shell continues"
else
    fail "parse error: out '$OUT', stderr '$ERR'"
fi

run_shell 10 "echo bye
exit
echo not reached"
expect_out "exit stops the shell" "bye"

# --- background jobs -------------------------------------------------------

run_shell 10 "sleep 0.2 &
sleep 0.6
echo after"
if echo "$OUT" | grep -q '^\[[0-9][0-9]*\]$' && echo "$OUT" | grep -q '^\[[0-9][0-9]*\] Done$' &&
    [ "$(echo "$OUT" | tail -n 1)" = "after" ]; then
    pass "background job is started and reaped"
else
    fail "background job: '$OUT'"
fi

# --- signals ---------------------------------------------------------------

# Ctrl+C must stop every command of the foreground pipeline, not only the
# first, and must not stop the shell.
printf 'sleep 30 | sleep 30\necho survived\n' > script.txt
launch &
pid=$!
sleep 1
kill -INT "$pid" 2> /dev/null
waited=0
while kill -0 "$pid" 2> /dev/null && [ "$waited" -lt 100 ]; do
    sleep 0.1
    waited=$((waited + 1))
done
if kill -0 "$pid" 2> /dev/null; then
    pkill -9 -P "$pid" 2> /dev/null
    kill -9 "$pid" 2> /dev/null
    wait "$pid" 2> /dev/null
    fail "SIGINT did not stop the whole pipeline within 10 seconds"
else
    wait "$pid"
    if [ "$(cat out.txt)" = "survived" ]; then
        pass "SIGINT stops the foreground pipeline and the shell continues"
    else
        fail "SIGINT: unexpected output '$(cat out.txt)'"
    fi
fi

if [ "$failures" -ne 0 ]; then
    echo "$failures integration test(s) failed."
    exit 1
fi
echo "All integration tests passed."

# Development environment matching CI (Ubuntu 24.04, gcc, clang, cppcheck,
# valgrind, clang-format 18.1.8). Used by .devcontainer and `make docker-check`.
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        build-essential clang cppcheck valgrind gdb git make pipx ca-certificates \
    && rm -rf /var/lib/apt/lists/*

# Same clang-format version as CI, so formatting never differs.
ENV PIPX_HOME=/opt/pipx PIPX_BIN_DIR=/usr/local/bin
RUN pipx install clang-format==18.1.8

WORKDIR /work

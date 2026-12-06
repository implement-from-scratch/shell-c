#!/usr/bin/env python3
"""Checks that the code shown in docs/ is the code in the repository.

Guides quote their source code. When the code changes, a quoted block can
silently go stale. This script fails if one has.

Three kinds of fenced block are understood:

  ```c  /  ```rust
      Every run of lines between elisions must appear, in order and without
      gaps, in some source file of that language. A line containing "..."
      is an elision: it stands for code left out. Indentation, spacing, and
      blank lines are ignored, so an excerpt may be dedented.

  ```START:END:path
      The block must equal lines START to END (1-based, inclusive) of path,
      ignoring trailing whitespace.

  ```c example  /  ```rust example
      Illustrative code that is not in the repository (for example, how a
      caller would use an API). Not checked.

Other blocks (text, bash, diagrams) are not checked.

Usage: scripts/check_doc_snippets.py [repo root]   (default: current dir)
"""
import os
import re
import sys

LANGUAGES = {
    "c": (".c", ".h"),
    "rust": (".rs",),
}
SOURCE_DIRS = ("src", "include", "tests", "examples")
FENCE = re.compile(r"^(\s*)```(.*)$")
ANCHOR = re.compile(r"^(\d+):(\d+):(\S+)$")


def normalize(line):
    return " ".join(line.split())


def is_elision(line):
    return "..." in line


def code_lines(text):
    """Normalized non-blank lines of a source file."""
    return [n for n in (normalize(line) for line in text.splitlines()) if n]


def find_blocks(path):
    """Yields (start line, info string, lines) for each fenced block."""
    with open(path, encoding="utf-8") as f:
        lines = f.read().splitlines()
    i = 0
    while i < len(lines):
        m = FENCE.match(lines[i])
        if not m:
            i += 1
            continue
        indent, info = m.group(1), m.group(2).strip()
        start = i + 1
        body = []
        i += 1
        while i < len(lines) and not lines[i].strip().startswith("```"):
            line = lines[i]
            body.append(line[len(indent):] if line.startswith(indent) else line)
            i += 1
        yield start, info, body
        i += 1  # closing fence


def segments(body):
    """Splits a block into runs of normalized lines between elisions."""
    runs = [[]]
    for line in body:
        if is_elision(line):
            runs.append([])
        elif line.strip():
            runs[-1].append(normalize(line))
    return [run for run in runs if run]


def contains(haystack, needle):
    n = len(needle)
    first = needle[0]
    for i in range(len(haystack) - n + 1):
        if haystack[i] == first and haystack[i:i + n] == needle:
            return True
    return False


def longest_prefix(sources, needle):
    """How many leading lines of needle appear together somewhere."""
    best = 0
    for lines in sources.values():
        for i, line in enumerate(lines):
            if line != needle[0]:
                continue
            k = 0
            while k < len(needle) and i + k < len(lines) and lines[i + k] == needle[k]:
                k += 1
            best = max(best, k)
    return best


def load_sources(root):
    by_ext = {}
    for top in SOURCE_DIRS:
        base = os.path.join(root, top)
        for dirpath, _, files in os.walk(base):
            for name in files:
                ext = os.path.splitext(name)[1]
                path = os.path.join(dirpath, name)
                try:
                    with open(path, encoding="utf-8") as f:
                        by_ext.setdefault(ext, {})[os.path.relpath(path, root)] = code_lines(f.read())
                except (UnicodeDecodeError, OSError):
                    continue
    return by_ext


def check(root):
    docs = os.path.join(root, "docs")
    if not os.path.isdir(docs):
        print("No docs/ directory.")
        return 0
    sources = load_sources(root)
    failures = 0
    checked = 0
    for name in sorted(os.listdir(docs)):
        if not name.endswith(".md"):
            continue
        doc = os.path.join(docs, name)
        rel_doc = os.path.relpath(doc, root)
        for start, info, body in find_blocks(doc):
            words = info.split()
            if not words:
                continue
            anchor = ANCHOR.match(words[0])
            if anchor:
                checked += 1
                first, last, path = int(anchor.group(1)), int(anchor.group(2)), anchor.group(3)
                try:
                    with open(os.path.join(root, path), encoding="utf-8") as f:
                        lines = f.read().splitlines()
                except OSError:
                    print(f"{rel_doc}:{start}: {path} does not exist")
                    failures += 1
                    continue
                want = [line.rstrip() for line in lines[first - 1:last]]
                got = [line.rstrip() for line in body]
                if want != got:
                    print(f"{rel_doc}:{start}: block differs from {path}:{first}-{last}")
                    failures += 1
                continue
            language = words[0].lower()
            if language not in LANGUAGES or "example" in words[1:]:
                continue
            checked += 1
            pool = {}
            for ext in LANGUAGES[language]:
                pool.update(sources.get(ext, {}))
            for run in segments(body):
                if any(contains(lines, run) for lines in pool.values()):
                    continue
                k = longest_prefix(pool, run)
                print(f"{rel_doc}:{start}: not found in the {language} sources:")
                print(f"    {run[k] if k < len(run) else run[-1]}")
                if k:
                    print(f"    (the {k} line(s) before it match)")
                failures += 1
                break
    if failures:
        print(f"{failures} of {checked} code block(s) do not match the source.")
        print("Fix the block, or mark illustrative code with: ```c example")
        return 1
    print(f"All {checked} checked code block(s) match the source.")
    return 0


if __name__ == "__main__":
    sys.exit(check(sys.argv[1] if len(sys.argv) > 1 else "."))

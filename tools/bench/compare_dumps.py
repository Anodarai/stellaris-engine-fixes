"""Compare two gamestate dumps (debug_dumpgamestate, headless.py --dump-gamestate) line by line.

Prints "identical" and exits 0, or prints the number of differing lines with the first few, each with
the path of enclosing keys, and exits 1. --ignore REGEX (repeatable) skips lines matching it in both.
"""

import argparse
from pathlib import Path
import re
import sys


def read_lines(path, ignore):
    text = Path(path).read_bytes().decode("utf-8", errors="replace")
    return [line for line in text.splitlines() if not any(pattern.search(line) for pattern in ignore)]


def key_path(lines, index):
    """The keys of the blocks enclosing line `index` ("country > 12 > budget")."""
    stack = []
    for line in lines[:index]:
        opened = re.match(r"\s*([\w.:@-]+)\s*=\s*\{\s*$", line)
        if opened:
            stack.append(opened[1])
        elif re.match(r"\s*\{\s*$", line):
            stack.append("{")
        elif re.match(r"\s*\}\s*$", line) and stack:
            stack.pop()
    return " > ".join(stack[-6:])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("a", type=Path)
    parser.add_argument("b", type=Path)
    parser.add_argument("--ignore", action="append", default=[], help="skip lines matching this regex")
    parser.add_argument("--show", type=int, default=10, help="differences to print")
    args = parser.parse_args()
    ignore = [re.compile(pattern) for pattern in args.ignore]
    a, b = read_lines(args.a, ignore), read_lines(args.b, ignore)
    differing = [i for i in range(min(len(a), len(b))) if a[i] != b[i]]
    if not differing and len(a) == len(b):
        print(f"identical: {len(a)} lines")
        return 0
    print(f"{len(differing)} differing lines; {len(a)} and {len(b)} lines")
    for i in differing[: args.show]:
        print(f"line {i + 1} ({key_path(a, i)}):\n  - {a[i].strip()}\n  + {b[i].strip()}")
    if len(a) != len(b) and (not differing or len(differing) < args.show):
        print(f"one dump ends at line {min(len(a), len(b))}")
    return 1


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Where two state traces (KF_TRACE) part: each region's first differing update.

    scripts/trace_diff.py A/trace.txt B/trace.txt     exit 0 when equal
"""

import sys
from pathlib import Path


def read(path):
    lines = Path(path).read_text().splitlines()
    return lines[1].split()[1:], [line.split() for line in lines[2:]]


def differences(path_a, path_b):
    """{column: (update, tick)} of the first difference in each column, and the updates compared."""
    names_a, rows_a = read(path_a)
    names_b, rows_b = read(path_b)
    if names_a != names_b:
        raise ValueError(f"the regions differ: {names_a} and {names_b}")
    first = {}
    for row_a, row_b in zip(rows_a, rows_b):
        for name, a, b in zip(["update", "tick", *names_a], row_a, row_b):
            if a != b:
                first.setdefault(name, (int(row_a[0]), int(row_a[1])))
    if len(rows_a) != len(rows_b):
        first.setdefault("length", (len(rows_a), len(rows_b)))
    return first, min(len(rows_a), len(rows_b))


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    first, compared = differences(sys.argv[1], sys.argv[2])
    for name, (update, tick) in first.items():
        print(f"{name}: first differs at update {update}, tick {tick}")
    print(f"{compared} updates compared: {'differ' if first else 'equal'}")
    return 1 if first else 0


if __name__ == "__main__":
    sys.exit(main())

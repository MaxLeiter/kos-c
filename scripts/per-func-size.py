#!/usr/bin/env python3
"""Per-function size extractor for sdldz80 .map files.

Reads an sdldz80-produced .map, pairs `_<name>_start` / `_<name>_end`
symbols, and prints `<function> <bytes>` lines sorted by name.

Paired symbols are emitted by our AsmPrinter (Z80AsmPrinter.cpp) and
by KCC, so the same parser works on both toolchains.

asxxxx truncates the label column to 9 characters (`_foo_star` /
`_foo_end `). We key on the `_start` / `_end` suffix and reconstruct
the body name from whichever pair appears at matching addresses.

Usage:
    per-func-size.py <file.map>
"""
import re, sys, collections

# Match "     00001234  _name_sta" or "_name_end" from asxxxx map.
# Label column is 9 chars, so names >6 chars get truncated but suffix
# ("_sta"/"_end") is preserved because suffix is appended to our
# canonical `_name_start` / `_name_end`.
SYM_RE = re.compile(r'\b([0-9A-Fa-f]{8})\s+(_[A-Za-z0-9_]+?)(_sta|_start|_end)\b')

def parse(path):
    starts, ends = {}, {}
    with open(path) as f:
        for line in f:
            for m in SYM_RE.finditer(line):
                addr = int(m.group(1), 16)
                name = m.group(2)
                kind = m.group(3)
                if kind in ("_sta", "_start"):
                    starts[name] = addr
                else:
                    ends[name] = addr
    sizes = {}
    for name, s in starts.items():
        if name in ends:
            sizes[name] = ends[name] - s
    return sizes

def main(argv):
    if len(argv) != 2:
        print(f"usage: {argv[0]} <file.map>", file=sys.stderr)
        return 2
    sizes = parse(argv[1])
    for name in sorted(sizes):
        print(f"{name} {sizes[name]}")
    return 0

if __name__ == "__main__":
    sys.exit(main(sys.argv))

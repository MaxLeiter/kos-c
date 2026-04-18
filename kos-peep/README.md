# kos-peep

A standalone Z80 peephole optimizer, extracted from
[KCC](https://github.com/KnightOS/kcc) (the KnightOS fork of SDCC).

> **AI-generated prototype.** Part of the [kos-c](https://github.com/MaxLeiter/kos-c) experiment produced by Claude Code. The engine sources under `src/vendor/` are vendored from KCC (GPL-2.0); the shims, CLI, and CMake build are AI-generated and unaudited.

`kos-peep` reads Z80 assembly on stdin, applies KCC's peephole rules,
and writes the optimized asm to stdout. It has no dependency on
SDCC/KCC's frontend, iCode IR, or any of the rest of the compiler —
it's just the peephole engine plus the rule set, wrapped in a tiny CLI.

```
$ kos-peep < input.s > output.s
```

## Why

The new `kos-c` toolchain is built on LLVM, not on the SDCC codebase.
But KCC's peephole rules have been honed over many years of Z80 work,
and they produce noticeably tighter code than LLVM's generic peephole
passes do for this target. Running `kos-peep` as a post-pass on
LLVM-emitted Z80 asm gets us the best of both.

## Layout

```
kos-peep/
├── src/
│   ├── main.c                 # stdin→peephole→stdout driver
│   ├── shims/
│   │   ├── kos_peep_shim.h    # SDCC type / globals shim
│   │   └── kos_peep_shim.c    # port, options, werror stubs
│   └── vendor/                # unmodified-ish KCC engine sources
│       ├── SDCCpeeph.[ch]     # rule interpreter (~2300 LOC)
│       ├── peep.c             # Z80-specific helpers (notUsed, etc.)
│       ├── SDCChasht.[ch]     # hashtable
│       ├── SDCCset.[ch]       # linked-list set
│       └── NewAlloc.c         # Safe_* allocator wrappers
├── rules/
│   ├── peeph-z80.def          # ~2000 lines of Z80 peephole rules
│   ├── peeph.def              # generic rules
│   └── peeph.awk              # .def → .rul C-string-literal converter
├── tests/
│   ├── run.sh                 # diff kos-peep vs KCC reference
│   └── example*/              # .c input + KCC raw asm + KCC peeped + kos-peep peeped
├── CMakeLists.txt
├── LICENSE                    # GPL-2.0 (inherited from SDCC/KCC)
└── README.md
```

## Building

```
cmake -B build -S .
cmake --build build
```

Requires a C11 compiler and an `awk` to run the rule-text transformer
at build time.

## Testing

```
./tests/run.sh
```

Each `tests/example*/` directory holds:

- `foo.c` — the C source
- `foo.input.s` — KCC's pre-peephole asm (`kcc -mz80 --no-peep -S`)
- `foo.kcc-peeped.s` — KCC's post-peephole asm (reference)
- `foo.kos-peep.s` — kos-peep's output on the same input

The diff between `*.kcc-peeped.s` and `*.kos-peep.s` is pure cosmetic
(timestamps, one blank-line tab, `_foo_end::` label indent — see
_Known differences_ below).

## Provenance

All sources under `src/vendor/` are extracted from KCC at commit
`43911ceb704774d43dbe49a9d424ce0d0da7e3ec`. Original SDCC / KCC
authors retain copyright; `kos-peep` is licensed GPL-2.0 to match.

## What was dropped from KCC

- **Non-Z80 targets.** KCC's peephole engine carries branches for
  ds390, mcs51, gbz80, r2k, r3ka, tlcs90, z180. kos-peep hard-codes
  `IS_Z80` and leaves all the other-target branches dead. If KOS ever
  adds gbz80 / Rabbit / Z180 targets, flipping a single field in
  `z80_opts` re-enables those rule variants.
- **iCode-driven reassociation.** `peep.c`'s `isReturned()` inspected
  the enclosing FUNCTION iCode to infer return-type size. With no
  iCode available, kos-peep returns the conservative answer
  (any of `d/e/h/l` could be returned), which very occasionally blocks
  an otherwise-safe load elimination but is never wrong.
- **Volatile operand tracking.** SDCCpeeph.c's `notVolatile` rule
  checks `operand->isvolatile` on the source iCode. Without iCode
  every operand appears non-volatile to the engine, which is correct
  for the non-volatile case and unsafe-but-rare for the volatile
  case. KOS does not use `volatile` in its standard library today;
  revisit if that changes.
- **Peephole comments.** Default-off (matches KCC's output in
  non-verbose mode, which is what most downstream tools expect).
  Set `options.noPeepComments = 0` in the shim if you want them.
- **Peep-return pass.** Matches KCC default (`peepReturn = -1`).

## Input format contract

kos-peep matches KCC's `printLine` convention: every instruction line
in the internal line list is stored **without** leading whitespace
(KCC prepends the indenting tab only at write time). kos-peep's stdin
reader strips leading tabs/spaces on the way in and re-adds a tab on
the way out for anything that isn't a label, comment, or assembler
directive.

Per-function scope is determined by the `.function name, start, end`
directive KCC emits between functions. kos-peep chops the input at
those boundaries and runs the peephole engine on each chunk
separately — same as KCC's `genZ80Code` does per function. Without
that chopping, duplicate local labels like `00101$:` across functions
would collide in the engine's file-scope label-ref-count hash and
block rule 149 from eliminating them.

## Known cosmetic differences vs KCC

These show up in the example diffs but are not semantic:

1. Generation-timestamp line.
2. One blank line that KCC's `emit_raw` implicitly drops but retains
   as a bare tab on output.
3. `_foo_end::` label lines — KCC's emitter treats these as non-label
   in some paths (so they come out indented), kos-peep detects them
   as labels and emits them flush-left.

None of these affect the resulting assembled binary.

## Future enhancements

- **`-O0` pass-through mode.** When the kos-cc driver starts invoking
  kos-peep in the default pipeline, a `-O0` flag that makes kos-peep
  copy stdin→stdout unchanged would speed up dev builds. The driver
  can also just skip invoking kos-peep at `-O0`, so treat this as a
  convenience rather than a requirement — whichever is simpler for
  the driver to wire up.
- **Optional `-f <rules.def>` flag.** Rules are currently embedded in
  the binary. If we ever need to swap rule sets (e.g., per-target or
  per-optimization-level), accepting a `.def` file at runtime is a
  small addition. Not needed today.

# KCC: build, patches, and known issues

## Binary location

```
/Users/max/Documents/knightos/kcc/kcc
```

KCC is not distributed as a Homebrew formula. The harness defaults to that
path; override with the `KCC` environment variable if you build it
elsewhere.

## Build steps applied to the checkout

KCC (a fork of SDCC) was checked out at `/Users/max/Documents/knightos/kcc`
and built with:

```
cmake -DCMAKE_POLICY_VERSION_MINIMUM=3.5 .
make -j4
```

Two local patches were required on modern macOS:

1. **Boost include path.** The top-level `CMakeLists.txt` didn't add
   `${Boost_INCLUDE_DIRS}` to `include_directories()`, so the build
   failed on `<boost/graph/adjacency_list.hpp>`. A single-line
   `CMakeLists.txt` edit resolves it.
2. **Clang warnings-as-errors.** Apple's clang treats
   `-Wimplicit-function-declaration` and `-Wincompatible-function-pointer-types`
   as errors by default. Added `add_compile_options(
   -Wno-implicit-function-declaration
   -Wno-incompatible-function-pointer-types
   -Wno-int-conversion)` so the 25-year-old SDCC C compiles through.

These edits are local — re-running `cmake .` in the kcc tree will
preserve them if you don't reset the file.

## Output format notes

KCC emits SDCC-style assembly (`.module`, `.area`, `ld hl,#0x0005`) and
tries to invoke `scas` to turn it into an object file. On this host the
scas call fails because scas doesn't accept SDCC's `#` immediate syntax
— but by then the `.asm` file has already been written, so the harness
reads that instead, filters a few directives KCC added but modern
`sdasz80` rejects, and re-assembles through SDCC's toolchain.

The filter is implemented in `scripts/run-diff-tests.sh → filter_kcc_asm`:

- Drop `.area _RSEG (ABS)` / `.org 0x0000` — KCC puts function bodies in
  an absolute-origin segment that `sdasz80` won't let us relocate.
- Drop `.function <name>, <start>, <end>` pseudo-ops — not implemented
  by `sdasz80`.
- Rewrite IX/IY indexing: `(ix + 4)` → `4(ix)`, `(ix + -4)` → `-4(ix)`.
  KCC uses the former; `sdasz80` only accepts the latter.
- Inject `.globl __mulint` etc. for runtime helpers KCC references but
  doesn't declare.

## Calling convention

KCC defaults to SDCC's old **stack-calling** convention (arguments pushed
onto the stack right-to-left, caller cleans up). It does not honour
`--sdcccall=1`. The harness runtime (`kos_io.s`) and the re-compiled
SDCC runtime helpers (`runtime/sdcc-rt/*.rel`) are both built with
`sdcc --sdcccall 0` so everything links with a consistent ABI.

## Known bugs surfaced by the corpus

These are real KCC codegen bugs observed while building the corpus. The
harness surfaces them as stdout mismatches; we work around them in the
corpus by reshaping the C source.

| Symptom | Trigger | Corpus workaround |
| --- | --- | --- |
| `ld iy, #` / `ld hl, ()` — empty immediate references | Reusing a local across successive loop bodies, or a local `char buf[N]` used as a `strcpy` destination | Split each loop into its own function; use a `static` staging buffer (see `07_strings.c`, `03_loops.c`). |
| `Internal error` + SIGSEGV | Arrays of function pointers with an initialiser list | Pass function pointers through parameters / scalar locals only (see `05_funcptr.c` — the simplified form still ICEs KCC and is reported as `FAIL_COMPILE`). |
| Wrong arithmetic when the default `z80.lib` is linked | KCC objects flagged `sdcccall(0)`; SDCC's shipped `z80.lib` is `sdcccall(1)`. The linker only warns, so bad code is produced silently. | Compile SDCC's runtime helper sources with `--sdcccall 0` and link those `.rel` files instead of `z80.lib`. Implemented in `tests/harness/runtime/sdcc-rt/`. |

The 05_funcptr failure is currently the only test that the harness
can't run on the KCC side. It is a genuine KCC codegen issue — not a
harness shortcoming — and is exactly the sort of thing this differential
test setup is supposed to flag.

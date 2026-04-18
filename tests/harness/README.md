# Differential test harness

This directory holds the moving parts behind `scripts/run-diff-tests.sh`,
which compiles every C program under `tests/corpus/` with both KCC and
kos-cc, runs the linked images under a z80 emulator, and reports any
behavioural or code-size differences.

Layout:

```
tests/
├── corpus/                    one .c + one optional .expected per test
├── harness/
│   ├── runtime/
│   │   ├── crt0.s             CP/M-style startup (sets SP, copies
│   │   │                       initializers, runs _GSINIT, calls main)
│   │   ├── kos_io.s           stack-ABI putchar/puts/put_u16/put_i16
│   │   ├── kos_io.h           C header for the runtime
│   │   └── sdcc-rt/           __mulint, __divsint, __divulong, …
│   │                           recompiled from SDCC sources with
│   │                           `--sdcccall 0` so KCC (which uses the
│   │                           old stack ABI) can link against them.
│   ├── build/                 auto-created scratch: per-test subdirs
│   │                           holding cc/as/ld logs plus the final .bin
│   ├── local/                 staged copy of libscas + headers so z80e
│   │                           can link without a system-wide install
│   ├── EMULATOR.md            why z80e-zex, how to rebuild it
│   └── KCC.md                 how to build KCC on macOS, output quirks,
│                               and the list of known codegen bugs the
│                               harness currently works around or flags
└── ...
```

## Typical invocation

Baseline-only (the only mode that works today since `kos-cc` doesn't
exist yet):

```
scripts/run-diff-tests.sh
```

The stub `kos-cc` is created automatically the first time you run the
script. The stub always exits 2, so every test shows `SKIP` in the
kos-cc column while still producing a KCC baseline.

True differential mode — run SDCC in place of kos-cc to validate the
harness end-to-end:

```
KOSCC=$(command -v sdcc) scripts/run-diff-tests.sh
```

When kos-cc is built, point the env var at it:

```
KOSCC=/path/to/kos-cc scripts/run-diff-tests.sh
```

## What the columns mean

| Column | Meaning |
| --- | --- |
| `test` | Basename of the `.c` file under `tests/corpus/`. |
| `kcc` / `kos-cc` | `OK` if the compile + assemble + link + run all succeeded; else `FAIL_COMPILE`, `FAIL_ASSEMBLE`, or `FAIL_LINK`. `SKIP` means the stub kos-cc was used. |
| `match` | When `.expected` exists, `YES` means `kos-cc` matched the oracle and `NO` means it did not. Without `.expected`, `YES` means KCC and `kos-cc` produced identical stdout and `NO` means they differed. `base` / `BASE!` are baseline-only KCC rows with stubbed kos-cc. |
| `kcc sz` / `kos-cc sz` | Size of the ROM-resident linked footprint, summed from map-file areas below `_DATA=0x8000` (`_CODE`, `_HOME`, `_GSINIT`, `_INITIALIZER`, ...). This avoids counting the sparse hole up to RAM-backed data. |
| `delta` | `kos-cc sz − kcc sz` in bytes. Negative means kos-cc produced smaller code. |
| `expected` | Oracle tuple from `tests/corpus/<name>.expected` when present, otherwise `-`. |
| `kcc result` / `kos-cc result` | Actual runner tuples, usually `status:result` such as `1:4790`. |

Exit code is 0 iff every `kos-cc` run matched its oracle (`.expected`
when present, otherwise KCC), and every baseline-only KCC run matched
its oracle when present.

## How a test reaches the emulator

1. **Compile.** `sdcc --sdcccall 0` or `kcc -mz80` emits a `.asm` (KCC)
   or a `.rel` (SDCC). KCC-side .asm is filtered — see `KCC.md`.
2. **Assemble** with `sdasz80`.
3. **Link** with `sdldz80`, placing `_CODE` at `0x0110` and `_DATA` at
   `0x8000`. The crt0.rel is always the first object so the z80 PC
   starts at `0x0100`; the first 16 bytes of `_HEADER` cover the setup
   preamble up to the jump into `_main`.
4. **Convert** with `makebin -s 0x10000`, strip the 0x100 byte pad, and
   hand the result to `z80e-zex`.
5. **Run** zex, which prints each putchar that main emits, then exits
   on `jp 0x0000`.

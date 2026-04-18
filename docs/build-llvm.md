# Building kos-c's LLVM z80 backend

How to configure and build kos-c's out-of-tree LLVM z80 target against a pinned upstream LLVM 21.x. This document is the operational counterpart to `docs/backend-design.md` §7 ("Build system integration"); read that first for the *why*.

We do **not** vendor a fork. `third_party/llvm-project/` is a git submodule pointing at the upstream `llvm/llvm-project` repository, pinned to a specific `llvmorg-21.x` tag. All kos-c-authored code lives under `llvm-z80/` at the repo root and is grafted into the LLVM build at configure time.

## 1. Prerequisites

- `git`, `cmake` (≥ 3.20), `ninja`
- A host C/C++ toolchain capable of building LLVM (Apple Clang from Xcode CLT is fine on macOS; recent gcc/clang on Linux)
- ~20 GB free disk, ~8 GB RAM for a `llc`-only build; more if you later enable `clang`

On this machine (`darwin 26.1`, Apple Silicon) the Homebrew-provided `cmake` and `ninja` suffice; no `brew install llvm` is required for the backend bootstrap because we build LLVM from the submodule.

## 2. Pinning and fetching upstream LLVM

The submodule is registered in `.gitmodules`:

```ini
[submodule "third_party/llvm-project"]
    path = third_party/llvm-project
    url = https://github.com/llvm/llvm-project.git
    shallow = true
    # Pinned tag: llvmorg-21.1.8 (commit 2078da43e2). Bump by updating this
    # comment and re-running the checkout step below.
```

`llvmorg-21.1.8` is the pinned tag (latest stable 21.x patch release, tagged 2025-12-12). To bump, verify the next 21.x patch via `git ls-remote --tags https://github.com/llvm/llvm-project.git 'llvmorg-21.*'`, update the pinned-tag comment, and re-run the checkout step below.

First-time clone from the kos-c root:

```bash
git submodule update --init --depth 1 third_party/llvm-project
git -C third_party/llvm-project fetch --depth 1 origin \
    +refs/tags/llvmorg-21.1.8:refs/tags/llvmorg-21.1.8
git -C third_party/llvm-project checkout -q --detach refs/tags/llvmorg-21.1.8
```

A shallow fetch is deliberate — we only need the pinned tag's tree, not history. Expect 3–5 minutes on a typical connection.

Verifying the pin:

```bash
git -C third_party/llvm-project describe --tags
# → llvmorg-21.1.8
```

## 3. Grafting `llvm-z80/` into the LLVM build

LLVM's CMake discovers targets by looking under `llvm/lib/Target/<Name>/`, and `LLVM_EXPERIMENTAL_TARGETS_TO_BUILD=Z80` expects `llvm/lib/Target/Z80/` to exist. We keep our backend at the auditable top-level `llvm-z80/` and create a symlink into the submodule working tree at configure time:

```bash
ln -s "$(pwd)/llvm-z80" third_party/llvm-project/llvm/lib/Target/Z80
```

The symlink lives inside the submodule working directory, not the parent repo's index, so it does not pollute `git status` in kos-c and does not modify upstream LLVM. `tests/smoke/backend-skeleton/run.sh` creates this symlink idempotently under `SMOKE_BUILD=1`; creating it by hand for manual configures is fine.

## 4. Configuring

Release + assertions, `llc` only, z80 as the sole (experimental) target:

```bash
cmake -S third_party/llvm-project/llvm -B third_party/llvm-project/build -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DLLVM_TARGETS_TO_BUILD="" \
    -DLLVM_EXPERIMENTAL_TARGETS_TO_BUILD="Z80" \
    -DLLVM_ENABLE_PROJECTS="" \
    -DLLVM_ENABLE_ASSERTIONS=ON \
    -DLLVM_ENABLE_LIBXML2=OFF \
    -DLLVM_ENABLE_ZSTD=OFF \
    -DLLVM_ENABLE_TERMINFO=OFF \
    -DLLVM_INCLUDE_TESTS=OFF \
    -DLLVM_INCLUDE_BENCHMARKS=OFF
```

On Apple Silicon add `-DCMAKE_OSX_ARCHITECTURES=arm64` to avoid universal-binary overhead.

`LLVM_TARGETS_TO_BUILD=""` turns off every stable host target; `LLVM_EXPERIMENTAL_TARGETS_TO_BUILD=Z80` asks LLVM to pick up our grafted target and nothing else. `LLVM_ENABLE_PROJECTS=""` keeps `clang` / `lld` / `flang` out of the build (we only need `llc` for backend work; Clang wiring is a Phase B7 concern).

## 5. Building

```bash
ninja -C third_party/llvm-project/build llc
```

First build on this machine takes ~10–15 min (see `docs/backend-design.md` §9). Subsequent incremental builds after editing `llvm-z80/*.td` or `llvm-z80/*.cpp` take well under a minute — ninja rebuilds only `libLLVMZ80*.a` and relinks `llc`.

To rebuild only our target's libraries without relinking `llc`:

```bash
ninja -C third_party/llvm-project/build LLVMZ80CodeGen LLVMZ80Desc LLVMZ80Info
```

## 6. Verifying the z80 target is registered

```bash
./third_party/llvm-project/build/bin/llc --version | grep z80
# → z80 - Zilog Z80   (or similar, once the target description is filled in)
```

The M0 smoke test at `tests/smoke/backend-skeleton/run.sh` wraps the full configure-build-verify flow, including the symlink creation, and asserts `libLLVMZ80Info.*` and `libLLVMZ80Desc.*` exist. Run with `SMOKE_BUILD=1 ./tests/smoke/backend-skeleton/run.sh`.

## 7. Common pitfalls

- **"No such target: z80"** after build — `llvm-z80/` wasn't symlinked before configure, or CMake cache is stale. Fix: remove `third_party/llvm-project/build/CMakeCache.txt`, ensure the symlink exists, re-run configure.
- **Link errors about `LLVMCodeGenTypes`** — expected once `Z80ISelLowering.cpp` lands. Add `CodeGenTypes` to `LINK_COMPONENTS` in `llvm-z80/CMakeLists.txt` (tracked under Phase B3 in `docs/phase-b-tasks.md`).
- **`.td` changes not picked up** — `add_llvm_target` requires the `.td` file list in `llvm-z80/CMakeLists.txt` to match what's on disk. Add any new `Z80*.td` files there.
- **Submodule directory contains files but no `.git` entry** — means someone populated it manually rather than via `git submodule update --init`. Delete the directory (`rm -rf third_party/llvm-project`) and re-run the section 2 init sequence.

## 8. Scope boundaries

This document covers only the LLVM submodule + the kos-c backend build. It does not cover:

- Building `kos-peep` — see `kos-peep/README.md`.
- Building the `kos-cc` driver — see `driver/README.md` (Phase B7).
- Running the differential test harness — see `scripts/run-diff-tests.sh` and `tests/harness/`.
- Bumping to a newer LLVM major — a follow-up note will cover this when we first bump from 21 to 22.

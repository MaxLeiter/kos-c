#!/usr/bin/env bash
# Phase A M0 smoke test — does the out-of-tree Z80 target integrate
# with upstream LLVM and end up registered in the resulting `llc`?
#
# STATUS: this is the M0 "link into llc" target we have not yet built
# end-to-end. It is NOT wired into CI and is NOT known to pass today —
# it defines the gate that the B1/B2/MCTargetDesc stubs have to clear
# for M0 to be declared done. The assertions below (libLLVMZ80Info.*,
# libLLVMZ80Desc.*, `llc --version` listing z80) are the spec, not a
# passing test result.
#
# This script is the "it builds" gate for llvm-z80/. It does NOT attempt
# to lower any IR (that's M1+).
#
# Steps:
#   1. Ensure third_party/llvm-project/ is present and pinned.
#      (Fetching the submodule is documented in docs/build-llvm.md §2.)
#   2. Configure LLVM with our out-of-tree target grafted in.
#   3. Build only `llc`.
#   4. Assert:
#        a. libLLVMZ80Info.* and libLLVMZ80Desc.* exist.
#        b. `llc --version` lists `z80`.
#
# Not invoked by default — first run takes 10+ minutes.
# Opt in with: SMOKE_BUILD=1 ./run.sh

set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd "${script_dir}/../../.." && pwd)"

LLVM_SRC="${repo_root}/third_party/llvm-project"
LLVM_BUILD="${LLVM_SRC}/build"
Z80_SRC="${repo_root}/llvm-z80"

if [ ! -e "${LLVM_SRC}/.git" ]; then
  echo "smoke: ${LLVM_SRC} not initialized — see docs/build-llvm.md §2 to fetch the submodule" >&2
  exit 2
fi

if [ ! -d "${Z80_SRC}" ]; then
  echo "smoke: ${Z80_SRC} is missing — backend skeleton not scaffolded" >&2
  exit 2
fi

if [ "${SMOKE_BUILD:-0}" = "1" ]; then
  # LLVM's LLVM_EXPERIMENTAL_TARGETS_TO_BUILD mechanism requires the target
  # sources to live at llvm/lib/Target/<Name>/. We keep them at //llvm-z80/
  # (auditable top-level dir) and symlink them into the upstream tree at
  # configure time. The symlink is inside the submodule working dir but
  # `git status` ignores it (submodule worktrees are their own index).
  target_link="${LLVM_SRC}/llvm/lib/Target/Z80"
  if [ -L "${target_link}" ]; then
    rm "${target_link}"
  elif [ -e "${target_link}" ]; then
    echo "smoke: ${target_link} exists and is not a symlink — refusing to overwrite" >&2
    exit 2
  fi
  ln -s "${Z80_SRC}" "${target_link}"
  echo "smoke: linked ${target_link} -> ${Z80_SRC}"

  echo "smoke: configuring LLVM with Z80 out-of-tree target..."
  cmake -S "${LLVM_SRC}/llvm" -B "${LLVM_BUILD}" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DLLVM_TARGETS_TO_BUILD="" \
    -DLLVM_EXPERIMENTAL_TARGETS_TO_BUILD="Z80" \
    -DLLVM_ENABLE_PROJECTS="" \
    -DLLVM_ENABLE_ASSERTIONS=ON \
    -DLLVM_ENABLE_LIBXML2=OFF \
    -DLLVM_ENABLE_ZSTD=OFF \
    -DLLVM_ENABLE_TERMINFO=OFF \
    -DLLVM_INCLUDE_TESTS=OFF \
    -DLLVM_INCLUDE_BENCHMARKS=OFF \
    -DCMAKE_OSX_ARCHITECTURES=arm64

  echo "smoke: building llc (first time this takes ~10–15 min)..."
  ninja -C "${LLVM_BUILD}" llc
fi

LLC="${LLVM_BUILD}/bin/llc"
if [ ! -x "${LLC}" ]; then
  echo "smoke: llc not found at ${LLC} — rerun with SMOKE_BUILD=1" >&2
  exit 2
fi

info_lib="$(find "${LLVM_BUILD}/lib" -maxdepth 2 -name 'libLLVMZ80Info.*' 2>/dev/null | head -1 || true)"
desc_lib="$(find "${LLVM_BUILD}/lib" -maxdepth 2 -name 'libLLVMZ80Desc.*' 2>/dev/null | head -1 || true)"

if [ -z "${info_lib}" ] || [ -z "${desc_lib}" ]; then
  echo "smoke: missing Z80 target libraries" >&2
  echo "       info_lib='${info_lib}'" >&2
  echo "       desc_lib='${desc_lib}'" >&2
  exit 1
fi
echo "smoke: found ${info_lib}"
echo "smoke: found ${desc_lib}"

if ! "${LLC}" --version | grep -qi '^\s*z80\b'; then
  echo "smoke: llc --version does not list z80" >&2
  "${LLC}" --version >&2 || true
  exit 1
fi

echo "smoke: OK — Z80 target registered with llc"

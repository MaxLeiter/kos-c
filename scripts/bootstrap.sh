#!/usr/bin/env bash
# kos-c bootstrap: verify prerequisites and fetch submodules.
set -euo pipefail

cd "$(dirname "$0")/.."

echo "[bootstrap] checking prerequisites..."

need() {
  if ! command -v "$1" >/dev/null 2>&1; then
    echo "  [MISSING] $1 ($2)"
    MISSING=1
  else
    echo "  [ok]      $1"
  fi
}

MISSING=0
need cmake       "build: brew install cmake"
need ninja       "build: brew install ninja"
need clang       "host clang for building LLVM"
need git         "version control"
need python3     "LLVM build scripts need python3"

if [[ "$MISSING" == "1" ]]; then
  echo "[bootstrap] install the missing tools and re-run." >&2
  exit 1
fi

if [[ -d .git ]]; then
  echo "[bootstrap] syncing submodules (shallow)..."
  git submodule sync --recursive
  git submodule update --init --recursive --depth 1 || \
    git submodule update --init --recursive
else
  echo "[bootstrap] not a git repo; skipping submodule sync."
fi

echo "[bootstrap] checking for KCC (read-only reference)..."
KCC=/Users/max/Documents/knightos/kcc
if [[ -d "$KCC" ]]; then
  echo "  [ok]      KCC at $KCC"
else
  echo "  [warn]    KCC not found at $KCC — differential testing and peephole extraction need it."
fi

echo "[bootstrap] done."

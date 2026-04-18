#!/usr/bin/env bash
#
# Build tests/harness/runner/kos_runner by linking against z80e's
# prebuilt object tree. We avoid integrating into z80e's CMake to keep
# our harness loosely coupled — if z80e moves, all we need is the path
# to its configured build tree.
#
# Expectations:
#   - z80e has been configured and built once via the invocation in
#     tests/harness/EMULATOR.md (produces objects under
#     libz80e/CMakeFiles/z80e_objects.dir/).
#   - libscas is staged at tests/harness/local/lib/libscas.a (same
#     location the z80e configure already uses).
#
# Environment overrides:
#   Z80E_ROOT   — path to z80e source root
#                 (default: ../knightos/z80e from repo root)
#   CC          — C compiler (default: cc)
#
# Output: tests/harness/runner/kos_runner (executable)

set -eu

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"

Z80E_ROOT="${Z80E_ROOT:-$ROOT/../knightos/z80e}"
SCAS_LIB="${SCAS_LIB:-$ROOT/tests/harness/local/lib/libscas.a}"
CC="${CC:-cc}"

RUNNER_DIR="$ROOT/tests/harness/runner"
OUT="$RUNNER_DIR/kos_runner"
OBJ_ROOT="$Z80E_ROOT/libz80e/CMakeFiles/z80e_objects.dir"

if [ ! -d "$OBJ_ROOT" ]; then
    echo "error: z80e objects not found under $OBJ_ROOT" >&2
    echo "       configure+build z80e first (see tests/harness/EMULATOR.md)" >&2
    exit 1
fi
if [ ! -f "$SCAS_LIB" ]; then
    echo "error: libscas.a not at $SCAS_LIB" >&2
    exit 1
fi

# Collect every z80e object file.
Z80E_OBJS=$(find "$OBJ_ROOT" -name '*.o')

# shellcheck disable=SC2086
"$CC" \
    -Wall -Wextra -O2 \
    -I"$Z80E_ROOT/libz80e/include" \
    -o "$OUT" \
    "$RUNNER_DIR/kos_runner.c" \
    $Z80E_OBJS \
    "$SCAS_LIB"

echo "built: $OUT"

#!/usr/bin/env bash
# tests/run.sh — diff kos-peep output against checked-in KCC-peeped
# reference for each example. Semantic-only diff: timestamps and
# whitespace-only label-indent differences are filtered out.

set -euo pipefail

KOS_PEEP=${KOS_PEEP:-$(dirname "$0")/../build/kos-peep}
TESTS_DIR=$(cd "$(dirname "$0")" && pwd)

pass=0
fail=0

for ex in "$TESTS_DIR"/example*; do
    [ -d "$ex" ] || continue
    name=$(basename "$ex")
    input=$(ls "$ex"/*.input.s 2>/dev/null | head -n1 || true)
    ref=$(ls "$ex"/*.kcc-peeped.s 2>/dev/null | head -n1 || true)
    if [ -z "$input" ] || [ -z "$ref" ]; then
        echo "skip $name (missing input or reference)"
        continue
    fi
    out=$(mktemp)
    "$KOS_PEEP" < "$input" > "$out"

    # Filter: timestamps, label-indent cosmetics on _*_end:: lines, blank tab.
    filt() {
        sed -e '/was generated/d' \
            -e 's/^\t_\([A-Za-z0-9_]*\)_end::/_\1_end::/' \
            -e 's/^[[:space:]]*$//'
    }

    if diff -u <(filt < "$ref") <(filt < "$out") > /dev/null; then
        echo "ok   $name"
        pass=$((pass + 1))
    else
        echo "FAIL $name"
        diff -u <(filt < "$ref") <(filt < "$out") | head -40 | sed 's/^/    /'
        fail=$((fail + 1))
    fi
    rm -f "$out"
done

echo ""
echo "passed: $pass   failed: $fail"
exit $((fail > 0))

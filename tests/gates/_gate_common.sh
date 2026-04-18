#!/usr/bin/env bash
#
# Shared gate runner used by m1.sh..m5.sh. Each milestone script sets
# GATE_NAME and CORPUS[@] then calls `run_gate`.
#
# Contract:
#   - Compares the `status:result` tuple from kos-cc against the KCC
#     baseline in tests/gates/baseline.json.
#   - Runs each corpus file at every opt level in $GATE_OPT_LEVELS
#     (space-separated digits; default "0"). If any level diverges from
#     the baseline, the gate fails. M1 uses the default ("0") because
#     at M1 we're proving basic codegen — -O2 takes different isel paths
#     that would mask the basic-codegen question. M2..M5 set
#     GATE_OPT_LEVELS="0 2" to also gate against -O2 divergence.
#   - Each level is forwarded to kos-cc via KOSCC_OPT="-O<level>".
#   - If kos-cc is not yet built, emits SKIP_NO_COMPILER and exits 0 so
#     this script is safe to run before backend-driver lands.
#   - If baseline.json lacks an entry (e.g., KCC ICE'd the source) we
#     emit SKIP_NO_BASELINE and do not count it as a failure — the
#     tuple isn't absolute truth, it's the KCC reference, and if there's
#     no reference there's nothing to diff against.
#   - Codesize is reported but NOT a gate criterion. Only runtime
#     equivalence gates the milestone.

set -uo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BASELINE="$REPO/tests/gates/baseline.json"
DIFF="$REPO/scripts/run-diff-tests.sh"

# GATE_OPT_LEVELS is a space-separated list of opt digits (e.g., "0" or "0 2").
read -r -a OPT_LEVELS <<< "${GATE_OPT_LEVELS:-0}"

lookup_baseline() {
    local name="$1"
    if [ ! -f "$BASELINE" ]; then
        echo ""
        return
    fi
    python3 -c "
import json, sys
with open('$BASELINE') as f:
    d = json.load(f)
print(d.get('$name', ''))
"
}

run_gate() {
    local name="$1"; shift
    local corpus=("$@")

    local pass=0 fail=0 skipped=0 nocmp=0
    for c in "${corpus[@]}"; do
        local expected
        expected="$(lookup_baseline "$c")"
        if [ -z "$expected" ]; then
            echo "$name: $c SKIP_NO_BASELINE"
            ((skipped++)) || true
            continue
        fi

        local base="${c%.c}"
        # Try each opt level; divergence at any level fails the test.
        local any_fail=0 any_skip_compiler=0
        local saw_tuples=""
        for lvl in "${OPT_LEVELS[@]}"; do
            local actual
            # run-diff-tests.sh returns non-zero on FAIL_COMPILE / mismatch;
            # we handle those cases by string-matching `actual` below, so
            # don't let `set -e` in the calling gate script short-circuit.
            actual=$(KOSCC_OPT="-O$lvl" "$DIFF" --compiler=kos-cc --only="$base" --quiet 2>/dev/null | tail -n1) || true
            saw_tuples+="[-O$lvl=$actual] "
            case "$actual" in
                SKIP_NO_COMPILER) any_skip_compiler=1 ;;
                "$expected")      : ;;
                *)                any_fail=1 ;;
            esac
        done

        if [ "$any_skip_compiler" = "1" ] && [ "$any_fail" = "0" ]; then
            echo "$name: $c SKIP_NO_COMPILER"
            ((nocmp++)) || true
        elif [ "$any_fail" = "1" ]; then
            echo "$name: $c FAIL expected=$expected got=$saw_tuples"
            ((fail++)) || true
        else
            echo "$name: $c OK ($saw_tuples)"
            ((pass++)) || true
        fi
    done

    local total=$(( pass + fail + skipped + nocmp ))
    echo "$name: pass=$pass fail=$fail skip_no_baseline=$skipped skip_no_compiler=$nocmp total=$total"

    # Exit 0 if no FAILs. Missing-compiler is not a failure — it's the
    # pre-driver state — and missing-baseline is a routed-around KCC
    # limitation, not a kos-cc bug.
    if [ "$fail" -gt 0 ]; then
        return 1
    fi
    return 0
}

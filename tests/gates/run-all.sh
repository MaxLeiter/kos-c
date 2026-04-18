#!/usr/bin/env bash
#
# Runs m1.sh..m5.sh in sequence and emits a summary table of gate
# outcomes. Non-zero exit iff any gate reports FAIL. SKIP_NO_COMPILER
# and SKIP_NO_BASELINE are not failures — see _gate_common.sh for the
# policy rationale.

set -uo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

GATES=(m1 m2 m3 m4 m5)
declare -a RESULTS
overall=0

for g in "${GATES[@]}"; do
    echo "=== $g ==="
    out="$("$HERE/$g.sh" 2>&1)"; rc=$?
    echo "$out"
    summary="$(echo "$out" | grep -E "^[Mm][0-9]+: pass=" | tail -n1)"
    if [ $rc -ne 0 ]; then overall=1; fi
    RESULTS+=("$g:$rc:$summary")
    echo
done

echo "=================================================================="
printf '%-6s | %-6s | %s\n' "gate" "rc" "summary"
printf '%s\n' "-------+--------+---------------------------------------------------------"
for row in "${RESULTS[@]}"; do
    g="${row%%:*}"; rest="${row#*:}"
    rc="${rest%%:*}";   summary="${rest#*:}"
    printf '%-6s | %-6s | %s\n' "$g" "$rc" "$summary"
done

exit $overall

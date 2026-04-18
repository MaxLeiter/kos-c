#!/usr/bin/env bash
#
# Capture the KCC reference tuples for every corpus file into
# tests/gates/baseline.json. The gate scripts diff kos-cc's tuples
# against these.
#
# Output shape:
#     {
#       "01_arith_int.c": "1:64701",
#       "02_arith_long.c": "1:21961",
#       ...
#     }
#
# Corpus files where KCC cannot produce a clean tuple (compile failure,
# runner "BAD") are omitted from the JSON so gate scripts emit
# SKIP_NO_BASELINE rather than FAIL. 05_funcptr.c is the canonical
# example — KCC ICEs on it, and that's the team-lead-approved behavior
# we route around.

set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
OUT="$HERE/baseline.json"

tmp="$(mktemp)"
trap 'rm -f "$tmp"' EXIT

# Run the full diff table; the "kcc result" column already holds the
# tuple we want. We stream it through awk to extract (test, tuple)
# pairs, then format JSON.
"$REPO/scripts/run-diff-tests.sh" > "$tmp" 2>&1 || true

python3 - "$tmp" "$OUT" <<'PY'
import json, re, sys
table_path, out_path = sys.argv[1], sys.argv[2]
entries = {}
with open(table_path) as f:
    for line in f:
        # Skip header + separator.
        if line.startswith("test ") or line.startswith("----"):
            continue
        parts = [p.strip() for p in line.split("|")]
        if len(parts) < 8:
            continue
        name, kcc_status = parts[0], parts[1]
        kcc_result = parts[7]
        if not name or kcc_status != "OK":
            continue
        # Tuple shape is "<status>:<i32>". Anything else (BAD, "-") we skip.
        if not re.fullmatch(r"\d+:-?\d+", kcc_result):
            continue
        entries[f"{name}.c"] = kcc_result

# Stable, sorted keys so diffs on baseline.json are reviewable.
with open(out_path, "w") as f:
    json.dump(dict(sorted(entries.items())), f, indent=2)
    f.write("\n")

print(f"wrote {len(entries)} baseline entries to {out_path}")
for k, v in sorted(entries.items()):
    print(f"  {k}: {v}")
PY

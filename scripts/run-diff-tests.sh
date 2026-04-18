#!/usr/bin/env bash
#
# Differential test harness for kos-c.
#
# For every .c file under $CORPUS_DIR, compiles it with both KCC and
# kos-cc, links against a shared halt-with-result crt0, runs the result
# under `kos_runner` (our libz80e-linked program runner), and compares
# the reported int32 result against an explicit oracle when present
# (`tests/corpus/*.expected`), otherwise against KCC. Also reports .rom
# size deltas.
#
# Protocol: each corpus program writes an int32_t to 0xFD00 and a
# status byte to 0xFD04, then executes `halt`. See tests/corpus/kos_test.h.
# The runner prints a single line of the form:
#     status=<u> result=<i32> cycles=<n> halted=<0|1>
# We key on `result=` for diffing; runs that don't halt or don't report
# status=1 count as failures.
#
# Usage:
#     scripts/run-diff-tests.sh [--compiler=kcc|kos-cc] [--only=NAME.c] [--quiet] [corpus_dir]
#
# Environment overrides:
#     KCC     — path to the KCC compiler        (default: ../knightos/kcc/kcc)
#     KOSCC   — path to the kos-cc driver       (default: a stub that skips)
#     RUNNER  — path to kos_runner              (default: tests/harness/runner/kos_runner)
#     SDASZ80, SDLDZ80, MAKEBIN — SDCC tools    (from PATH by default)
#
# Flags:
#     --compiler=kcc     — (default) run the full diff table (KCC vs kos-cc).
#     --compiler=kos-cc  — single-compiler mode: build+run each corpus file with
#                          kos-cc and emit one "status:result" tuple per test
#                          (or "MISSING"/"FAIL_COMPILE"/"FAIL_LINK"/"BAD").
#                          Intended for consumption by tests/gates/*.
#     --only=NAME[.c]    — restrict to a single corpus file.
#     --quiet            — suppress the header/table; emit only the tuple
#                          line(s). Required companion of the gate usage.
#
# Exit code: 0 iff every test whose kos-cc side ran matched its oracle
# (explicit `.expected` when present, otherwise KCC), and every
# baseline-only KCC run matched its oracle when present.

set -u

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"

COMPILER_SEL="kcc"
ONLY=""
QUIET=0
PER_FUNC=0
POS_ARG=""
for arg in "$@"; do
    case "$arg" in
        --compiler=*) COMPILER_SEL="${arg#*=}" ;;
        --only=*)     ONLY="${arg#*=}"; ONLY="${ONLY%.c}" ;;
        --quiet)      QUIET=1 ;;
        --per-func)   PER_FUNC=1 ;;
        --*)          echo "unknown flag: $arg" >&2; exit 2 ;;
        *)            POS_ARG="$arg" ;;
    esac
done

case "$COMPILER_SEL" in
    kcc|kos-cc) ;;
    *) echo "--compiler must be 'kcc' or 'kos-cc'" >&2; exit 2 ;;
esac

CORPUS_DIR="${POS_ARG:-$ROOT/tests/corpus}"
# Absolutize: build_one cd's into a workdir before invoking the compiler,
# so any relative path the caller passed must be resolved up-front.
case "$CORPUS_DIR" in
    /*) ;;
    *)  CORPUS_DIR="$(cd "$CORPUS_DIR" && pwd)" ;;
esac
BUILD_DIR="$ROOT/tests/harness/build"
RUNTIME_DIR="$ROOT/tests/harness/runtime"

KCC="${KCC:-$ROOT/../knightos/kcc/kcc}"
# Prefer the real driver at driver/kos-cc; fall back to the stub (which
# simply prints SKIP_NO_COMPILER) only if the driver isn't present.
if [ -n "${KOSCC:-}" ]; then
    :
elif [ -x "$ROOT/driver/kos-cc" ]; then
    KOSCC="$ROOT/driver/kos-cc"
else
    KOSCC="$ROOT/tests/harness/kos-cc-stub.sh"
fi
RUNNER="${RUNNER:-$ROOT/tests/harness/runner/kos_runner}"
SDASZ80="${SDASZ80:-sdasz80}"
SDLDZ80="${SDLDZ80:-sdldz80}"
MAKEBIN="${MAKEBIN:-makebin}"

# Provide a stub kos-cc if none exists — it reports "not built" and exits 2.
if [ ! -x "$KOSCC" ] && [ "$KOSCC" = "$ROOT/tests/harness/kos-cc-stub.sh" ]; then
    cat > "$KOSCC" <<'EOF'
#!/usr/bin/env bash
echo "kos-cc not built" >&2
exit 2
EOF
    chmod +x "$KOSCC"
fi

# Preflight — make sure the tools we need exist.
missing=0
for tool in "$SDASZ80" "$SDLDZ80" "$MAKEBIN"; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "error: '$tool' not found on PATH (install SDCC)" >&2
        missing=1
    fi
done
if [ ! -x "$KCC" ]; then
    echo "error: KCC not executable at $KCC (see tests/harness/KCC.md)" >&2
    missing=1
fi
if [ ! -x "$RUNNER" ]; then
    echo "error: kos_runner not executable at $RUNNER" >&2
    echo "       build it with scripts/build-kos-runner.sh" >&2
    missing=1
fi
if [ $missing -ne 0 ]; then exit 2; fi

mkdir -p "$BUILD_DIR"

# Pre-assemble the shared crt0 + kos_halt stubs once per run.
if ! "$SDASZ80" -o "$RUNTIME_DIR/crt0.s" >"$BUILD_DIR/crt0.log" 2>&1; then
    echo "error: failed to assemble crt0 (see $BUILD_DIR/crt0.log)" >&2
    exit 2
fi
CRT0_REL="$RUNTIME_DIR/crt0.rel"
if [ ! -f "$CRT0_REL" ]; then
    echo "error: crt0 assembled but no .rel at $CRT0_REL" >&2
    exit 2
fi

if [ -f "$RUNTIME_DIR/kos_halt.s" ]; then
    if ! "$SDASZ80" -o "$RUNTIME_DIR/kos_halt.s" >"$BUILD_DIR/kos_halt.log" 2>&1; then
        echo "error: failed to assemble kos_halt (see $BUILD_DIR/kos_halt.log)" >&2
        exit 2
    fi
fi
KOS_HALT_REL="$RUNTIME_DIR/kos_halt.rel"

# kos-cc-side libgcc-name runtime helpers (__mulhi3 / __divhi3 / ...).
# Each helper lives in its own .s/.rel under koscc_rt/ and is packed
# into a sdar archive so sdld only pulls in the members whose symbols
# are actually referenced. Monolithic .rel linking dragged the entire
# runtime into every binary (569 bytes of _CODE); library-style linking
# drops that to per-helper cost.
KOSCC_RT_DIR="$RUNTIME_DIR/koscc_rt"
KOSCC_RT_LIB_NAME="koscc_rt.lib"
KOSCC_RT_LIB="$KOSCC_RT_DIR/$KOSCC_RT_LIB_NAME"
if [ -d "$KOSCC_RT_DIR" ]; then
    for s in "$KOSCC_RT_DIR"/*.s; do
        [ -f "$s" ] || continue
        if ! "$SDASZ80" -o "$s" >"$BUILD_DIR/koscc_rt_$(basename "$s" .s).log" 2>&1; then
            echo "error: failed to assemble $(basename "$s")" >&2
            exit 2
        fi
    done
    (cd "$KOSCC_RT_DIR" && rm -f "$KOSCC_RT_LIB_NAME" && \
        sdar -rcs "$KOSCC_RT_LIB_NAME" *.rel) >"$BUILD_DIR/koscc_rt_lib.log" 2>&1 || {
        echo "error: failed to build $KOSCC_RT_LIB (see $BUILD_DIR/koscc_rt_lib.log)" >&2
        exit 2
    }
fi

# KCC's .asm output uses SDCC mnemonics but adds three directives that
# modern sdasz80 rejects, and emits IX/IY indexing as "(ix + N)" where
# sdasz80 only accepts the "N(ix)" form. Rewrite both in place.
filter_kcc_asm() {
    local f="$1"
    local sed_args=(
        -e '/^[[:space:]]*\.area _RSEG/d'
        -e '/^[[:space:]]*\.org/d'
        -e '/^\.function/d'
        -E
        -e 's/\((i[xy]) \+ -0x([0-9A-Fa-f]+)\)/-0x\2(\1)/g'
        -e 's/\((i[xy]) \+ 0x([0-9A-Fa-f]+)\)/0x\2(\1)/g'
        -e 's/\((i[xy]) \+ -([0-9]+)\)/-\2(\1)/g'
        -e 's/\((i[xy]) \+ ([0-9]+)\)/\2(\1)/g'
    )
    sed -i '' "${sed_args[@]}" "$f" 2>/dev/null \
        || sed -i "${sed_args[@]}" "$f"

    # KCC doesn't emit .globl declarations for SDCC runtime helpers or for
    # symbols it puts in _INITIALIZED / _INITIALIZER segments. Collect any
    # referenced symbol that starts with a double underscore (runtime
    # helpers) and inject `.globl` declarations so sdasz80 treats them as
    # externs and lets the linker pull them from z80.lib.
    local helpers_file="$f.helpers"
    grep -oE '\b__[a-zA-Z_0-9]+' "$f" \
        | grep -E '^__[a-z]' | sort -u > "$helpers_file" || true
    if [ -s "$helpers_file" ]; then
        local decl_file="$f.decls"
        {
            while IFS= read -r sym; do
                printf '\t.globl %s\n' "$sym"
            done < "$helpers_file"
        } > "$decl_file"
        # Insert after the first .optsdcc or .module line.
        awk -v declfile="$decl_file" '
            BEGIN {
                while ((getline line < declfile) > 0) { decls = decls line "\n" }
                close(declfile)
                injected = 0
            }
            {
                print
                if (!injected && ($0 ~ /^\t\.optsdcc/ || $0 ~ /^\t\.module/)) {
                    printf "%s", decls
                    injected = 1
                }
            }
        ' "$f" > "$f.tmp" && mv "$f.tmp" "$f"
        rm -f "$decl_file"
    fi
    rm -f "$helpers_file"
}

rom_size_from_map() {
    local map="$1"
    python3 - "$map" <<'PYEOF'
import re, sys

map_path = sys.argv[1]
rom_base = 0x100
rom_limit = 0x8000
area_re = re.compile(
    r'^([A-Za-z0-9_.]+)\s+([0-9A-Fa-f]{8})\s+([0-9A-Fa-f]{8})\s+=\s+\d+\.')

rom_size = 0
with open(map_path, errors="ignore") as f:
    for line in f:
        m = area_re.match(line.strip())
        if not m:
            continue
        name, addr_hex, size_hex = m.groups()
        if name.startswith('.'):
            continue
        addr = int(addr_hex, 16)
        size = int(size_hex, 16)
        if size == 0:
            continue
        if rom_base <= addr < rom_limit:
            rom_size += size

print(rom_size)
PYEOF
}

# Compile $src to a linked .bin using $compiler. Prints size to stdout on success,
# or an error token. $4 = 'kcc' | 'sdcc' selects invocation style.
# Usage: build_one <compiler-path> <src.c> <out-prefix> <kind>
build_one() {
    local compiler="$1" src="$2" prefix="$3" kind="$4"
    local workdir="$BUILD_DIR/$prefix"
    rm -rf "$workdir" && mkdir -p "$workdir"

    local base; base="$(basename "$src" .c)"
    local objasm="$workdir/$base.asm"
    local objrel="$workdir/$base.rel"
    local ihx="$workdir/$base.ihx"
    local bin="$workdir/$base.bin"
    local map="$workdir/$base.map"

    case "$kind" in
        kcc)
            (cd "$workdir" && "$compiler" -mz80 --no-std-crt0 \
                -I"$CORPUS_DIR" -c "$src") >/dev/null 2>"$workdir/cc.log"
            # KCC still writes the .asm even when its internal assembler step fails.
            [ -f "$objasm" ] || { echo "FAIL_COMPILE"; return; }
            filter_kcc_asm "$objasm"
            ;;
        sdcc)
            if ! "$compiler" -mz80 --sdcccall 0 --no-std-crt0 \
                    -I"$CORPUS_DIR" -c "$src" -o "$objrel" >"$workdir/cc.log" 2>&1; then
                echo "FAIL_COMPILE"; return
            fi
            ;;
        koscc)
            # Real kos-cc driver: clang-style CLI (driver/kos-cc).
            # -c stops at the .rel object. The driver handles the
            # clang → llc → kos-peep → sdasz80 pipeline itself.
            # $KOSCC_OPT is set by tests/gates/_gate_common.sh to pass
            # the per-level -O flag. Unquoted on purpose so an empty
            # value yields no extra arg.
            # shellcheck disable=SC2086
            if ! "$compiler" ${KOSCC_OPT:-} --keep-temps -c -I "$CORPUS_DIR" \
                    -o "$objrel" "$src" >"$workdir/cc.log" 2>&1; then
                echo "FAIL_COMPILE"; return
            fi
            ;;
        stub)
            echo "SKIP"; return
            ;;
    esac

    # Common path: assemble (if we still have a .asm), then link.
    if [ -f "$objasm" ] && [ ! -f "$objrel" ]; then
        if ! "$SDASZ80" -o "$objasm" >"$workdir/as.log" 2>&1; then
            echo "FAIL_ASSEMBLE"; return
        fi
    fi
    if [ ! -f "$objrel" ]; then
        echo "FAIL_ASSEMBLE"; return
    fi

    # Link against stack-calling (sdcccall=0) runtime helpers compiled
    # from SDCC's source tree. We avoid sdcc's prebuilt z80.lib because
    # it's assembled for the default register-calling ABI which mismatches
    # both KCC output and the stack-calling sdcccall=0 convention we use
    # for SDCC-as-kos-cc.
    # Runtime selection: KCC/SDCC paths need SDCC's stack-calling
    # helpers (__mulint/__divsint/... under sdcccall=0). kos-cc emits
    # libcalls under libgcc names (__mulhi3/__divhi3/...) following
    # kos-fastcall, so it uses a separate object that implements those.
    local rt_objs=()
    local rt_libs=()
    case "$kind" in
        koscc)
            if [ -f "$KOSCC_RT_LIB" ]; then
                rt_libs+=("-k" "$KOSCC_RT_DIR" "-l" "$KOSCC_RT_LIB_NAME")
            fi
            ;;
        *)
            rt_objs=("$RUNTIME_DIR"/sdcc-rt/*.rel)
            ;;
    esac
    # kos-cc tests call kos_halt() in place of an inline-asm HALT (the
    # Z80 backend has no MCAsmParser). The stub is harmless on the KCC
    # path too — it resolves to the same `halt; ret` — so we link it
    # unconditionally when present.
    local halt_rt=()
    [ -f "$KOS_HALT_REL" ] && halt_rt=("$KOS_HALT_REL")
    "$SDLDZ80" -n -m -j -i "$ihx" -b _CODE=0x0110 -b _DATA=0x8000 \
        "${rt_libs[@]}" \
        "$CRT0_REL" "$objrel" "${halt_rt[@]}" "${rt_objs[@]}" \
        >"$workdir/ld.log" 2>&1 || true
    if grep -Eq 'Undefined Global|\?ASlink-Error' "$workdir/ld.log" || \
       [ ! -s "$ihx" ] || [ ! -s "$map" ]; then
        echo "FAIL_LINK"; return
    fi

    # Raw payload starting at 0x100 for the runner.
    "$MAKEBIN" -s 0x10000 "$ihx" 2>/dev/null | tail -c +257 > "$bin"
    # Size = ROM-resident linked footprint from the map, excluding the
    # sparse hole between code and `_DATA=0x8000`.
    local size
    size="$(rom_size_from_map "$map")"
    echo "OK:$size:$bin"
}

# Run $bin under kos_runner; extract "<status>:<result>" or "BAD".
# Cycle count is captured separately as a sidecar — kept out of the
# tuple so existing baselines (status:result) keep matching verbatim.
# Pattern: prints the tuple on stdout *and* writes the cycle count to
# RUN_CYCLES_FILE (caller resets it before each call). We need both
# because callers wrap run_one in $(...) which would otherwise eat any
# function-local var assignments.
RUN_CYCLES_FILE="${BUILD_DIR:-/tmp}/.run_cycles.tmp"
run_one() {
    local bin="$1"
    : > "$RUN_CYCLES_FILE"
    local line rc
    line=$("$RUNNER" "$bin" 2>/dev/null)
    rc=$?
    if [ $rc -ne 0 ] || [ -z "$line" ]; then
        echo "BAD"
        return
    fi
    local st result halted cyc
    st=$(echo "$line"     | sed -n 's/.*status=\([0-9]*\).*/\1/p')
    result=$(echo "$line" | sed -n 's/.*result=\(-\{0,1\}[0-9]*\).*/\1/p')
    halted=$(echo "$line" | sed -n 's/.*halted=\([0-9]*\).*/\1/p')
    cyc=$(echo "$line"    | sed -n 's/.*cycles=\([0-9]*\).*/\1/p')
    if [ "$halted" != "1" ] || [ -z "$st" ] || [ -z "$result" ]; then
        echo "BAD"
        return
    fi
    printf '%s' "$cyc" > "$RUN_CYCLES_FILE"
    echo "${st}:${result}"
}

read_last_cycles() {
    if [ -s "$RUN_CYCLES_FILE" ]; then
        cat "$RUN_CYCLES_FILE"
    else
        echo "-"
    fi
}

read_expected() {
    local path="$1"
    [ -f "$path" ] || return 0
    awk '
        /^[[:space:]]*#/ { next }
        /^[[:space:]]*$/ { next }
        { print $1; exit }
    ' "$path"
}

select_sources() {
    if [ -n "$ONLY" ]; then
        local candidate="$CORPUS_DIR/$ONLY.c"
        if [ ! -e "$candidate" ]; then
            echo "error: --only='$ONLY' not found at $candidate" >&2
            exit 2
        fi
        printf '%s\n' "$candidate"
    else
        for src in "$CORPUS_DIR"/*.c; do
            [ -e "$src" ] || continue
            printf '%s\n' "$src"
        done
    fi
}

overall=0

if [ "$COMPILER_SEL" = "kos-cc" ]; then
    # Single-compiler mode. One "<name> <tuple>" line per test. Tuple values:
    #   status:result   — program halted and reported (e.g., "1:12345")
    #   FAIL_COMPILE    — kos-cc refused the source
    #   FAIL_ASSEMBLE   — emitted asm that sdasz80 rejected
    #   FAIL_LINK       — sdldz80 produced no ihx
    #   SKIP_NO_COMPILER — kos-cc binary missing/unbuilt (driver still in flight)
    #   BAD             — built but runner saw no halted int32 report
    # Exit 0 for MISSING/SKIP so gate callers don't treat "driver not ready" as a hard fail.

    # Detect a missing-or-stub driver up front so the gate loop can report cleanly.
    koscc_missing=0
    if [ ! -x "$KOSCC" ]; then
        koscc_missing=1
    else
        case "$(basename "$KOSCC")" in
            kos-cc-stub.sh) koscc_missing=1 ;;
        esac
    fi

    while IFS= read -r src; do
        [ -n "$src" ] || continue
        base="$(basename "$src" .c)"
        if [ "$koscc_missing" = "1" ]; then
            [ "$QUIET" = "1" ] && printf '%s\n' "SKIP_NO_COMPILER" \
                              || printf '%s %s\n' "$base" "SKIP_NO_COMPILER"
            continue
        fi
        # kos-cc has a clang-style CLI (see driver/kos-cc); routed through
        # the 'koscc' kind in build_one so we don't pass SDCC-only flags
        # like --sdcccall.
        result=$(build_one "$KOSCC" "$src" "gate_$base" "koscc")
        status="${result%%:*}"
        tuple=""
        case "$status" in
            OK)
                bin="${result##*:}"
                tuple="$(run_one "$bin")"
                ;;
            SKIP)          tuple="SKIP_NO_COMPILER" ;;
            FAIL_COMPILE)  tuple="FAIL_COMPILE"; overall=1 ;;
            FAIL_ASSEMBLE) tuple="FAIL_ASSEMBLE"; overall=1 ;;
            FAIL_LINK)     tuple="FAIL_LINK"; overall=1 ;;
            *)             tuple="FAIL:$status"; overall=1 ;;
        esac
        if [ "$QUIET" = "1" ]; then
            printf '%s\n' "$tuple"
        else
            printf '%s %s\n' "$base" "$tuple"
        fi
    done < <(select_sources)

    exit $overall
fi

# --- Default: KCC vs kos-cc diff table ---

if [ "$QUIET" = "0" ]; then
    printf '%-22s | %-12s | %-12s | %-6s | %-8s | %-8s | %-6s | %-9s | %-9s | %-8s | %-11s | %-11s | %s\n' \
        "test" "kcc" "kos-cc" "match" "kcc sz" "kos-cc sz" "Δ sz" "kcc cyc" "kos-cc cyc" "Δ cyc %" "expected" "kcc result" "kos-cc result"
    printf '%s\n' "----------------------+--------------+--------------+--------+----------+----------+--------+-----------+-----------+----------+-------------+-------------+-------------"
fi

while IFS= read -r src; do
    [ -n "$src" ] || continue
    base="$(basename "$src" .c)"
    expected="$(read_expected "$CORPUS_DIR/$base.expected")"
    expected_disp="${expected:--}"

    # --- KCC side ---
    kcc_result=$(build_one "$KCC" "$src" "kcc_$base" "kcc")
    kcc_status="${kcc_result%%:*}"
    kcc_size="-"
    kcc_run="-"
    kcc_cyc="-"
    if [ "$kcc_status" = "OK" ]; then
        kcc_size="${kcc_result#OK:}"; kcc_size="${kcc_size%%:*}"
        kcc_bin="${kcc_result##*:}"
        kcc_run="$(run_one "$kcc_bin")"
        kcc_cyc="$(read_last_cycles)"
    fi

    # --- kos-cc side ---
    koscc_kind="koscc"
    case "$(basename "$KOSCC")" in
        kos-cc-stub.sh) koscc_kind="stub" ;;
    esac
    koscc_result=$(build_one "$KOSCC" "$src" "koscc_$base" "$koscc_kind")
    koscc_status="${koscc_result%%:*}"
    koscc_size="-"
    koscc_run="-"
    koscc_cyc="-"
    if [ "$koscc_status" = "OK" ]; then
        koscc_size="${koscc_result#OK:}"; koscc_size="${koscc_size%%:*}"
        koscc_bin="${koscc_result##*:}"
        koscc_run="$(run_one "$koscc_bin")"
        koscc_cyc="$(read_last_cycles)"
    fi

    # --- compare ---
    delta="-"
    match="n/a"
    if [ "$kcc_status" = "OK" ] && [ "$koscc_status" = "OK" ]; then
        delta=$(( koscc_size - kcc_size ))
    fi

    if [ "$koscc_status" = "OK" ] && [ -n "$expected" ]; then
        if [ "$koscc_run" = "BAD" ]; then
            match="RUN!"
            overall=1
        elif [ "$koscc_run" = "$expected" ]; then
            match="YES"
        else
            match="NO"
            overall=1
        fi
    elif [ "$kcc_status" = "OK" ] && [ "$koscc_status" = "OK" ]; then
        if [ "$koscc_run" = "BAD" ] || { [ -z "$expected" ] && [ "$kcc_run" = "BAD" ]; }; then
            match="RUN!"
            overall=1
        elif [ "$kcc_run" = "$koscc_run" ]; then
            match="YES"
        else
            match="NO"
            overall=1
        fi
    elif [ "$kcc_status" = "OK" ] && [ "$koscc_status" = "SKIP" ]; then
        # Baseline-only: make sure KCC halted cleanly and, when present,
        # matched the explicit oracle.
        if [ "$kcc_run" = "BAD" ]; then
            match="BASE!"
            overall=1
        elif [ -n "$expected" ] && [ "$kcc_run" != "$expected" ]; then
            match="BASE!"
            overall=1
        else
            match="base"
        fi
    elif [ "$kcc_status" != "OK" ]; then
        overall=1
    fi

    cyc_delta_pct="-"
    if [ "$kcc_cyc" != "-" ] && [ "$koscc_cyc" != "-" ] && [ "$kcc_cyc" -gt 0 ]; then
        # Integer percent change, signed. Truncates toward zero — fine for
        # eyeballing trends; baseline.json carries the absolute numbers.
        cyc_delta_pct=$(( (koscc_cyc - kcc_cyc) * 100 / kcc_cyc ))
        cyc_delta_pct="${cyc_delta_pct}%"
    fi

    printf '%-22s | %-12s | %-12s | %-6s | %-8s | %-8s | %-6s | %-9s | %-9s | %-8s | %-11s | %-11s | %s\n' \
        "$base" "$kcc_status" "$koscc_status" "$match" "$kcc_size" "$koscc_size" "$delta" \
        "$kcc_cyc" "$koscc_cyc" "$cyc_delta_pct" "$expected_disp" "$kcc_run" "$koscc_run"

    # Per-function size delta — emitted after the summary row when --per-func
    # is set and both sides linked cleanly. Uses the _name_start/_name_end
    # bracket symbols emitted by KCC and by Z80AsmPrinter. Helper
    # tolerates sdldz80's 9-char label truncation (`_foo_sta`).
    if [ "$PER_FUNC" = "1" ] && [ "$kcc_status" = "OK" ] && [ "$koscc_status" = "OK" ]; then
        kcc_map="$BUILD_DIR/kcc_$base/$base.map"
        koscc_map="$BUILD_DIR/koscc_$base/$base.map"
        if [ -f "$kcc_map" ] && [ -f "$koscc_map" ]; then
            python3 "$HERE/per-func-size.py" "$kcc_map"   > "$BUILD_DIR/kcc_$base/per-func.txt"   || true
            python3 "$HERE/per-func-size.py" "$koscc_map" > "$BUILD_DIR/koscc_$base/per-func.txt" || true
            python3 - "$BUILD_DIR/kcc_$base/per-func.txt" \
                      "$BUILD_DIR/koscc_$base/per-func.txt" "$base" <<'PYEOF'
import sys
kcc_path, koscc_path, test = sys.argv[1:4]
def load(p):
    d = {}
    with open(p) as f:
        for ln in f:
            name, sz = ln.split()
            d[name] = int(sz)
    return d
kcc = load(kcc_path); koscc = load(koscc_path)
names = sorted(set(kcc) | set(koscc))
for n in names:
    k = kcc.get(n, "-"); c = koscc.get(n, "-")
    if isinstance(k, int) and isinstance(c, int):
        d = c - k; print(f"    {test}::{n:20s}  kcc={k:<5}  kos-cc={c:<5}  delta={d:+d}")
    else:
        print(f"    {test}::{n:20s}  kcc={k:<5}  kos-cc={c:<5}  delta=-")
PYEOF
        fi
    fi
done < <(select_sources)

exit $overall

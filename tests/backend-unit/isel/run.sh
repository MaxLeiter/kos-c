#!/usr/bin/env bash
# Backend ISel unit tests (Phase B3).
#
# Runs `llc -march=z80` on each .ll file and greps the resulting asm for
# the z80 mnemonics the selection should have chosen. Pass criterion:
#   (a) llc exits 0 on the input,
#   (b) the grep for each expected mnemonic matches at least once.
#
# These tests do NOT diff against KCC (that is B8's job). They only
# assert "selection picked the right class of instruction."
#
# AsmPrinter wiring lives in B6 (parallel task). If B6 has not landed
# yet the text output may be empty or llc may refuse to emit .s — in
# that case this script will report per-file failures and the M1 gate
# remains open. Each test logs its own status.

set -uo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd "${script_dir}/../../.." && pwd)"
LLC="${repo_root}/third_party/llvm-project/build/bin/llc"

if [ ! -x "${LLC}" ]; then
  echo "run: ${LLC} missing — run ninja llc first" >&2
  exit 2
fi

# LLC_FLAGS: -march=z80 picks up the registered target; -O0 keeps isel
# patterns from being DCE'd before we can inspect them.
LLC_FLAGS=(-march=z80 -O0)

pass=0
fail=0
fail_list=()

check() {
  local name="$1"; shift
  local ll="$1"; shift
  local greps=("$@")

  local asm_out
  asm_out="$("${LLC}" "${LLC_FLAGS[@]}" -o - "${ll}" 2>&1)"
  local rc=$?

  if [ "${rc}" -ne 0 ]; then
    echo "FAIL ${name}: llc exit ${rc}"
    echo "${asm_out}" | head -20 | sed 's/^/    /'
    fail=$((fail+1))
    fail_list+=("${name}")
    return
  fi

  local missing=()
  for pat in "${greps[@]}"; do
    if ! printf '%s\n' "${asm_out}" | grep -Eq -- "${pat}"; then
      missing+=("${pat}")
    fi
  done

  if [ "${#missing[@]}" -eq 0 ]; then
    echo "PASS ${name}"
    pass=$((pass+1))
  else
    echo "FAIL ${name}: missing patterns: ${missing[*]}"
    printf '%s\n' "${asm_out}" | head -30 | sed 's/^/    /'
    fail=$((fail+1))
    fail_list+=("${name}")
  fi
}

# Expected mnemonics per test. On the z80 most i16 ALU ops go through
# HL (add hl,rr) or through 8-bit splits after legalization (sub, and,
# or, xor).
check "add16"        "${script_dir}/add16.ll"        '\badd\b'
check "sub16"        "${script_dir}/sub16.ll"        '\bsub\b'
check "and16"        "${script_dir}/and16.ll"        '\band\b'
check "or16"         "${script_dir}/or16.ll"         '\bor\b'
check "xor16"        "${script_dir}/xor16.ll"        '\bxor\b'
check "load_store16" "${script_dir}/load_store16.ll" '\bld\b'
check "call_i16"     "${script_dir}/call_i16.ll"     '\bcall\b' '\bret\b'
check "branch_eq"    "${script_dir}/branch_eq.ll"    '\b(jp|jr)\b' '\bcp\b'
check "frame_local"  "${script_dir}/frame_local.ll"  '\bix\b' '\bret\b'

echo
echo "===== backend-isel unit tests: ${pass} passed, ${fail} failed ====="
if [ "${fail}" -ne 0 ]; then
  echo "Failed: ${fail_list[*]}"
  exit 1
fi
exit 0

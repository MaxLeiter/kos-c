#!/usr/bin/env bash
# M2 — function calls. M1 plus a program that exercises call/return
# (06_recursion is fib-style, 11_callconv checks ABI edge cases).
set -euo pipefail
: "${GATE_OPT_LEVELS:=0 2}"; export GATE_OPT_LEVELS
source "$(dirname "${BASH_SOURCE[0]}")/_gate_common.sh"
run_gate "M2" 01_arith_int.c 06_recursion.c 11_callconv.c

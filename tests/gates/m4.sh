#!/usr/bin/env bash
# M4 — structs. M3 plus aggregate read/write (04_structs).
set -euo pipefail
: "${GATE_OPT_LEVELS:=0 2}"; export GATE_OPT_LEVELS
source "$(dirname "${BASH_SOURCE[0]}")/_gate_common.sh"
run_gate "M4" 01_arith_int.c 06_recursion.c 11_callconv.c 09_globals.c 04_structs.c

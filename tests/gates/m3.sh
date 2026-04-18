#!/usr/bin/env bash
# M3 — globals. M2 plus a program that reads/writes module-level state.
set -euo pipefail
: "${GATE_OPT_LEVELS:=0 2}"; export GATE_OPT_LEVELS
source "$(dirname "${BASH_SOURCE[0]}")/_gate_common.sh"
run_gate "M3" 01_arith_int.c 06_recursion.c 11_callconv.c 09_globals.c

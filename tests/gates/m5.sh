#!/usr/bin/env bash
# M5 — full corpus minus 05_funcptr (KCC ICEs on it; no baseline to
# diff against). When this gate goes green at both -O0 and -O2 we have
# behavioral parity with KCC for the v1 feature surface.
set -euo pipefail
: "${GATE_OPT_LEVELS:=0 2}"; export GATE_OPT_LEVELS
source "$(dirname "${BASH_SOURCE[0]}")/_gate_common.sh"
run_gate "M5" \
    01_arith_int.c \
    02_arith_long.c \
    03_loops.c \
    04_structs.c \
    06_recursion.c \
    07_strings.c \
    08_switch.c \
    09_globals.c \
    10_bitops.c \
    11_callconv.c

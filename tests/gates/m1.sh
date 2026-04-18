#!/usr/bin/env bash
# M1 — basic int arithmetic. Smallest possible backend smoke test:
# if kos-cc can lower 01_arith_int to working z80, M1 is green.
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/_gate_common.sh"
run_gate "M1" 01_arith_int.c

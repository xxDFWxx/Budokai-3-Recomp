#!/bin/bash
# Budokai 3 recomp: same as run.sh, but with the old CPU renderer instead of the GPU one (for comparisons, or if the
# GPU renderer misbehaves). Log: budokai3-cpu-log.txt.
cd "$(dirname "$0")" || exit 1
export PS2X_GS=cpu
export B3_LOG="$(pwd)/budokai3-cpu-log.txt"
exec ./run.sh "$@"

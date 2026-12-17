#!/usr/bin/env bash
# SPDX-FileCopyrightText: Contributors to the Power Grid Model project <powergridmodel@lfenergy.org>
#
# SPDX-License-Identifier: MPL-2.0

# Interleaved runs of the variant binaries built by build.sh: per round every compiler x variant once, in a rotated
# order, pinned to one CPU. Appends "round compiler variant case op ns" lines to $OUT/results.txt.
# Usage: run.sh <rounds> <samples per process> <variant> ...
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=${OUT:-$here/build}
cpu=${CPU:-2}
rounds=$1 samples=$2; shift 2
jobs=()
for v in "$@"; do for cc in gcc clang; do jobs+=("$cc $v"); done; done
for ((round = 0; round < rounds; ++round)); do
    n=${#jobs[@]}
    for ((i = 0; i < n; ++i)); do
        read -r cc v <<< "${jobs[(i + round) % n]}"
        taskset -c "$cpu" "$out/bench_${cc}_$v" "$samples" | sed "s/^/$round $cc $v /" >> "$out/results.txt"
    done
done

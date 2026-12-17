#!/usr/bin/env bash
# SPDX-FileCopyrightText: Contributors to the Power Grid Model project <powergridmodel@lfenergy.org>
#
# SPDX-License-Identifier: MPL-2.0

# Build bench.cpp once per variant of dense_lu_factor.hpp and per compiler, in $OUT (default ./build).
# A variant is a git revision, a header file, or "work" for the working tree. Usage: build.sh <name>=<rev> ...
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
repo=$(git -C "$here" rev-parse --show-toplevel)
inc=$repo/power_grid_model_c/power_grid_model/include/power_grid_model
hdr=power_grid_model_c/power_grid_model/include/power_grid_model/math_solver/dense_lu_factor.hpp
out=${OUT:-$here/build}
GXX=${GXX:-g++-16}
CLANGXX=${CLANGXX:-clang++}
# clang against the libstdc++ of the same GCC, e.g. --gcc-install-dir=$(brew --prefix gcc)/lib/gcc/current/gcc/x86_64-pc-linux-gnu/16
CLANG_FLAGS=${CLANG_FLAGS:-}
flags=(-std=c++23 -O2 -DNDEBUG)
for spec in "$@"; do
    name=${spec%%=*} rev=${spec#*=}
    tree=$out/include_$name/power_grid_model
    mkdir -p "$tree/math_solver"
    ln -sfn "$inc/common" "$tree/common"
    ln -sfn "$inc/math_solver/sparse_lu_solver.hpp" "$tree/math_solver/sparse_lu_solver.hpp" # includes the variant
    if [[ $rev == work ]]; then cp "$repo/$hdr" "$tree/math_solver/"; elif [[ -f $rev ]]; then cp "$rev" "$tree/math_solver/dense_lu_factor.hpp"; else git -C "$repo" show "$rev:$hdr" > "$tree/math_solver/dense_lu_factor.hpp"; fi
    for cc in gcc clang; do
        cxx=($GXX); [[ $cc == clang ]] && cxx=($CLANGXX $CLANG_FLAGS)
        "${cxx[@]}" "${flags[@]}" -I"$out/include_$name" "$here/bench.cpp" -o "$out/bench_${cc}_$name"
        "${cxx[@]}" "${flags[@]}" -I"$out/include_$name" "$here/codegen.cpp" -S -fno-asynchronous-unwind-tables -o "$out/codegen_${cc}_$name.s"
    done
done

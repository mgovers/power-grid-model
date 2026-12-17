#!/usr/bin/env bash
# SPDX-FileCopyrightText: Contributors to the Power Grid Model project <powergridmodel@lfenergy.org>
#
# SPDX-License-Identifier: MPL-2.0

# Emit assembly (and GCC's branch-probability dump) for snippets.cpp with HINT=0/1/2, at -O2 and -O3.
# Usage: CXX_GCC=g++-16 CXX_CLANG=clang++ ./compare.sh [outdir]
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
out="${1:-${here}/out}"
mkdir -p "${out}"
CXX_GCC="${CXX_GCC:-g++-16}"
CXX_CLANG="${CXX_CLANG:-clang++}"
common=(-std=c++23 -S -masm=intel -fno-asynchronous-unwind-tables -fno-exceptions)

for arch in x86-64 x86-64-v3; do
for opt in O2 O3; do
    for hint in 0 1 2; do
        tag="${arch}_${opt}_h${hint}"
        "${CXX_GCC}" "${common[@]}" "-march=${arch}" "-${opt}" -DHINT=${hint} \
            -fdump-tree-profile_estimate-details -dumpdir "${out}/gcc_${tag}." \
            -o "${out}/gcc_${tag}.s" "${here}/snippets.cpp"
        "${CXX_CLANG}" "${common[@]}" "-march=${arch}" "-${opt}" -DHINT=${hint} \
            -o "${out}/clang_${tag}.s" "${here}/snippets.cpp"
        "${CXX_CLANG}" -std=c++23 "-march=${arch}" -fno-exceptions "-${opt}" -DHINT=${hint} -S -emit-llvm \
            -o "${out}/clang_${tag}.ll" "${here}/snippets.cpp"
    done
done
done
echo "written to ${out}"

#!/usr/bin/env bash
# SPDX-FileCopyrightText: Contributors to the Power Grid Model project <powergridmodel@lfenergy.org>
#
# SPDX-License-Identifier: MPL-2.0

# Dynamic instructions per right-upper solve (callgrind), per compiler and variant built by build.sh.
# Usage: count.sh <variant> ...
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=${OUT:-$here/build}
flags=(-std=c++23 -O2 -DNDEBUG)
for v in "$@"; do
    for cc in gcc clang; do
        cxx=($GXX); [[ $cc == clang ]] && cxx=($CLANGXX $CLANG_FLAGS)
        "${cxx[@]}" "${flags[@]}" -I"$out/include_$v" "$here/codegen.cpp" "$here/count_driver.cpp" -o "$out/count_${cc}_$v"
        valgrind --tool=callgrind --callgrind-out-file="$out/callgrind_${cc}_$v" "$out/count_${cc}_$v" 2> /dev/null
        callgrind_annotate "$out/callgrind_${cc}_$v" 2> /dev/null | grep -o '^ *[0-9,]* ([ 0-9.]*%) .*right_upper_[a-z0-9]*' |
            sed -E 's/^ *([0-9,]+) .*right_upper_([a-z0-9]+)$/\1 \2/' | tr -d , |
            awk -v cc=$cc -v v=$v '{ printf "%s %s %s %.1f\n", cc, v, $2, $1 / 1000 }'
    done
done

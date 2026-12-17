# SPDX-FileCopyrightText: Contributors to the Power Grid Model project <powergridmodel@lfenergy.org>
#
# SPDX-License-Identifier: MPL-2.0

# Homebrew compilers used for the report (sourced by run.sh; adjust per machine).
# clang is pointed at the libstdc++ of the same GCC 16, so that both compilers see the same library.
brew_prefix=/home/linuxbrew/.linuxbrew
gcc_prefix=$brew_prefix/opt/gcc
export PATH=$brew_prefix/bin:$brew_prefix/opt/llvm/bin:$PATH
export GXX=g++-16 CLANGXX=clang++
export CLANG_FLAGS="-Wno-unused-command-line-argument -nostdinc++ -isystem $gcc_prefix/include/c++/16 -isystem $gcc_prefix/include/c++/16/x86_64-pc-linux-gnu -L$brew_prefix/lib/gcc/current -Wl,-rpath,$brew_prefix/lib/gcc/current"

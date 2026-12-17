// SPDX-FileCopyrightText: Contributors to the Power Grid Model project <powergridmodel@lfenergy.org>
//
// SPDX-License-Identifier: MPL-2.0

// Calls the out-of-line right-upper solves of codegen.cpp on factorized blocks, for dynamic instruction counts
// (valgrind --tool=callgrind; count.sh): instructions per solve = Ir of the function / calls.
#include "power_grid_model/math_solver/dense_lu_factor.hpp"

#include <random>

namespace power_grid_model::math_solver {
using three_phase_tensor::Array;
#define DECLARE(T, n, name) void name(Array<T, n, n> const& lu, Array<T, n, n>& rhs);
DECLARE(double, 2, right_upper_real2)
DECLARE(double, 4, right_upper_real4)
DECLARE(double, 6, right_upper_real6)
DECLARE(double, 12, right_upper_real12)
DECLARE(DoubleComplex, 2, right_upper_complex2)
DECLARE(DoubleComplex, 3, right_upper_complex3)
DECLARE(DoubleComplex, 6, right_upper_complex6)
#undef DECLARE

template <class T, int n> void run(void (*solve)(Array<T, n, n> const&, Array<T, n, n>&)) {
    std::mt19937_64 gen{42};
    std::uniform_real_distribution<double> dist{-1.0, 1.0};
    auto const value = [&] {
        if constexpr (std::same_as<T, double>) {
            return dist(gen);
        } else {
            return T{dist(gen), dist(gen)};
        }
    };
    Array<T, n, n> lu;
    Array<T, n, n> rhs;
    for (Idx r = 0; r < n; ++r) {
        for (Idx c = 0; c < n; ++c) {
            lu(r, c) = value();
            rhs(r, c) = value();
        }
        lu(r, r) += T{static_cast<double>(n)};
    }
    typename DenseLUFactor<Array<T, n, n>>::BlockPerm perm{};
    bool perturbed = false;
    DenseLUFactor<Array<T, n, n>>::factorize_block_in_place(lu, perm, 0.0, false, perturbed);
    for (int i = 0; i < 1000; ++i) {
        auto x = rhs;
        solve(lu, x);
        asm volatile("" : : "r"(&x) : "memory");
    }
}
} // namespace power_grid_model::math_solver

int main() {
    using namespace power_grid_model::math_solver;
    run<double, 2>(right_upper_real2);
    run<double, 4>(right_upper_real4);
    run<double, 6>(right_upper_real6);
    run<double, 12>(right_upper_real12);
    run<power_grid_model::DoubleComplex, 2>(right_upper_complex2);
    run<power_grid_model::DoubleComplex, 3>(right_upper_complex3);
    run<power_grid_model::DoubleComplex, 6>(right_upper_complex6);
}

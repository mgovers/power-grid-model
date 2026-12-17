// SPDX-FileCopyrightText: Contributors to the Power Grid Model project <powergridmodel@lfenergy.org>
//
// SPDX-License-Identifier: MPL-2.0

// Out-of-line instantiations of the right-upper solve, for reading the generated code (build.sh -S).
// flatten: the whole solve in one function per size, as where it is inlined into the sparse LU factorization.
#include "power_grid_model/math_solver/dense_lu_factor.hpp"

namespace power_grid_model::math_solver {
using three_phase_tensor::Array;
#define RIGHT_UPPER(T, n, name)                                                                                        \
    [[gnu::flatten]] void name(Array<T, n, n> const& lu, Array<T, n, n>& rhs) {                                        \
        DenseLUFactor<Array<T, n, n>>::triangular_solve_inplace<TriangularSolveSide::right, TriangularFactor::upper>(  \
            lu, rhs);                                                                                                  \
    }
RIGHT_UPPER(double, 2, right_upper_real2)
RIGHT_UPPER(double, 4, right_upper_real4)
RIGHT_UPPER(double, 6, right_upper_real6)
RIGHT_UPPER(double, 12, right_upper_real12)
RIGHT_UPPER(DoubleComplex, 2, right_upper_complex2)
RIGHT_UPPER(DoubleComplex, 3, right_upper_complex3)
RIGHT_UPPER(DoubleComplex, 6, right_upper_complex6)
#undef RIGHT_UPPER
} // namespace power_grid_model::math_solver

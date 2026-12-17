// SPDX-FileCopyrightText: Contributors to the Power Grid Model project <powergridmodel@lfenergy.org>
//
// SPDX-License-Identifier: MPL-2.0

// Codegen probe for the [[likely]] sites in fixed_array.hpp. Self-contained copies of the kernels, so it can be fed
// to any compiler / Compiler Explorer without the PGM include tree.
//
//   HINT=0  no attribute (compiler estimates the probability itself)
//   HINT=1  [[likely]] on the fast path (as on the branches)
//   HINT=2  fallback moved into a [[gnu::cold]] [[gnu::noinline]] helper, no attribute on the branch
//           (reference only: compiler specific, not proposed for the code base)
//
// Build: see compare.sh.

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>

#ifndef HINT
#define HINT 1
#endif
#if HINT == 1
#define FAST_PATH [[likely]]
#else
#define FAST_PATH
#endif

using DoubleComplex = std::complex<double>;
using Idx = std::ptrdiff_t;

#if HINT == 2
[[gnu::cold]] [[gnu::noinline]] DoubleComplex divide_fallback(DoubleComplex const& x, DoubleComplex const& y) {
    return x / y;
}
#else
inline DoubleComplex divide_fallback(DoubleComplex const& x, DoubleComplex const& y) { return x / y; }
#endif

// ---- pgm/feature/custom-3ph-tensor-final: fixed_array.hpp divide_unchecked + divide ----
constexpr DoubleComplex divide_unchecked(DoubleComplex const& x, DoubleComplex const& y) {
    double const inv_scale = 1.0 / std::max(std::abs(y.real()), std::abs(y.imag()));
    double const c = y.real() * inv_scale;
    double const d = y.imag() * inv_scale;
    double const factor = inv_scale / ((c * c) + (d * d));
    return {((x.real() * c) + (x.imag() * d)) * factor, ((x.imag() * c) - (x.real() * d)) * factor};
}
inline DoubleComplex divide(DoubleComplex const& x, DoubleComplex const& y) {
    DoubleComplex const result = divide_unchecked(x, y);
    constexpr double max = std::numeric_limits<double>::max();
    if (std::abs(result.real()) <= max && std::abs(result.imag()) <= max) FAST_PATH {
        return result;
    }
    return divide_fallback(x, y);
}

// Same as divide, but one non-short-circuit test written as in all_finite, so the hint covers the whole condition.
inline DoubleComplex divide_single_test(DoubleComplex const& x, DoubleComplex const& y) {
    DoubleComplex const result = divide_unchecked(x, y);
    constexpr double max = std::numeric_limits<double>::max();
    bool finite = std::abs(result.real()) <= max; // false for inf and NaN
    finite &= std::abs(result.imag()) <= max;
    if (finite) FAST_PATH {
        return result;
    }
    return divide_fallback(x, y);
}

// ---- pgm/experiment/no-eigen: fixed_array.hpp divide (pre-scaled operands) ----
inline DoubleComplex divide_no_eigen(DoubleComplex const& x, DoubleComplex const& y) {
    double const inv_scale = 1.0 / std::max(std::abs(y.real()), std::abs(y.imag()));
    double const yr = y.real() * inv_scale;
    double const yi = y.imag() * inv_scale;
    double const inv_norm = 1.0 / ((yr * yr) + (yi * yi));
    double const xr = x.real() * inv_scale;
    double const xi = x.imag() * inv_scale;
    DoubleComplex const result{((xr * yr) + (xi * yi)) * inv_norm, ((xi * yr) - (xr * yi)) * inv_norm};
    constexpr double max = std::numeric_limits<double>::max();
    if (std::abs(result.real()) <= max && std::abs(result.imag()) <= max) FAST_PATH {
        return result;
    }
    return divide_fallback(x, y);
}

// ---- array operator/ for complex operands (feature branch) ----
template <int N> struct Vec {
    DoubleComplex v[N];
};
template <int N> constexpr bool all_finite(Vec<N> const& a) {
    constexpr double max = std::numeric_limits<double>::max();
    bool result = true;
    for (Idx i = 0; i < N; ++i) {
        result &= std::abs(a.v[i].real()) <= max;
        result &= std::abs(a.v[i].imag()) <= max;
    }
    return result;
}
#if HINT == 2
template <int N> [[gnu::cold]] [[gnu::noinline]] Vec<N> array_divide_fallback(Vec<N> const& a, Vec<N> const& b) {
#else
template <int N> Vec<N> array_divide_fallback(Vec<N> const& a, Vec<N> const& b) {
#endif
    Vec<N> r;
    for (Idx i = 0; i < N; ++i) {
        r.v[i] = a.v[i] / b.v[i];
    }
    return r;
}
template <int N> Vec<N> operator/(Vec<N> const& a, Vec<N> const& b) {
    Vec<N> result;
    for (Idx i = 0; i < N; ++i) {
        result.v[i] = divide_unchecked(a.v[i], b.v[i]);
    }
    if (all_finite(result)) FAST_PATH {
        return result;
    }
    return array_divide_fallback(a, b);
}

// ---- probes (extern "C" for readable asm labels) ----
extern "C" {
// K1: scalar divide at a function boundary (e.g. inv(DoubleComplex), 1 / determinant in inv(3x3)).
DoubleComplex k1_divide(DoubleComplex const& x, DoubleComplex const& y) { return divide(x, y); }
DoubleComplex k1b_divide_no_eigen(DoubleComplex const& x, DoubleComplex const& y) { return divide_no_eigen(x, y); }

// K2: scalar divide in a loop over buses / branches (e.g. sym current injection conj(s / u)).
void k2_divide_loop(DoubleComplex* __restrict out, DoubleComplex const* __restrict s, DoubleComplex const* __restrict u,
                    Idx n) {
    for (Idx i = 0; i < n; ++i) {
        out[i] = std::conj(divide(s[i], u[i]));
    }
}
void k2b_divide_loop_no_eigen(DoubleComplex* __restrict out, DoubleComplex const* __restrict s,
                              DoubleComplex const* __restrict u, Idx n) {
    for (Idx i = 0; i < n; ++i) {
        out[i] = std::conj(divide_no_eigen(s[i], u[i]));
    }
}

// K5: K1 / K2 with divide_single_test.
DoubleComplex k5_divide_single_test(DoubleComplex const& x, DoubleComplex const& y) { return divide_single_test(x, y); }
void k6_divide_single_test_loop(DoubleComplex* __restrict out, DoubleComplex const* __restrict s,
                                DoubleComplex const* __restrict u, Idx n) {
    for (Idx i = 0; i < n; ++i) {
        out[i] = std::conj(divide_single_test(s[i], u[i]));
    }
}

// K3: 3-phase array quotient at a function boundary.
void k3_array_divide(Vec<3>* out, Vec<3> const& a, Vec<3> const& b) { *out = a / b; }

// K4: 3-phase array quotient in a loop (asym current injection).
void k4_array_divide_loop(Vec<3>* __restrict out, Vec<3> const* __restrict s, Vec<3> const* __restrict u, Idx n) {
    for (Idx i = 0; i < n; ++i) {
        out[i] = s[i] / u[i];
    }
}
}

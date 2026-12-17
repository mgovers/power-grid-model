// SPDX-FileCopyrightText: Contributors to the Power Grid Model project <powergridmodel@lfenergy.org>
//
// SPDX-License-Identifier: MPL-2.0

// Microbenchmark of the dense LU block kernels, as the sparse LU solver uses them per pivot:
//   factorize the diagonal block, then for one off-diagonal pair
//   U block: permute rows, left-lower solve;  L block: permute columns, right-upper solve.
// And PGM's sparse LU prefactorization of a block-tridiagonal matrix (a chain of buses), per bus: the same per-pivot
// steps plus one Schur-complement update and the sparse bookkeeping.
// Built once per variant of dense_lu_factor.hpp (see build.sh); the variant only changes the right-upper solve.
// Prints, per case, the median ns per operation over the samples of this process.

#include "power_grid_model/math_solver/dense_lu_factor.hpp"
#include "power_grid_model/math_solver/sparse_lu_solver.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>
#include <string_view>
#include <vector>

namespace {
using namespace power_grid_model;
using namespace power_grid_model::math_solver;
using three_phase_tensor::Array;

template <class T> void escape(T const& value) { asm volatile("" : : "r"(&value) : "memory"); }

template <class T> T random_value(std::mt19937_64& gen) {
    std::uniform_real_distribution<double> dist{-1.0, 1.0};
    if constexpr (std::same_as<T, double>) {
        return dist(gen);
    } else {
        return T{dist(gen), dist(gen)};
    }
}

template <class T, int n> struct Set {
    Array<T, n, n> diagonal;
    Array<T, n, n> lower;
    Array<T, n, n> upper;
};

template <class T, int n> std::vector<Set<T, n>> make_sets(Idx count) {
    std::mt19937_64 gen{42};
    std::vector<Set<T, n>> sets(count);
    for (auto& set : sets) {
        for (Idx r = 0; r < n; ++r) {
            for (Idx c = 0; c < n; ++c) {
                set.diagonal(r, c) = random_value<T>(gen);
                set.lower(r, c) = random_value<T>(gen);
                set.upper(r, c) = random_value<T>(gen);
            }
            set.diagonal(r, r) += T{static_cast<double>(n)}; // well conditioned, as admittance blocks
        }
    }
    return sets;
}

template <class F> double median_ns(F&& op, Idx ops_per_sample, Idx samples) {
    std::vector<double> ns(samples);
    for (Idx warmup = 0; warmup < 3; ++warmup) {
        op();
    }
    for (auto& value : ns) {
        auto const start = std::chrono::steady_clock::now();
        op();
        auto const stop = std::chrono::steady_clock::now();
        value = std::chrono::duration<double, std::nano>(stop - start).count() / static_cast<double>(ops_per_sample);
    }
    std::ranges::nth_element(ns, ns.begin() + samples / 2);
    return ns[samples / 2];
}

template <class T, int n> void bench(std::string_view name, Idx samples) {
    using LUFactor = DenseLUFactor<Array<T, n, n>>;
    constexpr Idx set_count = 32;
    Idx const repeats = std::max<Idx>(1, 20000 / (n * n * n)); // ~1-10 ms per sample
    auto const sets = make_sets<T, n>(set_count);
    Idx const ops = repeats * set_count;

    // factorize + one U and one L block solve
    double const full = median_ns(
        [&sets, repeats] {
            for (Idx rep = 0; rep < repeats; ++rep) {
                for (auto const& set : sets) {
                    auto diagonal = set.diagonal;
                    auto lower = set.lower;
                    auto upper = set.upper;
                    typename LUFactor::BlockPerm perm{};
                    bool perturbed = false;
                    LUFactor::factorize_block_in_place(diagonal, perm, 0.0, false, perturbed);
                    perm.p.permute_rows_in_place(upper);
                    LUFactor::template triangular_solve_inplace<TriangularSolveSide::left, TriangularFactor::lower>(
                        diagonal, upper);
                    perm.q.permute_columns_in_place(lower);
                    LUFactor::template triangular_solve_inplace<TriangularSolveSide::right, TriangularFactor::upper>(
                        diagonal, lower);
                    escape(upper);
                    escape(lower);
                }
            }
        },
        ops, samples);

    // right-upper solve alone, on pre-factorized diagonal blocks
    std::vector<Set<T, n>> factorized = sets;
    for (auto& set : factorized) {
        typename LUFactor::BlockPerm perm{};
        bool perturbed = false;
        LUFactor::factorize_block_in_place(set.diagonal, perm, 0.0, false, perturbed);
    }
    double const right_upper = median_ns(
        [&factorized, repeats] {
            for (Idx rep = 0; rep < repeats; ++rep) {
                for (auto const& set : factorized) {
                    auto lower = set.lower;
                    LUFactor::template triangular_solve_inplace<TriangularSolveSide::right, TriangularFactor::upper>(
                        set.diagonal, lower);
                    escape(lower);
                }
            }
        },
        ops, samples);
    // sparse LU prefactorization of a chain of buses, per bus; the matrix is restored outside the timed region
    constexpr Idx buses = 200;
    using Block = Array<T, n, n>;
    using Vector = Array<T, n, 1>;
    std::vector<Idx> row_indptr{0};
    std::vector<Idx> col_indices;
    std::vector<Idx> diag_lu;
    std::vector<Block> matrix;
    for (Idx bus = 0; bus < buses; ++bus) {
        for (Idx col = std::max<Idx>(bus - 1, 0); col <= std::min(bus + 1, buses - 1); ++col) {
            if (col == bus) {
                diag_lu.push_back(static_cast<Idx>(col_indices.size()));
                auto block = sets[bus % set_count].diagonal;
                for (Idx r = 0; r < n; ++r) {
                    block(r, r) += T{2.0 * n}; // dominant over the two neighbours
                }
                matrix.push_back(block);
            } else {
                matrix.push_back(col < bus ? sets[bus % set_count].lower : sets[col % set_count].upper);
            }
            col_indices.push_back(col);
        }
        row_indptr.push_back(static_cast<Idx>(col_indices.size()));
    }
    SparseLUSolver<Block, Vector, Vector> solver{row_indptr, col_indices, diag_lu};
    typename SparseLUSolver<Block, Vector, Vector>::BlockPermArray perm(buses);
    std::vector<Block> data = matrix;
    std::vector<double> ns(samples);
    for (Idx sample = -3; sample < samples; ++sample) {
        std::ranges::copy(matrix, data.begin());
        auto const start = std::chrono::steady_clock::now();
        solver.prefactorize(data, perm);
        auto const stop = std::chrono::steady_clock::now();
        escape(data);
        if (sample >= 0) {
            ns[sample] = std::chrono::duration<double, std::nano>(stop - start).count() / static_cast<double>(buses);
        }
    }
    std::ranges::nth_element(ns, ns.begin() + samples / 2);
    double const sparse = ns[samples / 2];
    std::printf("%s full %.3f\n%s right_upper %.3f\n%s sparse %.3f\n", name.data(), full, name.data(), right_upper,
                name.data(), sparse);
}
} // namespace

int main(int argc, char** argv) {
    Idx const samples = argc > 1 ? std::atoi(argv[1]) : 101;
    bench<double, 2>("real2", samples);
    bench<double, 4>("real4", samples);
    bench<double, 6>("real6", samples);
    bench<double, 12>("real12", samples);
    bench<DoubleComplex, 2>("complex2", samples);
    bench<DoubleComplex, 3>("complex3", samples);
    bench<DoubleComplex, 6>("complex6", samples);
}

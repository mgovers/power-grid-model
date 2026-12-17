<!--
SPDX-FileCopyrightText: Contributors to the Power Grid Model project <powergridmodel@lfenergy.org>

SPDX-License-Identifier: MPL-2.0
-->

# Cost of the overflow-safe right-upper solve (859ea1e) in the dense LU

**Verdict.** `859ea1e` is not cheap enough. It costs **+1 to +19 %** of PGM's sparse LU prefactorization per bus on
GCC 16 and **+1 to +30 %** on clang 23 (real 2×2 on clang: −18 %, an accident explained below). The aim was below
~1 %. A cheaper variant with the same overflow safety is
`0e9bc36` on this branch (P below). It brings the cost down to **+1 to +4 %**. Two outliers: GCC real 4×4 is even −6 %,
probably a code-layout effect, and clang real 2×2 is +7 %, explained below. It does not reach 1 % either. The only measured variant near 0 % checks only the reciprocal (D),
and D does not cover Copilot's complex case. I recommend replacing `859ea1e` with `0e9bc36`.

## Setup

- Cloud VM: Intel Xeon @ 2.30 GHz, 4 vCPU, Linux. Default x86-64 target (SSE2), `-std=c++23 -O2 -DNDEBUG`.
- **GCC 16.2.0** and **clang 23.1.7**, both from Homebrew. clang uses the libstdc++ of the same GCC 16 (`env.sh`).
  MSVC and clang-cl are not available on this VM, so this report has no numbers for them.
- Interleaved runs: each round runs every compiler × variant binary once, in a rotated order, pinned to one CPU.
  Each process reports the median of 51 samples. The tables show the median over rounds of the per-round ratio
  to A, because variants in the same round ran back to back. Final run: 15 rounds (A B C D M0). Confirmation run:
  9 rounds (A B M0 P). The interquartile range is 0.1–2 % for nearly all cells; see `results/` and `analyze.py`.
- Block sizes, from the code: real 2×2 / 6×6 (Newton-Raphson PF sym / asym), real 4×4 / 12×12 (Newton-Raphson SE),
  complex 2×2 / 6×6 (iterative linear SE), complex 3×3 (asym `ComplexTensor`: iterative current, linear PF,
  short circuit).

| variant | what |
|---|---|
| A | `c7317a4` (parent; same dense LU as the PR #4 head `18132b7`): multiply by `divide(1, d)`, no check |
| B | `859ea1e`: copy of the column, multiply, `all_finite` per coefficient, per-coefficient `divide` fallback |
| C | B with a cheaper `all_finite`: one sum, one test (`variants/C.patch`) |
| D | only the reciprocal is tested: multiply if finite, else divide (`variants/D.patch`): **incomplete**, see below |
| M0 / P | `0e9bc36` before and after a cosmetic tidy-up of its cold loop (clang code identical, GCC differs only in cold code) |

Metrics, all in ns:
- **sparse**: `SparseLUSolver::prefactorize` of a block-tridiagonal matrix (a chain of 200 buses), per bus. Each
  bus has a dense factorization, one U block (left-lower), one L block (right-upper), one Schur update and the
  sparse bookkeeping. This is the most realistic of the three metrics.
- **full**: factorize one block, then one U-block solve and one L-block solve.
- **right_upper**: the changed solve alone.

## Results

Change against A (median per-round ratio). P comes from the confirmation run; C, D and M0 from the final run.
M0 and P agree within about 2.5 percentage points.

**sparse LU prefactorization per bus**

| block | gcc A ns | gcc B | gcc C | gcc D | gcc **P** | clang A ns | clang B | clang C | clang D | clang **P** |
|---|---|---|---|---|---|---|---|---|---|---|
| real2 | 38.4 | +0.7% | -0.1% | +0.1% | +0.9% | 35.8 | -18.2% | -19.7% | -19.9% | +7.3% |
| real4 | 123.9 | +12.0% | -6.5% | -8.1% | -6.3% | 103.2 | +1.2% | +2.7% | +0.1% | +2.3% |
| real6 | 254.9 | +19.4% | +2.0% | -0.1% | +2.8% | 260.6 | +10.1% | +12.0% | +1.2% | +3.7% |
| real12 | 1328.7 | +6.2% | +2.5% | +1.2% | +2.7% | 1604.1 | +4.2% | +4.7% | -0.8% | +3.6% |
| complex2 | 72.5 | +7.8% | +3.1% | -0.2% | +2.2% | 67.1 | +30.4% | +33.4% | +26.4% | +1.6% |
| complex3 | 157.9 | +6.4% | +4.0% | +0.7% | +3.6% | 130.6 | +12.3% | +11.2% | +5.0% | +1.0% |
| complex6 | 829.8 | +4.4% | +3.2% | -0.3% | +2.3% | 891.3 | +6.8% | +5.7% | +0.4% | +2.1% |

**factorize + one U and one L block solve**

| block | gcc A ns | gcc B | gcc C | gcc D | gcc **P** | clang A ns | clang B | clang C | clang D | clang **P** |
|---|---|---|---|---|---|---|---|---|---|---|
| real2 | 24.6 | +1.6% | +4.2% | +0.2% | +3.2% | 25.2 | -30.9% | -30.1% | -30.8% | -29.4% |
| real4 | 92.9 | +23.9% | +3.6% | +0.6% | +4.0% | 88.4 | +0.7% | +0.5% | -0.1% | +0.2% |
| real6 | 236.0 | +16.1% | +1.4% | -0.2% | +1.8% | 221.0 | +12.4% | +11.4% | +3.3% | +4.4% |
| real12 | 1154.7 | +7.9% | +3.0% | +1.6% | +3.4% | 1405.3 | +4.1% | +5.2% | -0.3% | +2.6% |
| complex2 | 46.4 | +11.1% | +6.5% | +1.7% | +4.6% | 45.1 | +33.0% | +33.9% | +25.4% | +3.2% |
| complex3 | 108.2 | +13.0% | +3.9% | -0.3% | +4.8% | 116.8 | +13.5% | +12.2% | +6.8% | +3.3% |
| complex6 | 637.1 | +5.4% | +4.3% | +0.6% | +2.8% | 718.7 | +7.0% | +6.6% | +0.9% | +1.3% |

**right-upper solve alone**

| block | gcc A ns | gcc B | gcc C | gcc D | gcc **P** | clang A ns | clang B | clang C | clang D | clang **P** |
|---|---|---|---|---|---|---|---|---|---|---|
| real2 | 2.1 | +48.4% | +23.8% | +7.0% | +22.3% | 8.8 | -74.2% | -71.9% | -74.9% | -72.7% |
| real4 | 7.8 | +340.7% | +30.9% | +8.6% | +29.1% | 5.1 | +55.8% | +63.9% | +16.0% | +66.6% |
| real6 | 26.9 | +203.9% | +20.3% | +3.2% | +20.8% | 26.3 | +68.6% | +66.7% | +7.1% | +23.6% |
| real12 | 129.1 | +55.1% | +22.4% | +8.1% | +23.7% | 127.3 | +34.0% | +36.4% | -0.9% | +25.1% |
| complex2 | 13.4 | +47.0% | +26.6% | +2.9% | +23.5% | 13.1 | +104.0% | +107.9% | +74.8% | +15.4% |
| complex3 | 29.5 | +38.3% | +17.7% | +1.5% | +20.3% | 34.2 | +55.9% | +56.8% | +29.1% | +14.4% |
| complex6 | 167.8 | +20.5% | +11.2% | -2.0% | +8.3% | 173.0 | +29.0% | +27.9% | +2.5% | +10.2% |

**Dynamic instructions per right-upper solve** (callgrind; `count.sh`)

| block | compiler | A | B | C | D | P |
|---|---|---|---|---|---|---|
| real2 | gcc | 17 | 51 (+200%) | 40 (+135%) | 30 (+76%) | 37 (+118%) |
| real2 | clang | 21 | 31 (+48%) | 36 (+71%) | 28 (+33%) | 35 (+67%) |
| real4 | gcc | 152 | 338 (+122%) | 210 (+38%) | 173 (+14%) | 214 (+41%) |
| real4 | clang | 77 | 128 (+66%) | 136 (+77%) | 100 (+30%) | 128 (+66%) |
| real6 | gcc | 363 | 764 (+110%) | 478 (+32%) | 393 (+8%) | 519 (+43%) |
| real6 | clang | 307 | 534 (+74%) | 523 (+70%) | 389 (+27%) | 413 (+35%) |
| real12 | gcc | 1973 | 3496 (+77%) | 2405 (+22%) | 2033 (+3%) | 2406 (+22%) |
| real12 | clang | 2006 | 2777 (+38%) | 2766 (+38%) | 2212 (+10%) | 2334 (+16%) |
| complex2 | gcc | 179 | 232 (+30%) | 214 (+20%) | 186 (+4%) | 199 (+11%) |
| complex2 | clang | 184 | 250 (+36%) | 248 (+35%) | 240 (+30%) | 206 (+12%) |
| complex3 | gcc | 427 | 583 (+37%) | 504 (+18%) | 437 (+2%) | 466 (+9%) |
| complex3 | clang | 390 | 474 (+22%) | 453 (+16%) | 429 (+10%) | 432 (+11%) |
| complex6 | gcc | 2363 | 2819 (+19%) | 2772 (+17%) | 2436 (+3%) | 2502 (+6%) |
| complex6 | clang | 1209 | 1491 (+23%) | 1425 (+18%) | 1281 (+6%) | 1294 (+7%) |

## Codegen of 859ea1e (B)

Read from the `-S` output of `codegen.cpp`; `codegen_facts.py` summarises it.

- **Update loop.** The subtraction of the solved columns is vectorised exactly as in A on both compilers (GCC:
  `mulpd`/`subpd` per row pair). It did not change.
- **GCC: `all_finite` is not unrolled or vectorised.** Its range-for over the `std::array` runs as a scalar loop of
  9 instructions per double (`movsd`, `andpd`, `comisd`, `setnb`, `and`, loop control), once per column.
- **GCC: the copy is not optimised away.** The product (`quotient`) is stored to the stack so that the scalar loop
  can read it; `x` stays in registers for the fallback.
- **GCC: the fallback is out of line** (after the `ret`) and stays vectorised (`divpd`).
- **clang vectorises `all_finite`** (`cmpnlepd` and `movmskpd`). Here the cost is register allocation and unrolling
  instead. The fallback in the column loop keeps both columns alive, so the column moves to the stack: 27/51 stack
  accesses for real 6×6/12×12 (A: 0). For complex it also forces a `__divdc3` call path into the loop. clang also
  no longer fully unrolls the column loop of real 4×4 and 6×6, as it does in A. Its fallback lambda is a call, not
  inlined.
- **D shows the same effect on clang.** D has no copy, and its only extra work is one scalar test of the
  reciprocal. Yet D still costs clang +26 % on complex 2×2 in the sparse metric, because a call (`__divdc3`) in a
  branch inside the column loop is enough to put the column on the stack.

## The cheaper variant: 0e9bc36

1. The column is scaled **in place**: there is no copy.
2. **One sum, one test**: `sum += x[r]` over the column, then the finiteness test of the sum. A sum is finite only if
   every term is: inf + finite is inf, inf − inf is NaN, NaN stays NaN. This catches the same columns as the
   per-coefficient test, with one add per coefficient, packed for complex. A finite column whose sum overflows
   (coefficients near 1e308) gives a false alarm, which only takes the slow path, and that path is exact.
3. **No cold code in the hot loop.** On failure the loop exits with `break`. A separate loop then solves that column
   and the remaining ones again, by division. This is exact because `rhs(:, c)` is only written after its test: the
   recomputed column is bitwise the same as before, so column c equals B's result. The columns after it are divided
   rather than multiplied by the reciprocal, which differs at ulp level, and only once an overflow has occurred.

With these steps, both compilers keep A's register allocation in the hot loop: no stack traffic for real blocks on
either compiler. Several attempts that shared the update loop with the cold loop made GCC much slower, so the cold
loop repeats it:
- a lambda returning the column: GCC complex 6×6 +80 % on the solve;
- a helper updating `x` by reference: GCC real 12×12 +125 %.

**What is left.** The remaining cost is the sum: one add per coefficient, plus the test and branch per column. On the
right-upper solve alone that is +8 to +30 %. The right-upper solve is 5–26 % of the sparse per-bus work, so this
comes to +1 to +4 % overall.

**Outlier: clang real 2×2, sparse +7 %.** A and P store a column of the 2×2 block as two 8-byte `movsd`. B, C and D
happen to store it as one 16-byte `movupd`: their check makes clang's SLP vectoriser pack the pair. The next user,
`subtract_dot`, loads the block with 16-byte loads. A 16-byte load cannot be forwarded from two 8-byte stores, so A
stalls (that is also why clang A takes 8.8 ns on the solve alone, against 2.1 ns for GCC). The −18 % of B is
therefore not inherent to B; A has the same stall. This is the likely cause; there are no performance counters on
this VM to confirm it. It is a separate, existing clang issue in PR #4 and is worth a look on the laptop harness.

## Which overflow cases each variant covers

The inputs are finite and d ≠ 0. Note that `factorize_block_in_place` rejects pivots that are not normal, so
case 1 only arises when the solve is called directly (as in the unit test).

1. **The reciprocal overflows.** For real d this means |d| < 1/DBL_MAX ≈ 5.6e-309, a subnormal; for complex d, a tiny
   |d|. Then inv = inf, and the product is inf, or NaN where x = 0.
2. **Complex: finite reciprocal, but the quotient's modulus is above DBL_MAX.** Copilot's example:
   d = 1e-154 + 5e-155i gives inv = 8e153 − 4e153i, which is finite. With x = 8.5e153 + 2.55e154i, the partial
   product 2.55e154 · 8e153 = 2.04e308 overflows, while x/d = 1.7e308·(1 + i) has finite components.
3. **Any type: the quotient is within a few ulps of DBL_MAX.** The two roundings of x · fl(1/d) can carry a finite
   quotient over the range.

A finite reciprocal therefore does not guarantee a finite product (cases 2 and 3). A test of the reciprocal alone
(D) covers only case 1: the unit tests confirm D fails both complex subcases and passes the real subnormal one. B
and P test the products themselves, so they cover cases 1–3. The test `0e9bc36` adds covers a middle column that
overflows, with a later column that depends on it (the tail loop).

A scalar-only test that *is* complete would be a bound on the reciprocal: |inv| ≤ 1 for real, max(|Re inv|,
|Im inv|) ≤ 1/2 for complex. Then each product (each partial product, for complex) is at most |x| or DBL_MAX/2, and
cannot overflow. But pivots below 1–2 are common: per-unit values, and the saddle-point SE blocks after pivoting. So
this test would still need the checked path as a data-dependent branch. I did not implement it.

None of the variants addresses the precision loss of a subnormal reciprocal (|d| > ~4.5e307). That would give a
finite but slightly inexact product, and it is not an overflow case.

## Caveats

- One noisy cloud VM, not the laptop. Most cells have IQRs of 0.1–2 %; a few outliers are visible in `results/`.
  Treat differences below about 1–2 % as noise.
- The codegen and instruction counts use out-of-line `[[gnu::flatten]]` instances (`codegen.cpp`). The benchmark
  inlines the solve into its loop. Even with flatten, clang keeps some `unrolled_for` lambdas as calls; for complex
  6×6 it does so in A as well.
- MSVC and clang-cl were not measured. Since the GCC and clang results depend on register allocation and unrolling
  more than on instruction counts, MSVC should be checked on the laptop harness before merging.

## Reproduce

```bash
. ./env.sh   # compiler paths; adjust per machine
./build.sh A=c7317a4 B=859ea1e P=0e9bc36 C=<header patched with variants/C.patch> D=<…D.patch>
./run.sh 15 51 A B C D P && python3 analyze.py build/results.txt A                      # full tables with spread
python3 analyze.py build/results.txt A sparse B C D P                                   # compact table
./count.sh A B C D P                                                                    # instructions (valgrind)
python3 codegen_facts.py build/codegen_*.s                                              # stack traffic, cold code
```

`results/main.txt` (A B C D M0, 15 rounds), `results/confirm.txt` (A B M0 P, 9 rounds) and `results/instructions.txt`
hold the raw data of this report.

## Addendum: assert-only (Q, branch `pgm/experiment/no-eigen-wip-assert`)

Q is the parent's multiply-by-reciprocal plus `assert(is_normal(lu_matrix(c, c)))`, with no check and no fallback.
With `NDEBUG` its binaries are byte-identical to A, so its cost is A's. Change against P (9 rounds,
`results/assert.txt`; this VM ran about 15 % slower than for the tables above, so compare ratios only):

| block | sparse gcc | sparse clang | right-upper gcc | right-upper clang |
|---|---|---|---|---|
| real2 | -3.5% | -4.5% | -21.9% | +244.6% (A's store-forwarding stall) |
| real4 | +4.6% | -1.3% | -24.3% | -40.2% |
| real6 | -7.8% | -3.9% | -21.7% | -19.4% |
| real12 | -7.5% | -2.0% | -21.6% | -18.1% |
| complex2 | -2.2% | -1.9% | -20.1% | -13.2% |
| complex3 | -4.8% | -1.3% | -19.2% | -12.0% |
| complex6 | -2.8% | -2.2% | -8.8% | -10.6% |

**The precondition holds.** Every diagonal of U that reaches the right-upper solve is normal:
- The only production caller is `sparse_lu_solver.hpp:269`. It uses the pivot block that `factorize_block_in_place`
  factorised just above (line 181), and nothing changes that block in between.
- The final check in `factorize_block_in_place` runs on every path. It throws unless every diagonal `is_normal`:
  with and without pivot perturbation (perturbation only changes the relative threshold to 0), and also after the
  early `break` for a singular block, which leaves zero diagonals.
- `is_normal` of a complex value requires each non-zero part to be normal. So max(|Re d|, |Im d|) ≥ DBL_MIN, and
  `divide(1, d)` is finite.
- So cases 1 and 3 are covered: the reciprocal cannot overflow, and the product overflows only where the real
  quotient is within rounding of DBL_MAX.

**Case 2, Copilot's complex case, is not excluded.** d = 1e-154 + 5e-155i is normal. It fails safe, though: through
`SparseLUSolver::prefactorize`, the inf in L_k,p reaches the diagonal block A_k,k. The pattern is structurally
symmetric, so U_p,k exists, and inf times anything is not finite. The factorization of that block then throws
`SparseMatrixError`. I tried a 2-bus complex 2×2-block matrix with tiny A00 and A10 = 8.5e153 + 2.55e154i:
- Q and A throw `SparseMatrixError`.
- P also throws if A01 has the same magnitude.
- P only succeeds if A01 is tiny (1e-200). Then L10 has modulus 2.4e308, and a later solve with it is likely to
  overflow anyway.

<!--
SPDX-FileCopyrightText: Contributors to the Power Grid Model project <powergridmodel@lfenergy.org>

SPDX-License-Identifier: MPL-2.0
-->

# `[[likely]]` in power-grid-model: GCC / clang codegen investigation

Compilers: GCC 16.2.0 and clang 23.1.7 (Homebrew bottles), x86-64 baseline (what the build uses: no `-march`) and
x86-64-v3, at `-O2` and `-O3`. Probe code: [`snippets.cpp`](snippets.cpp), driver: [`compare.sh`](compare.sh)
(`CXX_GCC=g++-16 CXX_CLANG=clang++ ./compare.sh out/`). No timing, codegen only.

## TL;DR

* GCC's `[[likely]]` is **not** `__builtin_expect`. It is the "hot label" predictor at a **fixed 90 %**;
  `--param builtin-expect-probability` does not touch it. Clang lowers it to `llvm.expect` = 2000:1 (99.95 %).
* At both PGM sites GCC has **no** static estimate of its own (both are `fp <= max` compares: "no prediction", 50 %).
  So the attribute does not override a better guess there: it replaces a coin flip.
* **Array `operator/` (`all_finite`) `[[likely]]`: keep.** It clearly helps on both compilers: the fast path has no
  callee-saved register spills, and clang keeps the fallback out of line.
* **Scalar `divide` `[[likely]]`: keep, but change the `&&` to one non-short-circuit test** (as in `all_finite`).
  With `&&`, GCC applies the 90 % only to the *last* of the two branches (fast path estimated at 45 %), and clang
  merges and re-splits the two tests into a `setb`/`test` sequence that adds instructions to the fast path. With one
  test, both compilers produce the ideal layout. Proposed change: separate commit on this branch.
* No variant changes vectorisation. Nothing is moved to `.text.unlikely` unless `[[gnu::cold]]` is used, and
  that is not needed.

## 1. Compiler semantics (from the GCC 17 trunk / LLVM 23 sources, checked against GCC 16.2 dumps)

### GCC

* `cp/cp-gimplify.cc` `process_stmt_hotness_attribute`: `[[likely]]` → `PREDICT_EXPR(PRED_HOT_LABEL, TAKEN)`,
  `[[unlikely]]` → `PRED_COLD_LABEL`. The prediction sits on the edge into the block that holds the attribute.
* `predict.def`: `PRED_HOT_LABEL` / `PRED_COLD_LABEL` = `HITRATE (90)`, `PRED_FLAG_FIRST_MATCH`. They come right
  after `__builtin_expect_with_probability`, CAS and `__builtin_expect`. In first-match combination, the
  lowest-numbered matching predictor wins outright (no Dempster–Shafer blending). So `[[likely]]` beats every later
  heuristic, including some that are *stronger*: noreturn call (99 %), cold function call (99 %), loop exit (89 %),
  opcode heuristics, …
* `--param builtin-expect-probability` (default 90, `params.opt`) is read only for `PRED_BUILTIN_EXPECT`
  (`predict.cc` `expr_expected_value_1`, `tree_predict_by_opcode`). Verified on GCC 16.2: with `=99`,
  `__builtin_expect` → 99 %, `[[likely]]` → still 90 %.
* History, from mailing-list threads (gcc.gnu.org and its Bugzilla are blocked from this container, so I could not
  read the PRs): `__builtin_expect` used to be ~99.96 % and was lowered to a 90 % param after a 2013 Google proposal
  ([gcc-patches 2013-09](https://gcc.gnu.org/ml/gcc-patches/2013-09/msg02047.html),
  [2013-10](https://gcc.gnu.org/legacy-ml/gcc-patches/2013-10/msg00194.html)). When P0479 `[[likely]]` landed in
  GCC 9, Martin Liška's follow-up made hot/cold labels 90 % first-match, "aligned with `__builtin_expect`"
  ([gcc-patches 2018-11](https://gcc.gnu.org/ml/gcc-patches/2018-11/msg02541.html)). Before that they were 85 % and
  not first-match.
* **"Is it fixed?"** I could not identify the specific Bugzilla report you remember, so I cannot say whether it is
  closed. The behaviour it would describe is **unchanged in GCC 16.2 / trunk**: `[[likely]]` is a hard 90 % that wins
  over all later predictors. It only matters where GCC would otherwise know better (noreturn/cold calls, loop exits),
  and it ignores profile feedback anyway. Neither PGM site is such a case (see below).
* With profile feedback (`-fprofile-use`), executed branches use measured counts and all of the above is moot.

### clang / LLVM

* `CodeGenFunction::emitCondLikelihoodViaExpectIntrinsic`: at `-O1+`, `[[likely]]` on an `if` wraps the condition in
  `llvm.expect(cond, true)`. `LowerExpectIntrinsic` turns that into branch weights
  `likely-branch-weight` : `unlikely-branch-weight` = **2000 : 1** (`ScalarOptions.td`, LLVM 23;
  `-mllvm -likely-branch-weight=N` still works). For `a && b`, both sub-branches get the hint.
* With these weights, SimplifyCFG treats the branch as "predictable" (above TTI's 99 % threshold) and speculates and
  merges conditions. That is the root of the clang artefact at the scalar site.

## 2. Sites

| branch | file:line | site |
|---|---|---|
| `pgm/feature/custom-3ph-tensor-final` | `common/fixed_array.hpp:61` | `divide(DoubleComplex, DoubleComplex)`: `if (abs(re) <= max && abs(im) <= max) [[likely]]` |
| `pgm/feature/custom-3ph-tensor-final` | `common/fixed_array.hpp:432` | array `operator/` (complex): `if (all_finite(result)) [[likely]]` |
| `pgm/experiment/no-eigen` | `common/fixed_array.hpp:59` | `divide(DoubleComplex, DoubleComplex)`: same `&&` test (array `operator/` there is a plain per-coefficient `divide`) |

There are no other `[[likely]]`, `[[unlikely]]`, `__builtin_expect` or `[[gnu::cold]]` uses in PGM's C++
(including sparse/dense LU and the math solvers) on either branch, or on `main`.

## 3. Codegen results

`h0` = no attribute, `h1` = `[[likely]]`, `single` = one `finite &=` test. GCC estimates are from
`-fdump-tree-profile_estimate`.

| probe | GCC 16 | clang 23 |
|---|---|---|
| **K1** scalar `divide` (`&&`), function boundary | Estimate h0: 50 % × 50 % → fast path **25 %**; h1: 50 % × 90 % → **45 %** (hint only on the 2nd test). Asm: same layout (fast path falls through to `ret`, `__divdc3` at the end); only register choice differs. **Neutral.** | h0: two `jb __divdc3` tail calls, clean. h1: both compares, then `setb al` / `jb` to an out-of-line `mov al,1; jmp` / `test al,al` / `jne`. **+2 to +4 instructions on the fast path: slightly hurts.** |
| **K2** scalar `divide` (`&&`) in a loop | h0: `__divdc3` call inside the loop body, **2 taken branches** per fast iteration (jump over the call + back-edge). h1: loop rotated, call out of the fall-through path, **1 taken**. **Helps a little.** | h0: already ideal (fallback block above the loop header, 1 taken branch). h1: same layout + `setb`/`test` in every iteration (+9 instructions in the function). **Slightly hurts.** |
| **K5/K6** scalar `divide`, single `&=` test | Estimate h1: **90 %** for the whole test. Loop h1: two not-taken `jb` + back-edge; the call sits after the loop. **Best layout.** h0 (no hint), `-O2`: still 1 taken branch per iteration, but the `__divdc3` call stays inside the loop body. | h1: two not-taken `jb` (x86-64 baseline: one merged `jne`) + back-edge, fallback out of line, **no `setb`/`test`**. **Best layout**, on par with or better than h0. |
| **K3** array `operator/` (`all_finite`, a single `bool`) | Estimate 50 % → 90 %. `-O2`: h0 saves/restores **rbp, r12, r13 on the fast path** (6 extra movs); h1 has no callee-saved spills on the fast path and spills only around `__divdc3` in the fallback. `-O3`: ≈ neutral (1 push fewer). **Helps.** | h0: 3× push/pop on the fast path, 3 inlined `__divdc3` calls, `jmp` to the epilogue. h1: no push on the fast path, ends in `ret`, fallback as one out-of-line call. 129 → 103 instructions (baseline), 93 → 71 (v3). **Clearly helps.** |
| **K4** array `operator/` in a loop | The callee is not inlined into the loop (fallback too big) in any variant: identical code. | Same. |

Other observations:

* **Vectorisation / if-conversion:** unchanged by the hint everywhere. No scalar-divide loop vectorises (the
  `__divdc3` call blocks it). SLP of the 2-wide complex arithmetic is the same in h0 and h1.
* **`.text.unlikely`:** neither `[[likely]]` nor the absence of hints moves anything out of line into a cold section
  (90 % / 2000:1 is not "never executed"). Only the reference variant `HINT=2` (`[[gnu::cold]] [[gnu::noinline]]`
  fallback) does. It gives the smallest fast path, but it is compiler-specific and not needed: `[[likely]]` with a
  single test gets the same fast-path layout.
* Side note, not caused by the hint: GCC `-O3` x86-64 makes the array `operator/` 2× larger than `-O2`, with a
  216-byte frame and store/reload through the stack (SLP packing of `divide_unchecked`/`all_finite`). Worth a look
  if `operator/` shows up in your profiles.
* MSVC was not tested here (no MSVC in this container). MSVC ignores `[[likely]]` for codegen, so these
  recommendations are neutral for it.

## 4. Recommendation per site

| site | recommendation | why |
|---|---|---|
| `fixed_array.hpp` scalar `divide` (`&&`) — feature branch | **Keep `[[likely]]`, replace `&&` with one non-short-circuit test** (`bool finite = …; finite &= …;`, as in `all_finite`) | GCC: hint covers the whole test (45 % → 90 %), loop layout becomes ideal. Clang: removes the `setb`/`test` artefact the hint caused with `&&`. Removing the hint instead would be neutral for clang but loses GCC's loop layout. |
| `fixed_array.hpp` array `operator/` (`all_finite`) — feature branch | **Keep as is** | Clear win on both compilers (no fast-path spills, out-of-line fallback). |
| `fixed_array.hpp` scalar `divide` (`&&`) — no-eigen branch | **Same change as the feature branch** | Same codegen (probes K1b/K2b). There it matters more, because array `operator/` on that branch calls `divide` per coefficient. |
| `[[gnu::cold]]` / `noinline` fallback helper | **Do not add** | Compiler-specific. `[[likely]]` + a single test already gives the same fast-path shape. |

The proposed change for the feature branch is the separate commit "Single-test finite check in complex divide" on
this branch. `test_three_phase_tensor` passes with GCC 16.2 and clang 23.1 (233/233 assertions), and clang-tidy with
the repo's `.clang-tidy` reports nothing on the changed lines. Please port it to the PR / no-eigen branches yourself
(signed commits); timing is for your benchmark harness.

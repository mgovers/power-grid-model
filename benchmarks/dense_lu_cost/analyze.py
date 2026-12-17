#!/usr/bin/env python3
# SPDX-FileCopyrightText: Contributors to the Power Grid Model project <powergridmodel@lfenergy.org>
#
# SPDX-License-Identifier: MPL-2.0
"""Summarise results.txt (run.sh): per case, op, compiler and variant the median over rounds of the per-process
medians, the spread (interquartile range over rounds, % of the median) and the change against the base variant,
also as the median of the per-round ratios (the variants of one round ran back to back)."""
import collections, statistics, sys

path, base = sys.argv[1], sys.argv[2]
data = collections.defaultdict(dict)  # (case, op, cc, variant) -> {round: ns}
for line in open(path):
    rnd, cc, var, case, op, ns = line.split()
    data[(case, op, cc, var)][int(rnd)] = float(ns)
variants = sorted({k[3] for k in data})
cases = list(dict.fromkeys(k[0] for k in data))

def iqr_pct(values):
    q = statistics.quantiles(values, n=4)
    return 100 * (q[2] - q[0]) / statistics.median(values)



def compact(op, variants):
    """One table per op: base ns and the median per-round change of each variant, gcc and clang side by side."""
    others = [v for v in variants if v != base]
    head = "| block | " + " | ".join(f"{cc} {base} ns | " + " | ".join(f"{cc} {v}" for v in others)
                                     for cc in ('gcc', 'clang')) + " |"
    print(head)
    print("|" + "---|" * (head.count("|") - 1))
    for case in cases:
        cells = []
        for cc in ('gcc', 'clang'):
            row = data[(case, op, cc, base)]
            cells.append(f"{statistics.median(row.values()):.1f}")
            for v in others:
                other = data[(case, op, cc, v)]
                ratios = [other[r] / row[r] - 1 for r in row if r in other]
                cells.append(f"{100 * statistics.median(ratios):+.1f}%")
        print(f"| {case} | " + " | ".join(cells) + " |")


if len(sys.argv) > 3:  # analyze.py <results> <base> <op> <variant>...: compact table only
    compact(sys.argv[3], [base] + sys.argv[4:])
    sys.exit()

for op in ('sparse', 'full', 'right_upper'):
    print(f"\n### {op}: ns per operation (median over rounds, IQR %), change vs {base} (median of per-round ratios)\n")
    head = "| case | compiler | " + " | ".join(variants) + " | " + " | ".join(f"{v} vs {base}" for v in variants if v != base) + " |"
    print(head)
    print("|" + "---|" * (head.count("|") - 1))
    for case in cases:
        for cc in ('gcc', 'clang'):
            row = data.get((case, op, cc, base))
            if not row:
                continue
            cells = []
            for v in variants:
                vals = list(data[(case, op, cc, v)].values())
                cells.append(f"{statistics.median(vals):.1f} (±{iqr_pct(vals) / 2:.1f}%)")
            for v in variants:
                if v == base:
                    continue
                other = data[(case, op, cc, v)]
                ratios = [other[r] / row[r] - 1 for r in row if r in other]
                q = statistics.quantiles(ratios, n=4)
                cells.append(f"{100 * statistics.median(ratios):+.1f}% [{100 * q[0]:+.1f}, {100 * q[2]:+.1f}]")
            print(f"| {case} | {cc} | " + " | ".join(cells) + " |")

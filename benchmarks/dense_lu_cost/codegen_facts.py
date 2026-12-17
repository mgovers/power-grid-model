#!/usr/bin/env python3
# SPDX-FileCopyrightText: Contributors to the Power Grid Model project <powergridmodel@lfenergy.org>
#
# SPDX-License-Identifier: MPL-2.0
"""Per right-upper function in .s files (build.sh): instructions, stack accesses (spills, or a column kept in memory),
calls (complex: std::complex division in a fallback), and whether code follows the first ret (out-of-line cold code)."""
import re, sys

for path in sys.argv[1:]:
    name, body = None, []
    for line in open(path):
        m = re.match(r'^_ZN\S*right_upper_(\w+?)E\S*:', line)
        if m:
            name, body = m.group(1), []
            continue
        if name and (re.match(r'^\s*\.size\s', line) or line.startswith('.Lfunc_end')):
            ins = [l.split('#')[0].strip() for l in body if l.startswith('\t') and not l.strip().startswith('.')]
            ins = [i for i in ins if i]
            stack = sum(1 for i in ins if '(%rsp)' in i and not i.startswith(('push', 'pop')))
            calls = sum(1 for i in ins if i.startswith('call'))
            rets = [n for n, i in enumerate(ins) if i.startswith('ret')]
            after_ret = len(ins) - 1 - rets[0] if rets else 0
            print(f"{path.split('/')[-1][8:-2]:10} {name:9} ins={len(ins):4} stack={stack:3} calls={calls} after_first_ret={after_ret}")
            name = None
            continue
        if name:
            body.append(line.rstrip())

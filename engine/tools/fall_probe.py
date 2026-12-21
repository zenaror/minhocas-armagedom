#!/usr/bin/env python3
# Measures free-fall acceleration of units from a lab state trace (state.jsonl
# with a "tree" per sampled tick; unit nodes are 16-long with type 18 and 16.16
# fixed-point x/y at indexes 7/8). Prints only derived numbers.
# usage: fall_probe.py STATE.jsonl FIRST_TICK LAST_TICK SAMPLE_STEP
import collections, json, sys
path, first, last, step = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), int(sys.argv[4])
rows = {}
for line in open(path):
    d = json.loads(line)
    if d.get("tree"): rows[d["tick"]] = d
series = collections.defaultdict(list)
for t in sorted(rows):
    if first <= t <= last:
        for n in rows[t]["tree"]:
            if len(n) == 16 and n[2] == 18: series[(n[11], n[12])].append((t, n[8] / 65536))
values = []
for pts in series.values():
    for a, b, c in zip(pts, pts[1:], pts[2:]):
        if c[0] - b[0] == step == b[0] - a[0] and c[1] - a[1] > 5:
            values.append(c[1] - 2 * b[1] + a[1])
steady = [v for v in values if v > 0.5]
common = collections.Counter(round(v, 2) for v in steady).most_common(3)
print("samples", len(values), "steady", len(steady), "most common second differences", common)
if common:
    d2 = common[0][0]
    print("acceleration px/tick^2 =", round(d2 / step / step, 4))

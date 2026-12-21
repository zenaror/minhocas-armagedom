#!/usr/bin/env python3
# Summarizes shot trajectories from a lab trace that carries per-tick "shots"
# (raw dwords of the shot task; 16.16 x/y at dword index 33/34). Prints derived
# numbers only: launch speed/angle, constant second differences (gravity and
# the horizontal acceleration of that shot), apex and flight length.
# usage: shot_probe.py STATE.jsonl [MIN_SAMPLES]
import json, math, sys
def s32(v): return v - (1 << 32) if v >= 1 << 31 else v
series = {}
for line in open(sys.argv[1]):
    d = json.loads(line)
    for addr, v in (d.get("shots") or {}).items():
        series.setdefault(addr, []).append((d["tick"], s32(v[33]) / 65536, s32(v[34]) / 65536))
minimum = int(sys.argv[2]) if len(sys.argv) > 2 else 20
for addr, s in series.items():
    # Keep only the flight: the object may linger, frozen, after the blast.
    end = len(s)
    for i in range(1, len(s)):
        if s[i][1:] == s[i-1][1:] and (i + 1 == len(s) or s[i+1][1:] == s[i][1:]):
            end = i
            break
    s = s[:end]
    if len(s) < minimum: continue
    (t0, x0, y0), (t1, x1, y1) = s[0], s[1]
    print(f"  end point ({s[-1][1]:.1f}, {s[-1][2]:.1f}), start ({x0:.1f}, {y0:.1f}), range dx {s[-1][1]-x0:.1f}")
    vx, vy = (x1 - x0) / (t1 - t0), (y1 - y0) / (t1 - t0)
    d2x = [s[i+1][1] - 2*s[i][1] + s[i-1][1] for i in range(1, len(s) - 1)]
    d2y = [s[i+1][2] - 2*s[i][2] + s[i-1][2] for i in range(1, len(s) - 1)]
    mode = lambda xs: max(set(round(v, 3) for v in xs), key=[round(v, 3) for v in xs].count)
    print(f"shot ticks {s[0][0]}..{s[-1][0]} ({len(s)} samples)")
    print(f"  launch speed {math.hypot(vx, vy):.2f} px/tick = {math.hypot(vx, vy)*50:.0f} px/s at 50 Hz, angle {math.degrees(math.atan2(-vy, vx)):.1f} deg")
    print(f"  second difference y {mode(d2y)} px/tick^2, x {mode(d2x)} px/tick^2")
    print(f"  apex y {min(p[2] for p in s):.1f}, start y {y0:.1f}, flight {s[-1][0]-s[0][0]} ticks")

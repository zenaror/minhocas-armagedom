#!/usr/bin/env python3
"""Generate the C++ arsenal table from data/arsenal.json (base -> family -> weapon).
Usage: gen_arsenal.py data/arsenal.json out.inc"""
import json, sys

FIELDS = ["speed", "radius", "damage", "fuse", "count", "spread", "child", "walks", "flies", "impact", "split_on_impact"]
KINDS = {"ballistic", "fused", "steered", "gun", "melee", "strike", "terrain", "move", "global", "turn", "toggle"}

def cpp_str(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'

def cpp_value(field, value):
    if field in ("walks", "flies", "impact", "split_on_impact"):
        if not isinstance(value, bool):
            raise SystemExit(f"{field} must be boolean")
        return "true" if value else "false"
    if field == "child":
        return "none_child" if value is None else f"Weapon::{value}"
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise SystemExit(f"{field} must be a number")
    return repr(value) if isinstance(value, float) and value != int(value) else str(int(value))

def main(src, dst):
    data = json.load(open(src, encoding="utf-8"))
    base = data["base"]
    if set(base) != set(FIELDS):
        raise SystemExit("base must define exactly: " + ", ".join(FIELDS))
    lines = ["// Generated from data/arsenal.json by tools/gen_arsenal.py. Do not edit.",
             "const WeaponDef arsenal_table[] = {"]
    for weapon in data["weapons"]:
        family = weapon["family"]
        if family not in KINDS or family not in data["families"]:
            raise SystemExit(f"unknown family: {family}")
        merged = dict(base)
        merged.update(data["families"][family])
        merged.update({k: v for k, v in weapon.items() if k in FIELDS})
        unknown = set(weapon) - set(FIELDS) - {"name", "note", "family"}
        if unknown:
            raise SystemExit(f"{weapon['name']}: unknown fields {sorted(unknown)}")
        values = ", ".join(cpp_value(f, merged[f]) for f in FIELDS)
        lines.append(f"    {{{cpp_str(weapon['name'])}, {cpp_str(weapon['note'])}, Behaviour::{family}, {values}}},")
    lines.append("};")
    open(dst, "w", encoding="utf-8").write("\n".join(lines) + "\n")

if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])

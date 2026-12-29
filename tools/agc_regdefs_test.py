# SPDX-License-Identifier: MIT
"""Controls of tools/agc_regdefs.py (research/clean-room/agc-defaults.md section 10).

  python3 -I tools/agc_regdefs_test.py                    each defect put into a copy of the data must be refused
  python3 -I tools/agc_regdefs_test.py --mutant NAME OUT  write a defective agc_regdefs.c, for system/test_agc.c
"""
import copy
import importlib.util
import sys
from pathlib import Path

spec = importlib.util.spec_from_file_location("agc_regdefs", Path(__file__).resolve().parent / "agc_regdefs.py")
gen = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gen)

DEPTH_TARGET = 0x67096014
CB_CONTROL = 0xE24F806D


def named(rows, name):
    return [r for r in rows if r["type_name"] == name]


def value(rows):
    named(rows, "CxCbControl")[0]["value"] ^= 0x10


def dual_blend(rows):
    named(rows, "CxDualSourceBlendControl")[0]["value"] ^= 1


def control_points(rows):
    for r in named(rows, "UcFsrControlPoints"):
        r["offset"] = 0x44 + r["pair"]


def htile_last(rows):
    group = [r for r in rows if r["key"] == DEPTH_TARGET and "v11p" in r["tables"]]
    for r in group:
        if r["offset"] == 0x2AF:
            r["pair"] = len(group) - 1
        elif r["pair"] > 13:
            r["pair"] -= 1


def v10_apart(rows):
    """Version 10's DB_COUNT_CONTROL (offset 1) made unlike version 11's: in the real data the two flat
    states are equal, so only such data shows which one a version takes."""
    r = next(r for r in rows if r["bank"] == 0 and r["offset"] == 1 and "v10p" in r["tables"])
    r["tables"] = [t for t in r["tables"] if t != "v10p"]
    rows.append({**r, "tables": ["v10p"], "value": 0x5A5A5A5A})


def v7_value(rows):
    """Version 7's CB_COLOR_CONTROL alone changed: the other versions' tables stay right."""
    r = named(rows, "CxCbControl")[0]
    r["tables"].remove("v7p")
    rows.append({**r, "tables": ["v7p"], "value": r["value"] ^ 0x10})


def v7_pair(rows):
    named(rows, "CxRenderTarget")[1]["tables"].remove("v7p")


def name(rows):
    named(rows, "CxCbControl")[0]["type_name"] = "CxCbContral"


def pair_gap(rows):
    named(rows, "CxBlendControl")[1]["pair"] = 99


def slots(rows):
    r = named(rows, "UcNop")[0]
    rows += [{**r, "type_name": "-", "key": k} for k in range(1, 258)]


def ctx_twice(rows):
    rows.append({**named(rows, "CxCbControl")[0], "tables": ["v10p"], "initial_ctx": "yes", "key": 1, "type_name": "-"})


def write_mutant(which, out):
    rows = gen.load(gen.TSV)
    text = None
    if which == "slots":        # two groups of bank 0 change places: another order than by key
        text = gen.tables_c(rows)
        head, tail = text.split("const struct agc_def_group agc_defaults_v11_primary[] = {\n")
        lines = tail.split("\n")
        a, b = (line.split(", ", 2) for line in lines[3:5])
        lines[3], lines[4] = f"{b[0]}, {a[1]}, {b[2]}", f"{a[0]}, {b[1]}, {a[2]}"
        text = head + "const struct agc_def_group agc_defaults_v11_primary[] = {\n" + "\n".join(lines)
    else:
        {"value": value, "dual-blend": dual_blend, "control-points": control_points, "htile-last": htile_last,
         "v10-apart": v10_apart, "v7-value": v7_value}[which](rows)
        text = gen.tables_c(rows)
    if text == gen.tables_c(gen.load(gen.TSV)):
        sys.exit(f"[bad] the mutation {which} changed nothing")
    Path(out).write_text(text, encoding="utf-8", newline="\n")


def main():
    if sys.argv[1:2] == ["--mutant"]:
        return write_mutant(*sys.argv[2:])
    bad = 0
    if gen.type_key("CxCbControl") != CB_CONTROL or gen.type_key("ShNop") != 0x50685F29:
        print("[bad] type_key: the two known keys")
        bad += 1
    good = gen.load(gen.TSV)
    gen.check(good)
    for defect, says in ((name, "key: CxCbContral"), (pair_gap, "the pairs of"), (dual_blend, "two values for offset 0x1e0"),
                         (slots, "more than 256 groups"), (ctx_twice, "a register twice"),
                         (v7_pair, "v7p: the pairs of 0x38e92c91")):
        rows = copy.deepcopy(good)
        defect(rows)
        try:
            gen.check(rows)
            print(f"[bad] control {defect.__name__}: the check did not see it")
            bad += 1
        except gen.BadData as e:
            ok = says in str(e)
            bad += not ok
            print(f"[regdefs] control {defect.__name__}: refused ({e})" if ok else f"[bad] control {defect.__name__}: {e}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project Ariel - build report.md and summary.json from a run directory.

Usage: ariel-report.py <run_dir>

report.md is meant to be pasted whole into a conversation: summary,
automatic diagnosis, extracted facts, environment and, per test, filtered
output and kernel log. The full files stay in tests/.
"""
import json
import re
import sys
from pathlib import Path

LOG_TAIL = 150
DMESG_MAX = 120

# (regex, severity, message). Applied to program output and to dmesg.
RULES = [
    (r"ring gfx\S* timeout", "ERROR",
     "GPU hang on the GFX ring: the CP did not finish the IB. Rerun with --dump-ib "
     "and check the PM4 headers; also look for a VM fault right before it."),
    (r"GPU reset (begin|succeeded|failed)", "ERROR",
     "The kernel reset the GPU. Old contexts stay invalid (-ECANCELED) until reopened."),
    (r"page fault|VM_L2_PROTECTION_FAULT|gfxhub.*fault", "ERROR",
     "VM fault: the GPU accessed an unmapped address. Compare the fault address "
     "with the VA= values in the output (see 'Fault addresses' below)."),
    (r"[Ii]llegal register access|priv_reg|[Ii]llegal opcode|illegal instruction", "ERROR",
     "The CP rejected a privileged register or an invalid opcode in the IB."),
    (r"another process is DRM master|SetCrtc: (Permission|Operation not permitted)", "ERROR",
     "No DRM master: the graphical session was still active. The runner should have "
     "stopped it; check which compositor is running (gamescope/kwin)."),
    (r"\[error\] drmModeAddFB2", "ERROR",
     "The display rejected the framebuffer (pitch, format or modifier). Enable drm.debug=0x1e and rerun."),
    (r"readback: \d+ of \d+ dwords wrong", "ERROR",
     "The GPU ran but the contents are wrong. The DMA_DATA packet number is in the output; "
     "if errors start at a multiple of 1 MiB, suspect BYTE_COUNT."),
    (r"scanout check \([^)]*\): crtc \d+ shows fb \d+, expected", "ERROR",
     "KMS reports another framebuffer on the CRTC: something (fbcon, a compositor, the "
     "session restore) replaced ours. The screen did not show our image even if the GPU wrote it."),
    (r"fence did not signal", "ERROR",
     "The fence did not signal within 2 s: hang or an IB that never finishes."),
    (r"amdgpu_cs_submit: -22", "ERROR",
     "Submit rejected (-EINVAL): malformed IB, alignment, or a BO missing from the list."),
    (r"amdgpu_cs_submit: -125", "ERROR",
     "Submit returned -ECANCELED: context lost in an earlier reset."),
    (r"no amdgpu node found", "ERROR",
     "No accessible amdgpu /dev/dri node: check 'ls -l /dev/dri', the 'render' group, "
     "or run with sudo; inside the container, use GPU=1."),
    (r"GFX ring unavailable", "ERROR",
     "The kernel did not expose the GFX ring: missing firmware or amdgpu init failure (see the boot dmesg)."),
    (r"WARNING: expected NV", "WARN",
     "The reported family is not NV/GFX10. Make sure the opened node is the BC-250."),
    (r"AddFB2 with MOD_LINEAR failed", "WARN",
     "The display did not accept modifiers; fell back to AddFB2 without a modifier."),
    (r"n/a\(-?\d+\)", "INFO",
     "A sensor (sclk/temp) is not supported through this path; use hwmon/sysfs."),
]

FACT_RE = re.compile(r"^\s*\[(gpu|gfx|kms|mem|pm4|time|tele[^\]]*|dev|ok)\]\s*(.*)$")
FAULT_ADDR_RE = re.compile(r"address\s+0x([0-9a-fA-F]+)")
KERN_HL = re.compile(r"amdgpu|drm|gpu|ring|fault|reset", re.I)


def read(p: Path, default=""):
    try:
        return p.read_text(errors="replace")
    except OSError:
        return default


def parse_env(p: Path):
    d = {}
    for line in read(p).splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            d[k.strip()] = v.strip()
    return d


def parse_results(p: Path):
    rows = []
    for line in read(p).splitlines():
        f = line.split("\t")
        f += [""] * (8 - len(f))
        rows.append(dict(name=f[0], mode=f[1], status=f[2], rc=f[3], dur=f[4],
                         question=f[5], answer=f[6], cmd=f[7]))
    return rows


def parse_exitcodes(p: Path):
    m = {}
    for line in read(p).splitlines():
        mm = re.match(r"\s*(\d+)\s*=\s*(.*)", line)
        if mm:
            m[mm.group(1)] = mm.group(2).strip()
    return m


def fence(text: str, lang=""):
    text = text.rstrip("\n")
    return f"```{lang}\n{text if text else '(empty)'}\n```\n"


def tail(text: str, n: int):
    lines = text.splitlines()
    if len(lines) <= n:
        return text, False
    return "\n".join(lines[-n:]), True


def main():
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    run = Path(sys.argv[1])
    tests = run / "tests"
    meta = parse_env(run / "meta.env")
    results = parse_results(run / "results.tsv")
    exitcodes = parse_exitcodes(run / "exitcodes.txt")

    # ---- diagnosis and fact scan ----
    diags = []          # (severity, test, message, evidence)
    facts = []          # (test, tag, text)
    fault_addrs = []
    vas = []
    for r in results:
        out = read(tests / f"{r['name']}.log")
        kern = read(tests / f"{r['name']}.dmesg")
        for src_name, text in (("output", out), ("dmesg", kern)):
            for rx, sev, msg in RULES:
                m = re.search(rx, text)
                if m:
                    line = next((ln for ln in text.splitlines() if re.search(rx, ln)), m.group(0))
                    diags.append((sev, r["name"], msg, f"{src_name}: {line.strip()[:200]}"))
        for ln in out.splitlines():
            fm = FACT_RE.match(ln)
            if fm:
                facts.append((r["name"], fm.group(1), fm.group(2).strip()))
            for vm in re.finditer(r"VA=0x([0-9a-fA-F]+)", ln):
                vas.append((r["name"], ln.strip(), int(vm.group(1), 16)))
        for fm in FAULT_ADDR_RE.finditer(kern):
            fault_addrs.append((r["name"], int(fm.group(1), 16)))
    # postmortem: the previous boot's dmesg already comes in through the 'prev-boot' row
    prev = read(tests / "prev-boot.dmesg")

    # dedup
    seen = set()
    diags_u = []
    for d in diags:
        k = (d[0], d[1], d[2])
        if k not in seen:
            seen.add(k)
            diags_u.append(d)
    sev_order = {"ERROR": 0, "WARN": 1, "INFO": 2}
    diags_u.sort(key=lambda d: sev_order.get(d[0], 9))

    counts = {}
    for r in results:
        counts[r["status"]] = counts.get(r["status"], 0) + 1
    ok_states = ("PASS", "INFO", "SKIP", "UNVERIFIED")
    overall = "PASS" if results and all(r["status"] in ok_states for r in results) \
        and counts.get("PASS", 0) + counts.get("INFO", 0) + counts.get("UNVERIFIED", 0) > 0 else "FAIL"
    if any(r["status"] in ("SKIP", "UNVERIFIED") for r in results) and overall == "PASS":
        overall = "PARTIAL"
    if results and all(r["status"] == "INFO" for r in results):
        overall = "INFO"   # a collection (postmortem), not a test

    # ---- report.md ----
    o = []
    o.append(f"# Ariel: report `{meta.get('run_id', run.name)}`\n")
    o.append("| Item | Value |\n|---|---|")
    o.append(f"| Result | **{overall}** ({', '.join(f'{k}={v}' for k, v in sorted(counts.items()))}) |")
    o.append(f"| Phase | {meta.get('phase', '?')} |")
    o.append(f"| Deployed commit | `{meta.get('commit', '?')}` |")
    o.append(f"| Start / end | {meta.get('start', '?')} / {meta.get('end', '?')} |")
    o.append(f"| GPU clock | {('locked at ' + meta['clock_lock_mhz'] + ' MHz (ariel-clock.sh, restored at the end)') if meta.get('clock_lock_mhz') else 'not locked (the governor on auto)'} |")
    o.append(f"| Duration | {meta.get('duration_s', '?')} s |\n")

    o.append("## Results per test\n")
    o.append("| # | Test | Mode | Status | Exit | Meaning | Duration | Visual |")
    o.append("|---|---|---|---|---|---|---|---|")
    for i, r in enumerate(results, 1):
        vis = {"y": "yes", "n": "**no**", "u": "unsure"}.get(
            r["answer"], "—" if not r["question"] else "not asked")
        o.append(f"| {i} | `{r['name']}` | {r['mode']} | **{r['status']}** | {r['rc']} | "
                 f"{exitcodes.get(r['rc'], '')} | {r['dur']} s | {vis} |")
    o.append("")

    o.append("## Automatic diagnosis\n")
    if diags_u:
        for sev, t, msg, ev in diags_u:
            o.append(f"- **{sev}** [{t}] {msg}\n  - evidence: `{ev}`")
    else:
        o.append("- No known error pattern in the output or in dmesg.")
    if fault_addrs:
        o.append("\n**Fault addresses vs. program VAs**\n")
        for t, a in fault_addrs:
            near = min(vas, key=lambda v: abs(v[2] - a), default=None)
            hint = f" (closest: `{near[1]}`, distance 0x{abs(near[2]-a):x})" if near else ""
            o.append(f"- [{t}] fault at 0x{a:x}{hint}")
    o.append("")

    o.append("## Facts extracted from the output\n")
    if facts:
        o.append("| Test | Tag | Line |\n|---|---|---|")
        dedup = set()
        for t, tag, txt in facts:
            if (tag, txt) in dedup:
                continue
            dedup.add((tag, txt))
            cell = txt.replace("|", "\\|")
            o.append(f"| {t} | `{tag}` | {cell} |")
    else:
        o.append("(no lines tagged [gpu]/[gfx]/[kms]/... found)")
    o.append("")

    o.append("## Environment\n")
    o.append(read(run / "env.md", "(env.md missing)\n"))

    o.append("## Per-test details\n")
    for i, r in enumerate(results, 1):
        n = r["name"]
        o.append(f"### {i}. `{n}`: {r['status']}\n")
        o.append(f"- command: `{r['cmd']}`")
        o.append(f"- exit: {r['rc']} {('(' + exitcodes[r['rc']] + ')') if r['rc'] in exitcodes else ''}")
        o.append(f"- duration: {r['dur']} s")
        if r["question"]:
            o.append(f"- visual question: {r['question']} → **{r['answer'] or 'no answer'}**")
            seen_txt = read(tests / f"{n}.visual").strip()
            if seen_txt:
                o.append(f"- the operator saw: _{seen_txt}_")
        o.append("")
        if r["status"] == "SKIP":
            continue
        out, cut = tail(read(tests / f"{n}.log"), LOG_TAIL)
        o.append(f"**Output**{f' (last {LOG_TAIL} lines; full in tests/{n}.log)' if cut else ''}\n")
        o.append(fence(out))
        kern = read(tests / f"{n}.dmesg")
        kl = [ln for ln in kern.splitlines() if KERN_HL.search(ln) and "-- No entries --" not in ln]
        more = len(kl) > DMESG_MAX
        o.append(f"**Kernel during the test** (filtered amdgpu/drm/gpu: {len(kl)} line(s)"
                 f"{'; truncated' if more else ''}; full in tests/{n}.dmesg)\n")
        o.append(fence("\n".join(kl[:DMESG_MAX])))
        pre = read(tests / f"{n}.sensors.pre").strip()
        post = read(tests / f"{n}.sensors.post").strip()
        if pre or post:
            o.append("<details><summary>Sensors before/after</summary>\n")
            o.append(fence(f"--- before ---\n{pre}\n--- after ---\n{post}"))
            o.append("</details>\n")

    if prev:
        kl = [ln for ln in prev.splitlines() if KERN_HL.search(ln)]
        o.append("## Previous boot kernel log (postmortem)\n")
        o.append(f"Filtered amdgpu/drm/gpu, last {DMESG_MAX} of {len(kl)} line(s); full in tests/prev-boot.dmesg\n")
        o.append(fence("\n".join(kl[-DMESG_MAX:])))

    (run / "report.md").write_text("\n".join(o), encoding="utf-8")

    summary = {
        "run_id": meta.get("run_id", run.name),
        "phase": meta.get("phase"),
        "commit": meta.get("commit"),
        "overall": overall,
        "duration_s": meta.get("duration_s"),
        "tests": [{"name": r["name"], "mode": r["mode"], "status": r["status"],
                   "exit": r["rc"], "meaning": exitcodes.get(r["rc"], ""),
                   "duration_s": r["dur"], "visual": r["answer"]} for r in results],
        "diagnostics": [{"severity": s, "test": t, "message": m, "evidence": e}
                        for s, t, m, e in diags_u],
    }
    (run / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2),
                                      encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Rerun kept Gemmini programs on two annotated installs and compare their timing reports.

An install is a directory holding ``spike``, ``libgemmini.so``, ``libtiming_provider.so`` and
``model.json`` (what ``examples/gemmini/build.py`` writes). A job is any directory under the given
roots that holds one ``*.elf`` and its ``spike-timing-scope.json`` binding (Merlin's kept
``--keep`` run layout). Each job runs once per install; the reports are written under ``--out``
and never into the job directory.

Two reports agree when they are equal after dropping, at any depth, the fields that name the
build itself (model, domain, feature-engine and library digests). The summary counts jobs whose estimate is
identical, changed, newly present or newly absent, and exits non-zero when ``--require-identical``
is given and any job that had an estimate before does not have byte-identical timing after.

usage: compare_estimates.py --before DIR --after DIR --out DIR [--jobs N] ROOT...
"""

from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

SCOPE, REPORT = "spike-timing-scope.json", "spike-timing.json"
# Fields that identify the build rather than the timing it produced.
IDENTITY = {"model_sha256", "feature_engine_sha256", "loaded_library_sha256", "domain_sha256", "domain"}
FILES = ("spike", "libgemmini.so", "libtiming_provider.so", "model.json")


def jobs_under(roots: list[Path]) -> list[Path]:
    found = []
    for root in roots:
        for scope in sorted(root.rglob(SCOPE)):
            elfs = sorted(scope.parent.glob("*.elf"))
            if len(elfs) == 1:
                found.append(elfs[0])
    return found


def run(install: Path, elf: Path, report: Path, timeout: float) -> dict:
    model = json.loads((install / "model.json").read_text())
    binding = json.loads((elf.parent / SCOPE).read_text())
    report.parent.mkdir(parents=True, exist_ok=True)
    report.unlink(missing_ok=True)
    argv = [str(install / "spike"), f"--extlib={install / 'libgemmini.so'}",
            f"--extlib={install / 'libtiming_provider.so'}", "--extension=gemmini", "-p1",
            f"--isa={model['cpu']['isa']}", "-m0x80000000:0x400000000",
            f"--timing-model={install / 'model.json'}", f"--timing-report={report}",
            f"--timing-scope-binding={elf.parent / SCOPE}",
            f"--timing-input-sha256={binding['input_sha256']}", str(elf)]
    try:
        proc = subprocess.run(argv, capture_output=True, text=True, timeout=timeout, stdin=subprocess.DEVNULL)
        code, tail = proc.returncode, (proc.stdout + proc.stderr)[-400:]
    except subprocess.TimeoutExpired:
        code, tail = None, "timeout"
    data = json.loads(report.read_text()) if report.is_file() else None
    return {"exit": code, "tail": tail, "report": data}


def timing(report):
    """The report without the build's identity fields, at any depth."""
    if isinstance(report, dict):
        return {k: timing(v) for k, v in report.items() if k not in IDENTITY}
    if isinstance(report, list):
        return [timing(v) for v in report]
    return report


def digest(value) -> str:
    return hashlib.sha256(json.dumps(value, sort_keys=True).encode()).hexdigest()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--before", type=Path, required=True)
    ap.add_argument("--after", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--timeout", type=float, default=900)
    ap.add_argument("--require-identical", action="store_true")
    ap.add_argument("roots", type=Path, nargs="+")
    args = ap.parse_args()
    for install in (args.before, args.after):
        missing = [name for name in FILES if not (install / name).is_file()]
        if missing:
            ap.error(f"{install} lacks {', '.join(missing)}")
    elfs = jobs_under(args.roots)
    if not elfs:
        ap.error("no kept jobs (an .elf beside spike-timing-scope.json) under the given roots")

    def one(index_elf):
        index, elf = index_elf
        side = {}
        for name, install in (("before", args.before), ("after", args.after)):
            side[name] = run(install, elf, args.out / name / f"{index:04d}-{elf.stem}" / REPORT, args.timeout)
        before, after = timing(side["before"]["report"]), timing(side["after"]["report"])
        estimate = [(r or {}).get("estimated_cycles") if (r or {}).get("timing_complete") else None
                    for r in (before, after)]
        if estimate[0] is not None and estimate[1] is None:
            status = "lost"
        elif estimate[0] is None and estimate[1] is not None:
            status = "gained"
        elif estimate[0] is None:
            status = "untimed"
        elif before == after:
            status = "identical"
        else:
            status = "changed"
        return {"elf": str(elf), "status": status, "before": estimate[0], "after": estimate[1],
                "before_timing_sha256": digest(before), "after_timing_sha256": digest(after),
                "after_unresolved": (after or {}).get("unresolved", []) if estimate[1] is None else [],
                "exit": [side["before"]["exit"], side["after"]["exit"]]}

    with ThreadPoolExecutor(max(1, args.jobs)) as pool:
        rows = list(pool.map(one, enumerate(elfs)))
    summary = {}
    for row in rows:
        summary[row["status"]] = summary.get(row["status"], 0) + 1
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / "comparison.json").write_text(json.dumps({"summary": summary, "jobs": rows}, indent=1) + "\n")
    print(json.dumps({"jobs": len(rows), **summary}))
    for row in rows:
        if row["status"] in ("changed", "lost", "gained"):
            print(row["status"], row["before"], "->", row["after"], row["elf"])
    if args.require_identical and any(r["status"] in ("changed", "lost") for r in rows):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

# SPDX-License-Identifier: GPL-3.0-or-later
"""Validate a supplied static ARM import report. No files or hardware are opened."""

from pathlib import Path

def audit(report, expected):
    """Check individual strong imports, including version and owning library."""
    candidate = report["candidate"]
    if not (candidate["machine"] == "EM_ARM" and candidate["bits"] == 32
            and candidate["little_endian"] is True and candidate["flags"] & 0x400
            and "Tag_CPU_arch: v7" in report["arm_attributes"]):
        raise ValueError("expected little-endian ARMv7 hard-float")
    if report["passed"] is not True or any(report[k] != [] for k in (
            "missing_dependencies", "unresolved_strong_imports", "incompatible_architecture")):
        raise ValueError("saved static audit failed")

    libraries = {row["path"]: {row["soname"], Path(row["path"]).name}
                 for row in report["dependency_closure"]}
    if set(candidate["needed"]).difference(*libraries.values()):
        raise ValueError("incomplete library list")
    count = 0
    for row in report["import_resolution"]:
        symbol = row["import"]
        if symbol["weak"]:
            continue
        if not any(p["file"] in libraries
                   and (not symbol["provider"] or symbol["provider"] in libraries[p["file"]])
                   and (not symbol["version"] or p["version"] == symbol["version"])
                   for p in row["providers"]):
            raise ValueError(f"unresolved or mismatched import {symbol['name']}")
        count += 1
    if count != expected:
        raise ValueError(f"expected {expected} strong imports, found {count}. Review changes")

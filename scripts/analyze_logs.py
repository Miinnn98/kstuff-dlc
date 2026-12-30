#!/usr/bin/env python3
"""Diagnostic log analyzer for kstuff-dlc bug reports.

Parses one or more tester log files (/data/kstuff-dlc.log, /data/kstuff_p3.log,
and captured klog output) and prints a concise Markdown summary highlighting
firmware, Layer 1 FPKG/key-hook/license/P2 status, Layer 2 mounts, and errors.
"""

from __future__ import annotations

import argparse
import os
import re
import sys
from typing import Iterable

FW_RE = re.compile(r"(?:fw=0x|firmware\s+0x)([0-9a-fA-F]+)")
LIC_RE = re.compile(r"kstuff-ng:\s+license:\s+([^\r\n]+)")
FPKG_STATUS_RE = re.compile(
    r"kstuff-ng:\s+fpkg:\s+(?:Installing FPKG|FPKG patch|A53 key hook|install_patch finished|readiness accepted|\[!\])[^\r\n]*"
)
P2_RE = re.compile(r"(?:P2 keyed|P2 cleanup|DIAG WORKERFAIL|rest mode is off|P2 idx reserved)[^\r\n]*")
ERR_RE = re.compile(
    r"(?:\[ERROR\]|\[WARN\]|\[!\]|CRITICAL|REBOOT_REQUIRED|NO_REPLY|failed|mismatch|errno=[1-9])",
    re.IGNORECASE,
)
HARD_ERR_RE = re.compile(
    r"(?:\[ERROR\]|\[WARN\]|\[!\]|CRITICAL|REBOOT_REQUIRED|NO_REPLY|WORKERFAIL|failed|mismatch)",
    re.IGNORECASE,
)
MOUNT_RE = re.compile(
    r"(?:applied overlay for|nmount\([^\)]+\)\s+ok|wrote\s+[^\r\n]+dlc_emu\.ini|encrypted_self=1|sprx staging dir[^\r\n]+|merged\s+\d+\s+original[^\r\n]+|addcont pkg ->[^\r\n]+|addcont ac\.json fallback[^\r\n]+|overlay skipped for[^\r\n]+EROFS[^\r\n]*)"
)
STALL_RE = re.compile(
    r"(?:DIAG P3 trace lost \d+ events|DIAG P3 fsync slow[^\r\n]*|stage=(?!sleep)[a-z0-9_]+ for_ms=(?:[2-9]\d{3}|\d{5,})[^\r\n]*|file_drop=([1-9]\d*)[^\r\n]*)"
)


def _is_error_line(line: str) -> bool:
    if "[DEBUG]" in line:
        return bool(HARD_ERR_RE.search(line))
    return bool(ERR_RE.search(line))


def summarize_lines(lines: Iterable[str]) -> dict:
    summary = {
        "firmware": [],
        "sessions": 0,
        "layer1_fpkg": [],
        "layer1_licenses": [],
        "layer1_p2": [],
        "layer1_drops_stalls": [],
        "layer2_mounts": [],
        "errors": [],
        "total_lines": 0,
    }
    last_alive_drop = None
    for raw in lines:
        line = raw.strip()
        if not line:
            continue
        summary["total_lines"] += 1

        if "=== kstuff session start" in line or "DIAG P3 relay start" in line:
            summary["sessions"] += 1

        for m in FW_RE.finditer(line):
            val = "0x" + m.group(1).lower()
            if val not in summary["firmware"]:
                summary["firmware"].append(val)

        if "A53 key hook" in line or "FPKG patch" in line or FPKG_STATUS_RE.search(line):
            if len(summary["layer1_fpkg"]) < 40:
                summary["layer1_fpkg"].append(line)

        m_lic = LIC_RE.search(line)
        if m_lic and len(summary["layer1_licenses"]) < 30:
            summary["layer1_licenses"].append(m_lic.group(0))

        m_p2 = P2_RE.search(line)
        if m_p2 and len(summary["layer1_p2"]) < 30:
            summary["layer1_p2"].append(m_p2.group(0))

        if "DIAG P3 alive" in line and ("file_drop=" in line or "klog_drop=" in line):
            last_alive_drop = line
        elif STALL_RE.search(line) and len(summary["layer1_drops_stalls"]) < 30:
            summary["layer1_drops_stalls"].append(line)

        if MOUNT_RE.search(line) and len(summary["layer2_mounts"]) < 40:
            summary["layer2_mounts"].append(line)

        if _is_error_line(line) and len(summary["errors"]) < 60:
            summary["errors"].append(line)

    if last_alive_drop and ("file_drop=0" not in last_alive_drop or "klog_drop=0" not in last_alive_drop):
        summary["layer1_drops_stalls"].append(last_alive_drop)

    return summary


def format_markdown(summary: dict, files: list[str]) -> str:
    fw_str = ", ".join(summary["firmware"]) if summary["firmware"] else "unknown"
    out = [
        "### kstuff-dlc Log Summary",
        f"- **Files analyzed**: {', '.join(os.path.basename(f) for f in files)} ({summary['total_lines']} lines)",
        f"- **Detected firmware**: `{fw_str}`",
        f"- **Layer 1 relay sessions**: {summary['sessions']}",
        f"- **Errors / warnings matched**: {len(summary['errors'])}",
        f"- **Layer 1 P2/keyed events**: {len(summary['layer1_p2'])}",
        f"- **Layer 1 drops / stalls**: {len(summary['layer1_drops_stalls'])}",
        f"- **Layer 2 staging/mount events**: {len(summary['layer2_mounts'])}",
        "",
    ]

    if summary["errors"]:
        out.append("#### Errors & Warnings")
        out.append("```text")
        out.extend(summary["errors"])
        out.append("```")
        out.append("")

    if summary["layer1_fpkg"] or summary["layer1_licenses"] or summary["layer1_p2"] or summary["layer1_drops_stalls"]:
        out.append("#### Layer 1 (kstuff / FPKG / P2 / Licenses / Stalls)")
        out.append("```text")
        out.extend(summary["layer1_fpkg"])
        out.extend(summary["layer1_p2"])
        out.extend(summary["layer1_licenses"])
        out.extend(summary["layer1_drops_stalls"])
        out.append("```")
        out.append("")

    if summary["layer2_mounts"]:
        out.append("#### Layer 2 (Staging / Overlays / dlc_emu.ini)")
        out.append("```text")
        out.extend(summary["layer2_mounts"])
        out.append("```")
        out.append("")

    return "\n".join(out)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Analyze kstuff-dlc debug logs")
    parser.add_argument("logs", nargs="+", help="Paths to kstuff-dlc.log, kstuff_p3.log, or klog captures")
    args = parser.parse_args(argv)

    all_lines: list[str] = []
    existing: list[str] = []
    for path in args.logs:
        if not os.path.isfile(path):
            print(f"warning: missing log file: {path}", file=sys.stderr)
            continue
        existing.append(path)
        with open(path, "r", encoding="utf-8", errors="replace") as fp:
            all_lines.extend(fp.readlines())

    if not existing:
        print("error: no readable log files provided", file=sys.stderr)
        return 1

    summary = summarize_lines(all_lines)
    print(format_markdown(summary, existing))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

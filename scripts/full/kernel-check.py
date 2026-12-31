#!/usr/bin/env python3
"""Read-only privacy/path audit for Y900 kernel build outputs."""
from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
import tarfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import stage_kernel


def scan_bytes(data: bytes, forbidden_prefixes: list[bytes]) -> set[str]:
    findings = set(stage_kernel.identity_findings(data))
    if any(prefix in data for prefix in forbidden_prefixes):
        findings.add("forbidden-local-build-path")
    return findings


def scan_tar(path: Path, forbidden_prefixes: list[bytes], zstd: bool) -> tuple[set[str], int, bool]:
    findings: set[str] = set()
    members = 0
    contains_builder = False
    proc = None
    stream = None
    try:
        if zstd:
            if not shutil.which("zstd"):
                raise ValueError("zstd is required to inspect a .tar.zst archive")
            proc = subprocess.Popen(["zstd", "-q", "-dc", str(path)], stdout=subprocess.PIPE)
            assert proc.stdout is not None
            stream = proc.stdout
            tf = tarfile.open(fileobj=stream, mode="r|")
        else:
            tf = tarfile.open(path, "r:gz")
        with tf:
            for member in tf:
                members += 1
                try:
                    stage_kernel._archive_member_path(member.name)
                except ValueError:
                    findings.add("unsafe-archive-member-path")
                if not (member.isdir() or member.isfile()):
                    findings.add("unsafe-archive-member-type")
                    continue
                if not member.isfile():
                    continue
                source = tf.extractfile(member)
                if source is None:
                    findings.add("unreadable-archive-member")
                    continue
                payload = source.read()
                findings.update(scan_bytes(payload, forbidden_prefixes))
                if f"{stage_kernel.SAFE_KERNEL_BUILD_USER}@{stage_kernel.SAFE_KERNEL_BUILD_HOST}".encode() in payload:
                    contains_builder = True
    finally:
        if stream is not None:
            stream.close()
        if proc is not None and proc.wait() != 0:
            findings.add("corrupt-zstd-archive")
    return findings, members, contains_builder


def audit_output(output: Path, forbidden_prefixes: list[str]) -> dict:
    forbidden = []
    for prefix in forbidden_prefixes:
        normalized = os.path.realpath(prefix).rstrip("/")
        if normalized and normalized != "/":
            forbidden.append(os.fsencode(normalized + "/"))
    builder = f"{stage_kernel.SAFE_KERNEL_BUILD_USER}@{stage_kernel.SAFE_KERNEL_BUILD_HOST}".encode()
    report = {
        "required_builder": builder.decode(),
        "required_builder_found": False,
        "files_scanned": 0,
        "findings": [],
    }
    if not output.is_dir():
        report["findings"].append({"path": str(output), "issues": ["output-directory-missing"]})
        return report
    for directory, dirnames, filenames in os.walk(output, followlinks=False):
        dirnames.sort()
        filenames.sort()
        for dirname in list(dirnames):
            path = Path(directory) / dirname
            if path.is_symlink():
                report["findings"].append({
                    "path": path.relative_to(output).as_posix(),
                    "issues": ["symlink-in-output"],
                })
                dirnames.remove(dirname)
        for filename in filenames:
            path = Path(directory) / filename
            rel = path.relative_to(output).as_posix()
            if path.is_symlink() or not path.is_file():
                report["findings"].append({"path": rel, "issues": ["non-regular-file-in-output"]})
                continue
            report["files_scanned"] += 1
            try:
                if filename.endswith(".tar.gz"):
                    issues, _, contains_builder = scan_tar(path, forbidden, zstd=False)
                elif filename.endswith(".tar.zst"):
                    issues, _, contains_builder = scan_tar(path, forbidden, zstd=True)
                else:
                    data = path.read_bytes()
                    issues = scan_bytes(data, forbidden)
                    contains_builder = builder in data
            except (OSError, tarfile.TarError, ValueError) as exc:
                issues = {f"inspection-error:{type(exc).__name__}"}
                contains_builder = False
            if contains_builder:
                report["required_builder_found"] = True
            if issues:
                report["findings"].append({"path": rel, "issues": sorted(issues)})
    return report


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, help="kernel build artifact directory")
    parser.add_argument("--forbid-prefix", action="append", default=[],
                        help="local path prefix that must not occur in any artifact (repeatable)")
    parser.add_argument("--report", help="write the machine-readable report JSON here (outside --output)")
    parser.add_argument("--no-require-builder", action="store_true",
                        help="do not require the neutral y900@y900-build kernel builder string")
    args = parser.parse_args()
    report = audit_output(Path(args.output), args.forbid_prefix)
    if not args.no_require_builder and not report["required_builder_found"]:
        report["findings"].append({"path": ".", "issues": ["missing-required-kernel-builder"]})
    if args.report:
        Path(args.report).write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    if report["findings"]:
        print(f"kernel privacy check FAILED: {len(report['findings'])} finding(s)", file=sys.stderr)
        for item in report["findings"][:30]:
            print(f"  {item['path']}: {', '.join(item['issues'])}", file=sys.stderr)
        return 1
    print(f"kernel privacy check passed: {report['files_scanned']} files; builder={report['required_builder']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

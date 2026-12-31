#!/usr/bin/env python3
"""Collect and compare a privacy-conscious pacman reference inventory."""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
from datetime import datetime, timezone
from pathlib import Path
from typing import Iterable


PACKAGE_RE = re.compile(r"^[A-Za-z0-9@._+-]+$")
SERVICE_RE = re.compile(r"^[A-Za-z0-9_.:-]+\.service$")
OFFICIAL_REPOS = {"core", "extra", "community", "multilib", "alarm"}


def run(command: list[str]) -> str:
    result = subprocess.run(command, check=True, text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE)
    return result.stdout


def parse_packages(text: str) -> dict[str, str]:
    packages: dict[str, str] = {}
    for line in text.splitlines():
        fields = line.split()
        if len(fields) < 2 or not PACKAGE_RE.fullmatch(fields[0]):
            continue
        packages[fields[0]] = fields[1]
    return packages


def parse_repo_packages(text: str) -> dict[str, list[tuple[str, str]]]:
    result: dict[str, list[tuple[str, str]]] = {}
    for line in text.splitlines():
        fields = line.split()
        if len(fields) >= 3 and PACKAGE_RE.fullmatch(fields[1]):
            result.setdefault(fields[1], []).append((fields[0], fields[2]))
    return result


def parse_services(text: str) -> list[str]:
    units: set[str] = set()
    for line in text.splitlines():
        fields = line.split()
        if not fields:
            continue
        unit = fields[0]
        if (SERVICE_RE.fullmatch(unit) and "@" not in unit and "/" not in unit
                and not unit.startswith("-") and len(unit) <= 200):
            units.add(unit)
    return sorted(units)


def source_records(packages: dict[str, str], repos: dict[str, list[tuple[str, str]]]) -> dict[str, dict[str, object]]:
    records: dict[str, dict[str, object]] = {}
    for name, version in sorted(packages.items()):
        entries = repos.get(name, [])
        exact = sorted({repo for repo, repo_version in entries if repo_version == version})
        if len(exact) == 1:
            records[name] = {"status": "matched", "repo": exact[0]}
        elif len(exact) > 1:
            records[name] = {"status": "uncertain", "reason": "multiple-current-repos", "repos": exact}
        elif entries:
            records[name] = {"status": "uncertain", "reason": "version-not-in-current-repos",
                             "repos": sorted({repo for repo, _ in entries})}
        else:
            records[name] = {"status": "uncertain", "reason": "not-in-current-repos", "repos": []}
    return records


def collect() -> dict[str, object]:
    packages = parse_packages(run(["pacman", "-Q"]))
    explicit = sorted(set(run(["pacman", "-Qqe"]).splitlines()))
    # -Sl is metadata from enabled sync databases only; no config or user files are read.
    repo_index = parse_repo_packages(run(["pacman", "-Sl"]))
    services = parse_services(run([
        "systemctl", "list-unit-files", "--type=service", "--state=enabled",
        "--no-legend", "--no-pager",
    ]))
    sources = source_records(packages, repo_index)
    matched = [
        {"name": name, "repo": info["repo"], "version": packages[name]}
        for name, info in sorted(sources.items()) if info["status"] == "matched"
    ]
    uncertain = [
        {"name": name, **info}
        for name, info in sorted(sources.items()) if info["status"] == "uncertain"
    ]
    return {
        "schema": 1,
        "created_utc": datetime.now(timezone.utc).isoformat(),
        "packages": packages,
        "explicit": [name for name in explicit if name in packages],
        "sources": sources,
        "current_source_matches": matched,
        "source_uncertain": uncertain,
        "enabled_services": services,
    }


def private_default_path() -> Path:
    base = Path(os.environ.get("XDG_STATE_HOME", Path.home() / ".local/state"))
    return base / "y900-porting" / "reference-inventory.json"


def write_private(path: Path, data: object, *, plain: bool = False) -> None:
    path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(prefix=f".{path.name}.", dir=path.parent)
    try:
        os.fchmod(fd, 0o600)
        with os.fdopen(fd, "w", encoding="utf-8") as stream:
            if plain:
                stream.write(str(data))
            else:
                json.dump(data, stream, ensure_ascii=False, indent=2, sort_keys=True)
                stream.write("\n")
        os.replace(tmp_name, path)
    finally:
        try:
            os.unlink(tmp_name)
        except FileNotFoundError:
            pass


def load_inventory(path: Path) -> dict[str, object]:
    data = json.loads(path.read_text(encoding="utf-8"))
    if data.get("schema") != 1 or not isinstance(data.get("packages"), dict):
        raise ValueError(f"unsupported inventory schema: {path}")
    return data


def compare(reference: dict[str, object], target: dict[str, object]) -> dict[str, object]:
    ref = reference["packages"]
    dst = target["packages"]
    missing = sorted(set(ref) - set(dst))
    extra = sorted(set(dst) - set(ref))
    version_diff = [
        {"name": name, "reference": ref[name], "target": dst[name]}
        for name in sorted(set(ref) & set(dst)) if ref[name] != dst[name]
    ]
    return {"missing": missing, "version_differences": version_diff, "extra": extra}


def official_candidates(inventory: dict[str, object]) -> list[str]:
    sources = inventory.get("sources", {})
    return sorted(
        name for name, info in inventory["packages"].items()
        if PACKAGE_RE.fullmatch(name)
        and isinstance(sources.get(name), dict)
        and sources[name].get("status") == "matched"
        and sources[name].get("repo") in OFFICIAL_REPOS
    )


def read_packages(path: Path) -> dict[str, str]:
    text = path.read_text(encoding="utf-8")
    # Accept either this tool's JSON inventory or plain `pacman -Q` output.
    try:
        data = json.loads(text)
    except json.JSONDecodeError:
        return parse_packages(text)
    if isinstance(data, dict) and isinstance(data.get("packages"), dict):
        return {str(k): str(v) for k, v in data["packages"].items()}
    raise ValueError("expected inventory JSON or pacman -Q text")


def main(argv: Iterable[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    p_collect = sub.add_parser("collect", help="collect on the reference Y900")
    p_collect.add_argument("--output", type=Path, default=private_default_path())
    p_compare = sub.add_parser("compare", help="compare inventories offline")
    p_compare.add_argument("reference", type=Path)
    p_compare.add_argument("target", type=Path, help="inventory JSON or pacman -Q text")
    p_candidates = sub.add_parser("candidates", help="write review-only official package names")
    p_candidates.add_argument("inventory", type=Path)
    p_candidates.add_argument("--output", type=Path, required=True)
    args = parser.parse_args(argv)
    try:
        if args.action == "collect":
            inventory = collect()
            write_private(args.output, inventory)
            print(f"wrote private inventory: {args.output}")
        elif args.action == "compare":
            result = compare({"packages": load_inventory(args.reference)["packages"]},
                             {"packages": read_packages(args.target)})
            print(json.dumps(result, ensure_ascii=False, indent=2))
        else:
            names = official_candidates(load_inventory(args.inventory))
            write_private(args.output, "".join(name + "\n" for name in names), plain=True)
            print(f"wrote {len(names)} review-only candidates: {args.output}")
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        print(f"reference inventory error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

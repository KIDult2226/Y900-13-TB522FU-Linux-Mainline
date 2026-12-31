#!/usr/bin/env python3
"""Stage checksummed public aarch64 pacman packages for an offline rootfs repo."""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request
from pathlib import Path, PurePosixPath
from typing import Any


ROOT = Path(__file__).resolve().parents[2]
MANIFEST_PATH = ROOT / "scripts/full/public-packages.json"
API = "https://api.github.com"
SHA_LINE = re.compile(r"^([0-9a-fA-F]{64})\s+\*?(.+?)\s*$")
class StageError(RuntimeError):
    pass


def github_json(url: str) -> Any:
    request = urllib.request.Request(url, headers={"Accept": "application/vnd.github+json", "User-Agent": "y900-full-rootfs-stager"})
    try:
        with urllib.request.urlopen(request, timeout=45) as response:
            return json.load(response)
    except (OSError, urllib.error.URLError, json.JSONDecodeError) as exc:
        try:
            result = subprocess.run(["curl", "--fail", "--silent", "--show-error", "--location", "--max-time", "45", url], check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            return json.loads(result.stdout)
        except (FileNotFoundError, subprocess.CalledProcessError, json.JSONDecodeError) as curl_exc:
            raise StageError(f"GitHub API request failed: {url}: {exc}; curl fallback: {curl_exc}") from exc


def release_for(repository: str, prefix: str, tag: str | None) -> dict[str, Any]:
    if tag:
        url = f"{API}/repos/{repository}/releases/tags/{tag}"
        releases = [github_json(url)]
    else:
        releases = github_json(f"{API}/repos/{repository}/releases?per_page=100")
    for release in releases:
        if (release.get("draft") or release.get("prerelease") or not release.get("tag_name", "").startswith(prefix)):
            continue
        names = {asset.get("name") for asset in release.get("assets", [])}
        if "SHA256SUMS" in names:
            return release
    wanted = tag or f"a non-draft, non-prerelease {prefix}* release with SHA256SUMS"
    raise StageError(f"No suitable public release found for {repository}: {wanted}")


def parse_sums(data: bytes) -> dict[str, str]:
    result: dict[str, str] = {}
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError as exc:
        raise StageError("SHA256SUMS is not UTF-8") from exc
    for line_no, line in enumerate(text.splitlines(), 1):
        if not line.strip():
            continue
        match = SHA_LINE.fullmatch(line)
        if not match:
            raise StageError(f"malformed SHA256SUMS line {line_no}")
        digest, raw_name = match.groups()
        name = raw_name.replace("\\", "/")
        parts = name.split("/")
        if name.startswith("/") or any(part in ("", ".", "..") for part in parts):
            raise StageError(f"unsafe path in SHA256SUMS: {raw_name!r}")
        if name in result:
            raise StageError(f"duplicate SHA256SUMS entry: {name}")
        result[name] = digest.lower()
    if not result:
        raise StageError("SHA256SUMS is empty")
    return result


def fetch_bytes(url: str, limit: int | None = None) -> bytes:
    request = urllib.request.Request(url, headers={"User-Agent": "y900-full-rootfs-stager"})
    try:
        with urllib.request.urlopen(request, timeout=90) as response:
            data = response.read() if limit is None else response.read(limit + 1)
    except (OSError, urllib.error.URLError) as exc:
        try:
            result = subprocess.run(["curl", "--fail", "--silent", "--show-error", "--location", "--max-time", "90", url], check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            data = result.stdout if limit is None else result.stdout[: limit + 1]
        except (FileNotFoundError, subprocess.CalledProcessError) as curl_exc:
            raise StageError(f"download failed: {url}: {exc}; curl fallback: {curl_exc}") from exc
    if limit is not None and len(data) > limit:
        raise StageError(f"download exceeds {limit} bytes: {url}")
    return data


def download(url: str, destination: Path, expected: str, repository: str, tag: str) -> None:
    request = urllib.request.Request(url, headers={"User-Agent": "y900-full-rootfs-stager"})
    try:
        with urllib.request.urlopen(request, timeout=90) as response, destination.open("wb") as output:
            while block := response.read(1024 * 1024):
                output.write(block)
    except (OSError, urllib.error.URLError) as exc:
        destination.unlink(missing_ok=True)
        try:
            subprocess.run(["curl", "--fail", "--silent", "--show-error", "--location", "--retry", "3", "--max-time", "300", "--output", str(destination), url], check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        except (FileNotFoundError, subprocess.CalledProcessError) as curl_exc:
            destination.unlink(missing_ok=True)
            try:
                subprocess.run(["gh", "release", "download", tag, "--repo", repository, "--pattern", destination.name, "--dir", str(destination.parent), "--clobber"], check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            except (FileNotFoundError, subprocess.CalledProcessError) as gh_exc:
                destination.unlink(missing_ok=True)
                raise StageError(f"download failed: {url}: {exc}; curl fallback: {curl_exc}; gh fallback: {gh_exc}") from exc
    digest = hashlib.sha256()
    with destination.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    if digest.hexdigest() != expected:
        destination.unlink(missing_ok=True)
        raise StageError(f"SHA256 mismatch for {destination.name}: expected {expected}, got {digest.hexdigest()}")


def file_sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def cached_package(asset: dict[str, Any], expected: str, repository: str, tag: str, cache_root: Path) -> Path:
    if "/" in asset["name"] or "\\" in asset["name"] or asset["name"] in ("", ".", ".."):
        raise StageError(f"unsafe release asset name: {asset['name']!r}")
    key = hashlib.sha256(f"{repository}\0{tag}".encode()).hexdigest()[:20]
    cache_dir = cache_root / key
    cache_dir.mkdir(parents=True, exist_ok=True, mode=0o700)
    cached = cache_dir / f"{asset['name']}.{expected}"
    if cached.exists():
        if file_sha256(cached) != expected:
            raise StageError(f"cached package hash mismatch (preserved, not overwritten): {cached}")
        return cached
    fd, part_name = tempfile.mkstemp(prefix=f".{asset['name']}.", suffix=".partial", dir=cache_dir)
    os.close(fd)
    part = Path(part_name)
    try:
        download(asset["browser_download_url"], part, expected, repository, tag)
        os.replace(part, cached)
    except BaseException:
        part.unlink(missing_ok=True)
        raise
    return cached


def validate_link_target(member: str, target: str, hardlink: bool, archive: str) -> None:
    if "\x00" in target or "\n" in target or "\r" in target or "\\" in target:
        raise StageError(f"unsafe link target in {archive}: {target!r}")
    path = PurePosixPath(target)
    stack = [] if path.is_absolute() or hardlink else list(PurePosixPath(member).parent.parts)
    for part in path.parts:
        if part in ("", ".", "/"):
            continue
        if part == "..":
            if not stack:
                raise StageError(f"link escapes package root in {archive}: {member!r} -> {target!r}")
            stack.pop()
        else:
            stack.append(part)


def choose_asset(release: dict[str, Any], prefix: str) -> dict[str, Any]:
    suffix = "-aarch64.pkg.tar.zst"
    candidates = [
        a for a in release.get("assets", [])
        if a.get("name", "").startswith((prefix + "-", prefix + ".")) and a["name"].endswith(suffix)
    ]
    stable = [a for a in candidates if not re.search(r"(?:^|[:.+-])(alpha|beta|rc|pre|dev)(?:[:.+-]|$)", a["name"], re.IGNORECASE)]
    if stable:
        candidates = stable
    if not candidates:
        raise StageError(f"{release['tag_name']} is missing aarch64 asset for {prefix}")
    # Releases can retain a stable package beside a newer candidate. Choose the
    # newest advertised filename deterministically, then validate its metadata.
    return sorted(candidates, key=lambda asset: asset["name"])[-1]


def checksum_for(sums: dict[str, str], filename: str) -> str:
    matches = [value for key, value in sums.items() if PurePosixPath(key).name == filename]
    if len(matches) != 1:
        raise StageError(f"expected exactly one SHA256SUMS entry for {filename}, got {len(matches)}")
    return matches[0]


def run_tar(args: list[str], archive: Path, member: str | None = None) -> bytes:
    command = ["tar", "--zstd", *args, str(archive)]
    if member is not None:
        command.append(member)
    try:
        result = subprocess.run(command, check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    except FileNotFoundError as exc:
        raise StageError("GNU tar and zstd support are required to inspect .pkg.tar.zst archives") from exc
    except subprocess.CalledProcessError as exc:
        raise StageError(f"cannot inspect package archive {archive.name}: {exc.stderr.decode(errors='replace').strip()}") from exc
    return result.stdout


def validate_member_path(name: str, archive: str) -> None:
    if "\x00" in name or "\n" in name or "\r" in name or "\\" in name or name.startswith("/"):
        raise StageError(f"unsafe archive member in {archive}: {name!r}")
    parts = name.rstrip("/").split("/")
    if parts[0] in ("home", "root") or any(part in ("", ".", "..") for part in parts):
        raise StageError(f"unsafe archive member in {archive}: {name!r}")


def inspect_package(path: Path, expected_name: str, architecture: str) -> dict[str, Any]:
    listing = run_tar(["-tf"], path).decode("utf-8", errors="strict").splitlines()
    if not listing:
        raise StageError(f"empty package archive: {path.name}")
    if len(listing) != len(set(listing)):
        raise StageError(f"duplicate archive member paths in {path.name}")
    if listing.count(".PKGINFO") != 1:
        raise StageError(f"package must contain exactly one root .PKGINFO: {path.name}")
    for member in listing:
        validate_member_path(member, path.name)
    verbose = run_tar(["-tvf"], path).decode("utf-8", errors="strict").splitlines()
    metadata_member = [line for line in verbose if line.split(maxsplit=5)[-1].split(" -> ", 1)[0] == ".PKGINFO"]
    if len(metadata_member) != 1 or not metadata_member[0].startswith("-"):
        raise StageError(f".PKGINFO must be a regular file: {path.name}")
    for line in verbose:
        # GNU tar marks symbolic and hard links explicitly. Absolute links are
        # root-relative package links; relative links may not climb above root.
        target = None
        member = None
        if " -> " in line:
            member, target = line.rsplit(" -> ", 1)
        elif " link to " in line:
            member, target = line.rsplit(" link to ", 1)
        if target is not None:
            raw_member = member.split(maxsplit=5)[-1]
            validate_member_path(raw_member, path.name)
            validate_link_target(raw_member, target, " link to " in line, path.name)
    metadata = run_tar(["-xOf"], path, ".PKGINFO").decode("utf-8", errors="strict")
    values: dict[str, list[str]] = {}
    for line in metadata.splitlines():
        if " = " not in line:
            continue
        key, value = line.split(" = ", 1)
        values.setdefault(key.strip(), []).append(value.strip())
    pkgname = values.get("pkgname", [""])[0]
    arch = values.get("arch", [""])[0]
    if pkgname != expected_name:
        raise StageError(f"package name mismatch for {path.name}: .PKGINFO says {pkgname!r}, expected {expected_name!r}")
    if arch not in (architecture, "any"):
        raise StageError(f"wrong architecture for {path.name}: {arch!r}")
    return {
        "name": pkgname,
        "version": values.get("pkgver", [""])[0],
        "architecture": arch,
        "depends": values.get("depend", []),
        "conflicts": values.get("conflict", []),
        "provides": values.get("provides", []),
    }


def validate_selected_conflicts(packages: list[dict[str, Any]]) -> None:
    def identities(package: dict[str, Any]) -> set[str]:
        return {package["name"], *(item.split("=", 1)[0] for item in package["provides"])}

    for index, package in enumerate(packages):
        for conflict in package["conflicts"]:
            conflict_name = re.split(r"[<>=]", conflict, maxsplit=1)[0]
            for other in packages[index + 1 :]:
                if conflict_name in identities(other):
                    raise StageError(f"selected packages conflict: {package['name']} conflicts with {conflict_name}")
        for other in packages[index + 1 :]:
            for conflict in other["conflicts"]:
                conflict_name = re.split(r"[<>=]", conflict, maxsplit=1)[0]
                if conflict_name in identities(package):
                    raise StageError(f"selected packages conflict: {other['name']} conflicts with {conflict_name}")
    # Dependencies not provided by this staged subset are intentionally left to
    # the target ALARM repository; preserve them in sources.json for audit.


def stage_frozen_desktop(input_dir: Path, config: dict[str, Any]) -> tuple[list[dict[str, Any]], dict[str, Any], bytes]:
    """Validate the exact desktop handoff, including its rebuilt niri archive."""
    root = input_dir.resolve(strict=True)
    manifest_path = root / "MANIFEST.tsv"
    sums_path = root / "SHA256SUMS"
    if not manifest_path.is_file() or not sums_path.is_file():
        raise StageError(f"frozen desktop handoff is missing MANIFEST.tsv or SHA256SUMS: {root}")
    sums_data = sums_path.read_bytes()
    sums = parse_sums(sums_data)
    try:
        with manifest_path.open(encoding="utf-8", newline="") as stream:
            rows = list(csv.DictReader(stream, delimiter="\t"))
    except (OSError, UnicodeError, csv.Error) as exc:
        raise StageError(f"cannot read frozen desktop manifest: {exc}") from exc
    required_columns = {"type", "package", "version", "arch", "sha256", "path"}
    if not rows or not required_columns.issubset(rows[0]):
        raise StageError("frozen desktop manifest has missing columns or no package rows")
    expected = set(config["desktop"]["packages"]) | {"y900-porting-services"}
    if {row["package"] for row in rows} != expected or len(rows) != len(expected):
        raise StageError("frozen desktop handoff package names/count do not match the configured seven desktop packages plus y900-porting-services")
    records: list[dict[str, Any]] = []
    seen_paths: set[str] = set()
    for row in rows:
        rel = PurePosixPath(row["path"])
        if rel.is_absolute() or not rel.parts or ".." in rel.parts or "\\" in row["path"]:
            raise StageError(f"unsafe frozen desktop path: {row['path']!r}")
        if row["path"] in seen_paths:
            raise StageError(f"duplicate frozen desktop path: {row['path']}")
        seen_paths.add(row["path"])
        path = root.joinpath(*rel.parts)
        if any(root.joinpath(*rel.parts[:index]).is_symlink() for index in range(1, len(rel.parts))):
            raise StageError(f"frozen desktop path has a symlinked parent: {row['path']}")
        if path.is_symlink() or not path.is_file():
            raise StageError(f"frozen desktop package is not a regular file: {row['path']}")
        actual = file_sha256(path)
        if actual != row["sha256"] or sums.get(row["path"]) != actual:
            raise StageError(f"frozen desktop SHA-256 mismatch: {row['path']}")
        if path.stat().st_size <= 0:
            raise StageError(f"frozen desktop package is empty: {row['path']}")
        package = inspect_package(path, row["package"], config["architecture"])
        if package["version"] != row["version"] or row["arch"] not in (config["architecture"], "any"):
            raise StageError(f"frozen desktop package metadata disagrees with manifest: {row['package']}")
        package.update({"file": path.name, "source": "desktop-frozen-20270101", "sha256": actual})
        records.append({"path": path, "info": package})
    required_sum_paths = {row["path"] for row in rows} | {"README.md", "MANIFEST.tsv"}
    if set(sums) != required_sum_paths:
        raise StageError("frozen desktop SHA256SUMS has missing or extra entries")
    source = {
        "kind": "desktop-frozen",
        "handoff": "private-inputs/desktop/frozen-20270101",
        "manifest_sha256": file_sha256(manifest_path),
        "sha256sums_sha256": hashlib.sha256(sums_data).hexdigest(),
        "packages": {record["info"]["file"]: record["info"]["sha256"] for record in records},
    }
    return records, source, sums_data


def stage(output: Path, desktop_tag: str | None, support_tag: str | None,
          frozen_desktop_dir: Path | None = None) -> dict[str, Any]:
    if frozen_desktop_dir and desktop_tag:
        raise StageError("--desktop-tag cannot be combined with --frozen-desktop-dir")
    config = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    desktop = None if frozen_desktop_dir else release_for(config["desktop"]["repository"], config["desktop"]["tag_prefix"], desktop_tag)
    support = release_for(config["support"]["repository"], config["support"]["tag_prefix"], support_tag)
    output.mkdir(parents=True, exist_ok=True)
    output = output.resolve()
    cache_root = Path(os.environ.get("PKGS_CACHE", Path(os.environ.get("TMPDIR", tempfile.gettempdir())) / "pkgs-cache")).expanduser().resolve()
    cache_root.mkdir(parents=True, exist_ok=True, mode=0o700)
    staged: list[dict[str, Any]] = []
    source_records: list[dict[str, Any]] = []
    sum_files: list[tuple[str, bytes]] = []
    if frozen_desktop_dir:
        frozen_records, source_record, sums_data = stage_frozen_desktop(frozen_desktop_dir, config)
        staged.extend(frozen_records)
        source_records.append(source_record)
        sum_files.append(("desktop-frozen-SHA256SUMS", sums_data))
    release_inputs = []
    if desktop is not None:
        release_inputs.append(("desktop", desktop, config["desktop"]))
    release_inputs.append(("support", support, config["support"]))
    for kind, release, spec in release_inputs:
        assets = {asset["name"]: asset for asset in release.get("assets", [])}
        if len(assets) != len(release.get("assets", [])):
            raise StageError(f"duplicate asset names in {release['tag_name']}")
        sums_asset = assets.get("SHA256SUMS")
        if not sums_asset:
            raise StageError(f"{release['tag_name']} has no SHA256SUMS")
        sums_data = fetch_bytes(sums_asset["browser_download_url"], limit=2 * 1024 * 1024)
        sums = parse_sums(sums_data)
        expected_packages: list[tuple[str, dict[str, Any]]] = []
        if kind == "desktop":
            for package_name, prefix in spec["packages"].items():
                expected_packages.append((package_name, choose_asset(release, prefix)))
        else:
            for package_name in spec["packages"]:
                if frozen_desktop_dir and package_name == "y900-porting-services":
                    continue
                matches = [asset for asset in assets.values() if asset["name"].startswith(package_name + "-") and asset["name"].endswith(("-aarch64.pkg.tar.zst", "-any.pkg.tar.zst"))]
                if len(matches) != 1:
                    raise StageError(f"expected exactly one support package asset for {package_name} in {release['tag_name']}, got {len(matches)}")
                expected_packages.append((package_name, matches[0]))
        sum_record: dict[str, str] = {}
        for package_name, asset in expected_packages:
            filename = asset["name"]
            expected_hash = checksum_for(sums, filename)
            if asset.get("digest", "").startswith("sha256:") and asset["digest"].split(":", 1)[1].lower() != expected_hash:
                raise StageError(f"GitHub asset digest disagrees with SHA256SUMS for {filename}")
            cached = cached_package(asset, expected_hash, spec["repository"], release["tag_name"], cache_root)
            package_info = inspect_package(cached, package_name, config["architecture"])
            package_info.update({"file": filename, "source": kind, "sha256": expected_hash})
            staged.append({"path": cached, "info": package_info})
            sum_record[filename] = expected_hash
        sum_files.append((f"{kind}-SHA256SUMS", sums_data))
        source_records.append({
            "kind": kind,
            "repository": spec["repository"],
            "tag": release["tag_name"],
            "sha256sums_sha256": hashlib.sha256(sums_data).hexdigest(),
            "packages": sum_record,
        })
    validate_selected_conflicts([record["info"] for record in staged])
    names = [record["info"]["name"] for record in staged]
    if len(names) != len(set(names)):
        raise StageError("duplicate package names selected across releases")
    expected_files = {record["info"]["file"] for record in staged}
    stale_files = {item.name for item in output.glob("*.pkg.tar.*")} - expected_files
    if stale_files:
        raise StageError(f"output directory already contains unselected package archives: {', '.join(sorted(stale_files))}; use a fresh directory")
    # Publish complete validated files only; no archive is copied before all
    # checks (including cross-package conflicts) pass.
    for record in staged:
        shutil.copyfile(record["path"], output / record["info"]["file"])
    for filename, data in sum_files:
        (output / filename).write_bytes(data)
    if frozen_desktop_dir:
        shutil.copyfile(frozen_desktop_dir / "MANIFEST.tsv", output / "desktop-frozen-MANIFEST.tsv")
        shutil.copyfile(frozen_desktop_dir / "README.md", output / "desktop-frozen-README.md")
    (output / "packages.txt").write_text("".join(name + "\n" for name in sorted(names)), encoding="utf-8")
    (output / "sources.json").write_text(json.dumps({"schema": 1, "architecture": config["architecture"], "sources": source_records, "packages": [r["info"] for r in staged]}, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    return {"desktop_tag": desktop["tag_name"] if desktop else "frozen-20270101", "support_tag": support["tag_name"], "count": len(staged), "output": str(output)}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--desktop-tag")
    parser.add_argument("--support-tag")
    parser.add_argument("--frozen-desktop-dir", type=Path,
                        help="use the checksum-pinned seven-package + services handoff instead of a public desktop release")
    args = parser.parse_args(argv)
    try:
        result = stage(args.output, args.desktop_tag, args.support_tag, args.frozen_desktop_dir)
    except (StageError, OSError, json.JSONDecodeError, UnicodeError) as exc:
        print(f"stage_packages: error: {exc}", file=sys.stderr)
        return 1
    print(f"Staged {result['count']} aarch64/any packages into {result['output']}")
    print(f"desktop: {result['desktop_tag']} | support: {result['support_tag']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

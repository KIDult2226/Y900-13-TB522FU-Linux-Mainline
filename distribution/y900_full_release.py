#!/usr/bin/env python3
"""Safely stage, split, fetch and verify public TB522FU full-rootfs kits.

This tool never flashes a device. Publishing and promotion are deliberately
separate commands; promotion additionally requires an explicit --promote flag.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import urllib.error
import urllib.parse
import urllib.request

DEFAULT_PART_SIZE = 1900 * 1024 * 1024
MAX_ASSET_SIZE = 2 * 1024 * 1024 * 1024
MAX_ARCHIVE_SIZE = 64 * 1024 * 1024 * 1024
CHUNK = 1024 * 1024
MANIFEST_NAME = "y900-full-kit.manifest.json"
PART_PREFIX = "y900-full-kit.tar.part"
SAFE_NAME = re.compile(r"[A-Za-z0-9][A-Za-z0-9._+-]{0,180}\Z")


class DistError(Exception):
    pass


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(CHUNK), b""):
            h.update(block)
    return h.hexdigest()


def parse_checksums(kit: Path) -> dict[str, str]:
    sums_path = kit / "SHA256SUMS"
    if not sums_path.is_file() or sums_path.is_symlink():
        raise DistError("kit has no regular SHA256SUMS")
    out: dict[str, str] = {}
    for num, line in enumerate(sums_path.read_text(encoding="utf-8").splitlines(), 1):
        m = re.fullmatch(r"([a-f0-9]{64})  ([A-Za-z0-9_./+-]+)", line)
        if not m:
            raise DistError(f"malformed SHA256SUMS line {num}")
        digest, name = m.groups()
        p = PurePosixPath(name)
        if p.is_absolute() or ".." in p.parts or "." in p.parts or str(p) != name or name in out:
            raise DistError(f"unsafe or duplicate kit path: {name}")
        target = kit.joinpath(*p.parts)
        if target.is_symlink() or not target.is_file() or target.resolve() != target:
            raise DistError(f"kit member is not a regular in-tree file: {name}")
        if sha256(target) != digest:
            raise DistError(f"kit checksum mismatch: {name}")
        out[name] = digest
    actual = set()
    for path in kit.rglob("*"):
        if path.is_symlink():
            raise DistError(f"symlink in kit: {path.relative_to(kit)}")
        if path.is_file() and path.name != "SHA256SUMS":
            actual.add(path.relative_to(kit).as_posix())
    if actual != set(out):
        raise DistError(f"kit files differ from SHA256SUMS (extra={sorted(actual-set(out))}, missing={sorted(set(out)-actual)})")
    # Reuse the kit's required-file and structural checks where available.
    verifier = kit / "flash/arch/install-full.py"
    if not verifier.is_file():
        raise DistError("kit is missing flash/arch/install-full.py")
    proc = subprocess.run([sys.executable, str(verifier), "verify"], cwd=kit,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if proc.returncode:
        raise DistError("install-full.py verify failed: " + (proc.stderr or proc.stdout)[-1200:])
    return out


def load_approval(path: Path, kit: Path) -> dict:
    try:
        doc = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise DistError(f"cannot read approval file: {exc}") from exc
    if doc.get("approved") is not True or not isinstance(doc.get("reviewed_by"), str) or not doc["reviewed_by"].strip():
        raise DistError("approval must have approved=true and a non-empty reviewed_by")
    if doc.get("scope") != "public-release-kit" or doc.get("tag") is None:
        raise DistError("approval scope/tag missing")
    if not SAFE_NAME.fullmatch(doc["tag"]):
        raise DistError("unsafe release tag")
    sums = parse_checksums(kit)
    listed = doc.get("files")
    if not isinstance(listed, dict) or listed != sums:
        raise DistError("approval file list must exactly equal the verified kit SHA256SUMS")
    return doc


def pack(kit: Path, work: Path, part_size: int) -> dict:
    if part_size <= 0 or part_size > MAX_ASSET_SIZE:
        raise DistError("part size must be positive and <= 2 GiB")
    work.mkdir(parents=True, exist_ok=False)
    archive = work / "y900-full-kit.tar"
    with tarfile.open(archive, "w", format=tarfile.PAX_FORMAT) as tf:
        for name in sorted(["SHA256SUMS", *parse_checksums(kit)]):
            p = kit / name
            ti = tf.gettarinfo(str(p), arcname=name)
            ti.uid = ti.gid = 0
            ti.uname = ti.gname = "root"
            ti.mtime = 0
            with p.open("rb") as f:
                tf.addfile(ti, f)
    parts = []
    index = 0
    with archive.open("rb") as source:
        while True:
            name = f"{PART_PREFIX}{index:03d}"
            dest = work / name
            h = hashlib.sha256()
            size = 0
            with dest.open("wb") as out:
                while size < part_size:
                    block = source.read(min(CHUNK, part_size - size))
                    if not block:
                        break
                    out.write(block); h.update(block); size += len(block)
            if size == 0:
                dest.unlink()
                break
            parts.append({"name": name, "size": size, "sha256": h.hexdigest()})
            index += 1
    if not parts:
        raise DistError("empty kit archive")
    manifest = {"format": 1, "archive": "y900-full-kit.tar", "size": archive.stat().st_size,
                "sha256": sha256(archive), "parts": parts}
    (work / MANIFEST_NAME).write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    archive.unlink()
    return manifest


def read_manifest_data(doc: dict) -> dict:
    if doc.get("format") != 1 or not isinstance(doc.get("parts"), list) or not doc["parts"]:
        raise DistError("unsupported/empty distribution manifest")
    if not isinstance(doc.get("size"), int) or not 0 < doc["size"] <= MAX_ARCHIVE_SIZE or not re.fullmatch(r"[a-f0-9]{64}", str(doc.get("sha256", ""))):
        raise DistError("bad archive size/hash")
    for i, part in enumerate(doc["parts"]):
        expected = f"{PART_PREFIX}{i:03d}"
        if (not isinstance(part, dict) or part.get("name") != expected
                or not isinstance(part.get("size"), int) or not 0 < part["size"] <= MAX_ASSET_SIZE):
            raise DistError("bad, unordered or oversized archive part")
        if not re.fullmatch(r"[a-f0-9]{64}", str(part.get("sha256", ""))):
            raise DistError("bad part hash")
    if sum(x["size"] for x in doc["parts"]) != doc["size"]:
        raise DistError("part sizes do not equal archive size")
    return doc


def read_manifest(path: Path) -> dict:
    try:
        doc = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise DistError(f"invalid distribution manifest: {exc}") from exc
    return read_manifest_data(doc)


def verify_parts(work: Path, manifest: dict, archive: Path) -> None:
    h = hashlib.sha256()
    total = 0
    created = False
    try:
        with archive.open("xb") as out:
            created = True
            for part in manifest["parts"]:
                path = work / part["name"]
                if not path.is_file() or path.is_symlink() or path.stat().st_size != part["size"] or sha256(path) != part["sha256"]:
                    raise DistError(f"missing or altered volume: {part['name']}")
                with path.open("rb") as f:
                    for block in iter(lambda: f.read(CHUNK), b""):
                        out.write(block); h.update(block); total += len(block)
        if total != manifest["size"] or h.hexdigest() != manifest["sha256"]:
            raise DistError("reassembled archive size/SHA-256 mismatch")
    except Exception:
        if created:
            archive.unlink(missing_ok=True)
        raise


def safe_extract(archive: Path, destination: Path) -> None:
    if destination.exists():
        raise DistError("destination must not already exist")
    destination.mkdir(parents=True)
    seen = set()
    try:
        with tarfile.open(archive, "r:") as tf:
            for member in tf:
                p = PurePosixPath(member.name)
                if (p.is_absolute() or ".." in p.parts or "." in p.parts or not p.parts
                        or str(p) != member.name or not member.isfile() or member.issym() or member.islnk()):
                    raise DistError(f"unsafe archive member: {member.name!r}")
                if member.name in seen:
                    raise DistError(f"duplicate archive member: {member.name}")
                seen.add(member.name)
                target = destination.joinpath(*p.parts)
                target.parent.mkdir(parents=True, exist_ok=True)
                source = tf.extractfile(member)
                if source is None:
                    raise DistError(f"cannot read archive member: {member.name}")
                with source, target.open("xb") as out:
                    shutil.copyfileobj(source, out, CHUNK)
        sums = parse_checksums(destination)
        if "SHA256SUMS" not in seen:
            raise DistError("archive omitted SHA256SUMS")
        return sums
    except Exception:
        shutil.rmtree(destination, ignore_errors=True)
        raise


def api_json(url: str) -> dict:
    req = urllib.request.Request(url, headers={"Accept": "application/vnd.github+json", "User-Agent": "y900-full-distribution/1"})
    try:
        with urllib.request.urlopen(req, timeout=60) as response:
            return json.load(response)
    except (urllib.error.URLError, json.JSONDecodeError) as exc:
        raise DistError(f"anonymous GitHub API request failed: {exc}") from exc


def download_url(url: str, dest: Path) -> None:
    req = urllib.request.Request(url, headers={"User-Agent": "y900-full-distribution/1"})
    try:
        with urllib.request.urlopen(req, timeout=120) as response, dest.open("xb") as out:
            shutil.copyfileobj(response, out, CHUNK)
    except Exception as exc:
        dest.unlink(missing_ok=True)
        raise DistError(f"anonymous asset download failed: {exc}") from exc


def fetch_release(repo: str, tag: str, work: Path) -> dict:
    url = f"https://api.github.com/repos/{repo}/releases/tags/{urllib.parse.quote(tag, safe='')}"
    release = api_json(url)
    if release.get("draft") or release.get("prerelease") or release.get("tag_name") != tag:
        raise DistError("exact tag is not a public stable release")
    assets = {a["name"]: a for a in release.get("assets", [])}
    if MANIFEST_NAME not in assets:
        raise DistError(f"release missing {MANIFEST_NAME}")
    if not 0 < assets[MANIFEST_NAME].get("size", 0) <= 1024 * 1024:
        raise DistError("distribution manifest asset has invalid size")
    work.mkdir(parents=True, exist_ok=False)
    download_url(assets[MANIFEST_NAME]["browser_download_url"], work / MANIFEST_NAME)
    manifest = read_manifest(work / MANIFEST_NAME)
    for item in manifest["parts"]:
        asset = assets.get(item["name"])
        if not asset or asset.get("size") != item["size"]:
            raise DistError(f"release asset missing/size mismatch: {item['name']}")
        if asset["size"] > MAX_ASSET_SIZE:
            raise DistError(f"release asset exceeds GitHub limit: {item['name']}")
        download_url(asset["browser_download_url"], work / item["name"])
    return manifest


def draft(args) -> None:
    kit = args.kit.resolve(strict=True)
    approval = load_approval(args.approval, kit)
    work = args.work.resolve()
    if work.exists():
        raise DistError("work directory must be a new path")
    manifest = pack(kit, work, args.part_size)
    # Validate assets before any network mutation.
    read_manifest(work / MANIFEST_NAME)
    subprocess.run(["gh", "release", "create", approval["tag"], "--repo", args.repo,
                    "--draft", "--title", approval.get("title", approval["tag"]),
                    "--notes", approval.get("notes", "TB522FU full-rootfs kit; see repository safety documentation.")], check=True)
    paths = [str(work / MANIFEST_NAME), *[str(work / p["name"]) for p in manifest["parts"]]]
    subprocess.run(["gh", "release", "upload", approval["tag"], "--repo", args.repo, *paths], check=True)
    print(f"Draft created and {len(paths)} allowlisted assets uploaded. Run verify-draft, then promote separately.")


def find_release(repo: str, tag: str, draft: bool | None = None) -> dict:
    query = f"repos/{repo}/releases?per_page=100"
    remote = subprocess.run(["gh", "api", query], check=True, capture_output=True, text=True)
    try:
        releases = json.loads(remote.stdout)
    except json.JSONDecodeError as exc:
        raise DistError("gh returned invalid release list") from exc
    matches = [r for r in releases if r.get("tag_name") == tag and (draft is None or r.get("draft") is draft)]
    if len(matches) != 1:
        raise DistError(f"expected exactly one release for {tag} (draft={draft}), found {len(matches)}")
    return matches[0]


def gh_download_asset(repo: str, asset: dict, destination: Path) -> None:
    if destination.exists() or destination.is_symlink():
        raise DistError(f"download destination already exists: {destination}")
    with destination.open("xb") as out:
        subprocess.run(["gh", "api", f"repos/{repo}/releases/assets/{asset['id']}",
                        "-H", "Accept: application/octet-stream"], stdout=out, check=True)


def verify_draft(args) -> None:
    # Authenticated draft check: download only exact expected assets into a private new directory.
    work = args.work.resolve()
    if work.exists():
        raise DistError("work directory must be a new path")
    release = find_release(args.repo, args.tag, draft=True)
    if release.get("draft") is not True or release.get("prerelease"):
        raise DistError("target release is not the requested draft")
    work.mkdir(parents=True)
    try:
        assets = {a["name"]: a for a in release.get("assets", [])}
        if len(assets) != len(release.get("assets", [])):
            raise DistError("duplicate draft asset names")
        if MANIFEST_NAME not in assets:
            raise DistError(f"draft release missing {MANIFEST_NAME}")
        gh_download_asset(args.repo, assets[MANIFEST_NAME], work / MANIFEST_NAME)
        manifest = read_manifest(work / MANIFEST_NAME)
        expected = {MANIFEST_NAME, *(p["name"] for p in manifest["parts"])}
        remote_names = set(assets)
        if remote_names != expected:
            raise DistError(f"draft release asset set mismatch (extra={sorted(remote_names-expected)}, missing={sorted(expected-remote_names)})")
        for part in manifest["parts"]:
            asset = assets[part["name"]]
            if int(asset.get("size", -1)) != int(part["size"]):
                raise DistError(f"draft asset size mismatch: {part['name']}")
            gh_download_asset(args.repo, asset, work / part["name"])
        got = {p.name for p in work.iterdir()}
        if got != expected:
            raise DistError(f"draft asset set mismatch (extra={sorted(got-expected)}, missing={sorted(expected-got)})")
        archive = work / "assembled.tar"
        verify_parts(work, manifest, archive)
        extract = work / "kit"
        safe_extract(archive, extract)
        archive.unlink()
        report = {"repo": args.repo, "tag": args.tag, "manifest_sha256": sha256(work / MANIFEST_NAME),
                  "kit_sha256sums_sha256": sha256(extract / "SHA256SUMS"), "verified": True,
                  "draft_asset_names": sorted(expected)}
        args.report.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
        print(f"Draft downloaded and verified; report: {args.report}")
    except Exception:
        shutil.rmtree(work, ignore_errors=True)
        raise


def promote(args) -> None:
    if not args.promote:
        raise DistError("promotion is disabled without explicit --promote")
    doc = json.loads(args.report.read_text(encoding="utf-8"))
    if doc.get("verified") is not True or doc.get("repo") != args.repo or doc.get("tag") != args.tag:
        raise DistError("verified report does not match repo/tag")
    # Re-fetch and verify the current draft immediately before making it public;
    # a previously verified draft may have been edited since the report was made.
    args.report.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="y900-full-promote-", dir=args.report.parent) as tmp:
        fresh_report = Path(tmp) / "fresh-report.json"
        verify_draft(argparse.Namespace(repo=args.repo, tag=args.tag,
                                        work=Path(tmp) / "download", report=fresh_report))
        fresh = json.loads(fresh_report.read_text(encoding="utf-8"))
        if (fresh.get("manifest_sha256") != doc.get("manifest_sha256")
                or fresh.get("kit_sha256sums_sha256") != doc.get("kit_sha256sums_sha256")):
            raise DistError("draft changed since the supplied verification report")
    release = find_release(args.repo, args.tag, draft=True)
    subprocess.run(["gh", "api", f"repos/{args.repo}/releases/{release['id']}",
                    "-X", "PATCH", "-F", "draft=false", "-F", "prerelease=false",
                    "-f", "make_latest=true"], check=True)


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__)
    sub = p.add_subparsers(dest="cmd", required=True)
    a = sub.add_parser("approval-template", help="write an UNAPPROVED file inventory for human review")
    a.add_argument("kit", type=Path); a.add_argument("--tag", required=True); a.add_argument("--output", required=True, type=Path)
    a = sub.add_parser("pack", help="split a verified kit locally (no network)")
    a.add_argument("kit", type=Path); a.add_argument("--work", required=True, type=Path); a.add_argument("--part-size", type=int, default=DEFAULT_PART_SIZE)
    a = sub.add_parser("restore", help="verify volumes and restore an existing kit directory")
    a.add_argument("work", type=Path); a.add_argument("--output", required=True, type=Path)
    a = sub.add_parser("download", help="anonymous download of one exact public stable release")
    a.add_argument("--repo", required=True); a.add_argument("--tag", required=True); a.add_argument("--work", required=True, type=Path); a.add_argument("--output", required=True, type=Path)
    a = sub.add_parser("draft", help="upload only reviewed kit members to a newly-created draft")
    a.add_argument("--repo", required=True); a.add_argument("--kit", required=True, type=Path); a.add_argument("--approval", required=True, type=Path); a.add_argument("--work", required=True, type=Path); a.add_argument("--part-size", type=int, default=DEFAULT_PART_SIZE)
    a = sub.add_parser("verify-draft", help="download and verify the authenticated draft assets")
    a.add_argument("--repo", required=True); a.add_argument("--tag", required=True); a.add_argument("--work", required=True, type=Path); a.add_argument("--report", required=True, type=Path)
    a = sub.add_parser("promote", help="make a verified draft public; explicit opt-in required")
    a.add_argument("--repo", required=True); a.add_argument("--tag", required=True); a.add_argument("--report", required=True, type=Path); a.add_argument("--promote", action="store_true")
    args = p.parse_args()
    if args.cmd == "approval-template":
        sums = parse_checksums(args.kit.resolve(strict=True))
        if args.output.exists(): raise DistError("approval output already exists")
        args.output.write_text(json.dumps({"scope":"public-release-kit", "tag":args.tag, "approved":False,
                                           "reviewed_by":"", "files":sums,
                                           "review_notes":"Review every file's privacy, license and provenance before setting approved=true."}, indent=2, sort_keys=True)+"\n")
    elif args.cmd == "pack":
        pack(args.kit.resolve(strict=True), args.work.resolve(), args.part_size)
        print(f"Created split archive under {args.work}")
    elif args.cmd == "restore":
        manifest = read_manifest(args.work / MANIFEST_NAME)
        archive = args.work / ".restore.tar"
        verify_parts(args.work, manifest, archive)
        try: safe_extract(archive, args.output.resolve())
        finally: archive.unlink(missing_ok=True)
        print(f"Restored and verified kit: {args.output}")
    elif args.cmd == "download":
        manifest = fetch_release(args.repo, args.tag, args.work.resolve())
        archive = args.work / ".download.tar"
        verify_parts(args.work, manifest, archive)
        try: safe_extract(archive, args.output.resolve())
        finally: archive.unlink(missing_ok=True)
        print(f"Anonymous public release verified and restored: {args.output}")
    elif args.cmd == "draft": draft(args)
    elif args.cmd == "verify-draft": verify_draft(args)
    elif args.cmd == "promote": promote(args)


if __name__ == "__main__":
    try: main()
    except (DistError, OSError, subprocess.CalledProcessError, KeyError, json.JSONDecodeError) as exc:
        sys.exit(f"y900-full-release: {exc}")

#!/usr/bin/env bash
# Configure signed Dux / Y900 pacman repositories in a staged rootfs.
# Runs only inside the ARM64 rootfs build container or offline tests; never on Y900.
set -euo pipefail

die() { printf 'configure-pacman-repos: %s\n' "$*" >&2; exit 1; }
[[ $# == 1 ]] || die "usage: $0 ROOTFS_DIR"
rootfs_arg=$1
[[ $rootfs_arg == /* ]] || die 'ROOTFS_DIR must be an absolute path'
[[ $rootfs_arg != / ]] || die 'refusing ROOTFS_DIR=/'
[[ -d $rootfs_arg && ! -L $rootfs_arg ]] || die 'ROOTFS_DIR must be an existing, non-symlink directory'
rootfs=$(realpath -e -- "$rootfs_arg")
[[ $rootfs != / ]] || die 'refusing resolved ROOTFS_DIR=/'

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd -P)
keys_src="$repo/docs/pacman/keys"

python3 - "$rootfs" "$keys_src" <<'PY'
from __future__ import annotations

import os
import re
import stat
import subprocess
import sys
from pathlib import Path

root = Path(sys.argv[1])
keys_src = Path(sys.argv[2])

KEY_SPECS = {
    "dux-kidult226-pacman.asc": "9EF89E1A74CF61579F5C2D1A8A1D43BE97D62A27",
    "y900-pacman.asc": "FA4AD3B58D3840EC887B830A17631ED838728863",
}
REPOS = (
    (
        "dux-aarch64",
        "https://github.com/KIDult2226/dux-kidult226-pacman/releases/latest/download",
        "/etc/pacman.d/dux-aarch64.mirrors",
    ),
    (
        "y900-device",
        "https://github.com/KIDult2226/y900-pacman/releases/latest/download",
        "/etc/pacman.d/y900-device.mirrors",
    ),
)
MANAGED_BEGIN = "# BEGIN dux-repo-migrate"
MANAGED_END = "# END dux-repo-migrate"
MIRROR_MARKER = "# Managed by dux-repo-migrate"
TARGET_REPOS = {name for name, _, _ in REPOS}

def fail(message: str) -> None:
    raise SystemExit(f"configure-pacman-repos: {message}")

def ensure_dir(path: Path) -> None:
    if path == root:
        return
    rel = path.relative_to(root)
    current = root
    for part in rel.parts:
        current = current / part
        if current.is_symlink():
            fail(f"refusing symlinked rootfs directory: /{current.relative_to(root)}")
        if current.exists():
            if not current.is_dir():
                fail(f"expected directory in rootfs: /{current.relative_to(root)}")
        else:
            current.mkdir(mode=0o755)
            chmod_owner(current, 0o755)

def chmod_owner(path: Path, mode: int) -> None:
    os.chown(path, 0, 0)
    os.chown(path, 0, 0, follow_symlinks=False)
    os.chmod(path, mode)

def atomic_write(dest: Path, data: bytes, mode: int = 0o644) -> None:
    if not str(dest).startswith(str(root) + os.sep):
        fail(f"path escapes rootfs: {dest}")
    ensure_dir(dest.parent)
    if dest.is_symlink():
        fail(f"refusing symlinked destination: /{dest.relative_to(root)}")
    if dest.exists() and not dest.is_file():
        fail(f"destination is not a regular file: /{dest.relative_to(root)}")
    temp = dest.with_name(f".{dest.name}.configure-pacman.{os.getpid()}")
    if temp.exists() or temp.is_symlink():
        fail(f"temporary destination exists: /{temp.relative_to(root)}")
    fd = os.open(temp, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, mode)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
        os.chown(temp, 0, 0)
        os.chmod(temp, mode)
        os.replace(temp, dest)
    finally:
        if temp.exists():
            temp.unlink()

def check_key(filename: str, expected: str) -> bytes:
    source = keys_src / filename
    if source.is_symlink() or not source.is_file():
        fail(f"missing repository public key: {filename}")
    data = source.read_bytes()
    try:
        completed = subprocess.run(
            ["gpg", "--batch", "--with-colons", "--show-keys", str(source)],
            check=False, capture_output=True, text=True, timeout=30,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        fail(f"cannot inspect repository public key {filename}: {exc}")
    if completed.returncode != 0:
        fail(f"gpg rejected repository public key {filename}")
    fingerprints = [
        line.split(":")[9]
        for line in completed.stdout.splitlines()
        if line.startswith("fpr:") and len(line.split(":")) > 9
    ]
    if expected not in fingerprints:
        fail(f"{filename} does not contain expected primary fingerprint {expected}")
    return data

# Verify keys before writing any target files.
key_data = {name: check_key(name, fpr) for name, fpr in KEY_SPECS.items()}

conf_path = root / "etc/pacman.conf"
if conf_path.is_symlink() or not conf_path.is_file():
    fail("missing regular /etc/pacman.conf")
try:
    original = conf_path.read_text(encoding="utf-8")
except UnicodeDecodeError:
    fail("/etc/pacman.conf is not UTF-8")

def section_names(text: str) -> list[str]:
    names: list[str] = []
    for line in text.splitlines():
        stripped = line.lstrip()
        if stripped.startswith("#"):
            continue
        match = re.match(r"^\s*\[([^\]]+)\]\s*(?:#.*)?$", line)
        if match:
            names.append(match.group(1).strip())
    return names

lines = original.splitlines(keepends=True)
begins = [i for i, line in enumerate(lines) if line.strip() == MANAGED_BEGIN]
ends = [i for i, line in enumerate(lines) if line.strip() == MANAGED_END]
if bool(begins) != bool(ends) or len(begins) > 1 or len(ends) > 1 or (begins and begins[0] >= ends[0]):
    fail("incomplete existing dux-repo-migrate markers in /etc/pacman.conf")

managed_text = ""
if begins:
    managed_text = "".join(lines[begins[0]:ends[0] + 1])
managed_sections = set(section_names(managed_text))
outside_sections = [name for name in section_names(original) if name not in managed_sections]
if any(name in TARGET_REPOS for name in outside_sections):
    fail("target repository section exists outside the dux-repo-migrate block")
if "y900" in outside_sections or "y900-local" in outside_sections:
    fail("legacy [y900]/[y900-local] section is present; this builder expects a clean rootfs")

block_lines = [MANAGED_BEGIN + "\n"]
for name, _server, mirror_file in REPOS:
    block_lines += [
        f"[{name}]\n",
        "SigLevel = PackageRequired DatabaseRequired TrustedOnly\n",
        f"Include = {mirror_file}\n",
        "\n",
    ]
block_lines.append(MANAGED_END + "\n")
block = "".join(block_lines)

if begins:
    new_lines = lines[:begins[0]] + [block] + lines[ends[0] + 1:]
else:
    insert_at = None
    for index, line in enumerate(lines):
        stripped = line.lstrip()
        if stripped.startswith("#"):
            continue
        match = re.match(r"^\s*\[([^\]]+)\]\s*(?:#.*)?$", line)
        if match and match.group(1).strip() != "options":
            insert_at = index
            break
    if insert_at is None:
        if lines and not lines[-1].endswith("\n"):
            lines[-1] += "\n"
        new_lines = lines + (["\n"] if lines and lines[-1].strip() else []) + [block]
    else:
        new_lines = lines[:insert_at] + [block] + (["\n"] if insert_at and lines[insert_at - 1].strip() else []) + lines[insert_at:]
new_text = "".join(new_lines)
if new_text != original:
    atomic_write(conf_path, new_text.encode("utf-8"), 0o644)

for name, server, mirror_file in REPOS:
    rel = mirror_file.lstrip("/")
    mirror_data = f"{MIRROR_MARKER}\nServer = {server}\n".encode("utf-8")
    atomic_write(root / rel, mirror_data, 0o644)

for filename, data in key_data.items():
    atomic_write(root / "etc/pacman.d/keys" / filename, data, 0o644)

print("configure-pacman-repos: configured dux-aarch64 + y900-device (signed, TrustedOnly)")
PY
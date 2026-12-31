#!/usr/bin/env python3
"""Apply the reviewed, add-only TB522FU config delta to an offline rootfs."""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import re
import stat
import sys
import tempfile


def fail(message: str) -> "NoReturn":
    print(f"config-delta: ERROR: {message}", file=sys.stderr)
    raise SystemExit(2)


def parse_options(data: bytes, disable_sandbox: bool) -> tuple[bytes, bool]:
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError:
        fail("/etc/pacman.conf is not UTF-8")
    lines = text.splitlines(keepends=True)
    headers = [
        i for i, line in enumerate(lines)
        if re.fullmatch(r"\s*\[options\]\s*(?:#.*)?(?:\r?\n)?", line, re.IGNORECASE)
    ]
    if len(headers) != 1:
        fail("expected exactly one [options] section; refusing ambiguous config")
    start = headers[0]
    end = len(lines)
    for i in range(start + 1, len(lines)):
        if re.match(r"^\s*\[[^]]+\]", lines[i]):
            end = i
            break
    section = lines[start + 1:end]
    active = [line for line in section if not line.lstrip().startswith("#")]
    if any(re.match(r"^\s*EnableSandbox(?:\s|$)", line, re.IGNORECASE) for line in active):
        if disable_sandbox:
            fail("EnableSandbox conflicts with the requested DisableSandbox option; resolve manually")
        return data, False
    if any(re.match(r"^\s*DisableSandbox(?:\s|$)", line, re.IGNORECASE) for line in active):
        return data, True
    if not disable_sandbox:
        return data, False

    newline = "\r\n" if any(line.endswith("\r\n") for line in lines) else "\n"
    lines.insert(start + 1, f"DisableSandbox{newline}")
    return "".join(lines).encode("utf-8"), False


def safe_rootfs(path: str) -> Path:
    arg = Path(path)
    if not arg.is_absolute() or arg.is_symlink():
        fail("--rootfs must be an absolute, non-symlink path")
    try:
        root = arg.resolve(strict=True)
    except OSError as exc:
        fail(f"rootfs is unavailable: {exc}")
    if root == Path("/") or not root.is_dir():
        fail("refusing / or a non-directory rootfs")
    etc = root / "etc"
    marker = etc / "y900-arch-root"
    if etc.is_symlink() or not etc.is_dir() or marker.is_symlink() or not marker.is_file():
        fail("rootfs identity marker is missing or unsafe")
    marker_lines = marker.read_text(encoding="utf-8").splitlines()
    if "board=lenovo-tb522fu" not in marker_lines or "root=arch" not in marker_lines:
        fail("rootfs identity marker does not identify an Arch TB522FU root")
    return root


def atomic_replace(path: Path, data: bytes) -> None:
    st = path.stat(follow_symlinks=False)
    fd, temp_name = tempfile.mkstemp(prefix=f".{path.name}.y900-delta.", dir=path.parent)
    temp = Path(temp_name)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
        os.chmod(temp, stat.S_IMODE(st.st_mode), follow_symlinks=False)
        if (st.st_uid, st.st_gid) != (os.geteuid(), os.getegid()):
            if os.geteuid() != 0:
                fail(f"run --apply as root to preserve {path} ownership")
            os.chown(temp, st.st_uid, st.st_gid, follow_symlinks=False)
        os.replace(temp, path)
    finally:
        try:
            temp.unlink()
        except FileNotFoundError:
            pass


def reject_symlink_components(root: Path, path: Path) -> None:
    try:
        relative = path.relative_to(root)
    except ValueError:
        fail(f"path escapes rootfs: {path}")
    current = root
    for component in relative.parts[:-1]:
        current = current / component
        if current.is_symlink():
            fail(f"refusing symlinked target path component: {current}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rootfs", required=True, help="offline rootfs directory (never /)")
    parser.add_argument(
        "--target-kernel-no-landlock",
        action="store_true",
        help="explicitly attest that the staged target kernel has no Landlock; permits DisableSandbox",
    )
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check", action="store_true", help="report planned changes; do not write")
    mode.add_argument("--apply", action="store_true", help="add missing files/options; never overwrite")
    mode.add_argument("--verify", action="store_true", help="require all delta files and links")
    args = parser.parse_args()

    root = safe_rootfs(args.rootfs)
    etc = root / "etc"
    conf = etc / "pacman.conf"
    if conf.is_symlink() or not conf.is_file():
        fail("rootfs /etc/pacman.conf must be a regular non-symlink file")
    pacman_data, sandbox_present = parse_options(
        conf.read_bytes(), disable_sandbox=args.target_kernel_no_landlock
    )

    module = root / "usr/lib/modules"
    has_index_module = module.is_dir() and any(
        p.is_file() and not p.is_symlink()
        for p in module.glob("*/extra/tb522fu_sd.ko")
    )
    if not has_index_module:
        fail("staged kernel module */extra/tb522fu_sd.ko is missing; run after kernel staging")
    keyboard_unit = root / "usr/lib/systemd/system/tb522fu-keyboard-light.service"
    if keyboard_unit.is_symlink() or not keyboard_unit.is_file():
        fail("package-owned tb522fu-keyboard-light.service is missing; verify y900-porting-services staging")

    source_root = Path(__file__).resolve().parent / "overlay"
    relative_files = (
        "etc/systemd/system/tb522fu-module-index.service",
        "etc/systemd/system/tb522fu-module-index.service.d/30-coldplug.conf",
        "etc/systemd/system/upower.service.d/10-wait-battery-ready.conf",
    )
    planned: list[tuple[Path, bytes]] = []
    for rel in relative_files:
        source = source_root / rel
        if source.is_symlink() or not source.is_file():
            fail(f"reviewed template is missing or unsafe: {rel}")
        dest = root / rel
        reject_symlink_components(root, dest)
        if dest.exists() or dest.is_symlink():
            if dest.is_symlink() or not dest.is_file():
                fail(f"target is not a regular file; refusing: {dest}")
            if dest.read_bytes() != source.read_bytes():
                fail(f"target differs from reviewed template; refusing overwrite: {dest}")
        else:
            planned.append((dest, source.read_bytes()))

    links = (
        (
            root / "etc/systemd/system/systemd-modules-load.service.wants/tb522fu-module-index.service",
            "/etc/systemd/system/tb522fu-module-index.service",
        ),
        (
            root / "etc/systemd/system/systemd-backlight@leds:lenovo:white:kbd_backlight.service.wants/tb522fu-keyboard-light.service",
            "/usr/lib/systemd/system/tb522fu-keyboard-light.service",
        ),
    )
    missing_links: list[tuple[Path, str]] = []
    for link, target in links:
        reject_symlink_components(root, link)
        if link.exists() or link.is_symlink():
            if not link.is_symlink() or os.readlink(link) != target:
                fail(f"existing startup link conflicts; refusing overwrite: {link}")
        else:
            missing_links.append((link, target))

    sandbox_needed = args.target_kernel_no_landlock and not sandbox_present
    changes = int(sandbox_needed) + len(planned) + len(missing_links)
    if args.verify:
        if sandbox_needed or planned or missing_links:
            fail("one or more reviewed config delta entries are absent")
        print("PASS: requested config delta entries match")
        return 0
    if args.check:
        print(f"planned missing entries: {changes}; no files changed")
        if sandbox_needed:
            print("  + /etc/pacman.conf: [options] DisableSandbox")
        for dest, _ in planned:
            print(f"  + /{dest.relative_to(root)}")
        for link, target in missing_links:
            print(f"  + /{link.relative_to(root)} -> {target}")
        return 0
    if changes == 0:
        print("unchanged: reviewed config delta already present")
        return 0

    # Preflight above checks all conflicts before the first write. Only the named
    # pacman config, three templates and two wants symlinks can be added/changed.
    for dest, data in planned:
        dest.parent.mkdir(mode=0o755, parents=True, exist_ok=True)
        reject_symlink_components(root, dest)
        fd, temp_name = tempfile.mkstemp(prefix=f".{dest.name}.y900-delta.", dir=dest.parent)
        temp = Path(temp_name)
        try:
            with os.fdopen(fd, "wb") as stream:
                stream.write(data)
                stream.flush()
                os.fsync(stream.fileno())
            os.chmod(temp, 0o644, follow_symlinks=False)
            if os.geteuid() == 0:
                os.chown(temp, 0, 0, follow_symlinks=False)
            os.replace(temp, dest)
        finally:
            try:
                temp.unlink()
            except FileNotFoundError:
                pass

    if sandbox_needed:
        atomic_replace(conf, pacman_data)
    for link, target in missing_links:
        link.parent.mkdir(mode=0o755, parents=True, exist_ok=True)
        reject_symlink_components(root, link)
        if link.parent.is_symlink() or link.exists() or link.is_symlink():
            fail(f"startup link path changed during apply; refusing: {link}")
        os.symlink(target, link)
    print(f"applied: added {changes} missing config entries; no existing file overwritten")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

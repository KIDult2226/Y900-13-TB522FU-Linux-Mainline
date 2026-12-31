#!/usr/bin/env python3
"""Prepare a TB522FU full image offline. No device access unless the flash subcommand is used."""
import argparse
import csv
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
KIT = HERE.parents[1]
SIZE = 32 * 1024**3
ROOT = "rootfs.ext4.zst"
BOOT = "boot_b.img"
FW = "usr/lib/firmware"


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(2**20), b""):
            h.update(chunk)
    return h.hexdigest()


def verify(kit):
    """Only operate on a complete, matching kit. Authenticate the outer artifact separately."""
    files = set()
    for line in (kit / "SHA256SUMS").read_text().splitlines():
        match = re.fullmatch(r"([a-f0-9]{64})  ([a-zA-Z0-9_./+-]+)", line)
        if not match:
            raise ValueError("bad checksum record")
        sha, name = match.groups()
        path = kit / name
        if (name in files or not path.is_file() or path.is_symlink()
                or path.resolve() != path or not path.is_relative_to(kit)
                or Path(name).is_absolute() or ".." in Path(name).parts or str(Path(name)) != name):
            raise ValueError(f"invalid kit member: {name}")
        if digest(path) != sha:
            raise ValueError(f"checksum mismatch: {name}")
        files.add(name)
    required = {ROOT, BOOT, "power-mode.txt", "ppd.json", "revision.txt",
                "flash/arch/build-qdl-rs-patched.sh",
                "flash/arch/qdl-rs-patches/0001-verified-gpt-and-bounded-reads.patch",
                "packages.txt", "kernel.json", "packages.json",
                "flash/arch/flash-full.py", "flash/arch/install-full.py",
                "flash/arch/make-firmware-overlay.sh", "flash/arch/firmware-manifest.tsv"}
    if not required <= files:
        raise ValueError(f"incomplete kit: {sorted(required - files)}")


def run(*args, cwd=None, stdin=None):
    proc = subprocess.run(args, input=stdin, text=True, capture_output=True, cwd=cwd,
                          env={**os.environ, "LC_ALL": "C"})
    if proc.returncode:
        raise ValueError(f"{args[0]} failed ({proc.returncode}): {proc.stderr[-500:]} {proc.stdout[-500:]}")
    return proc.stdout


def inject(image, directory, manifest):
    # debugfs reports some command failures with exit code 0. Verify every write by dumping it.
    entries = {}
    with manifest.open() as f:
        for row in csv.DictReader(f, delimiter="\t"):
            name = row["target"]
            if (not re.fullmatch(r"[a-zA-Z0-9_+.-]+(?:/[a-zA-Z0-9_+.-]+)*", name)
                    or {"..", "."}.intersection(name.split("/")) or name in entries):
                raise ValueError("invalid firmware target")
            src = directory / FW / name
            if src.resolve() != src or src.stat().st_size != int(row["bytes"]) or digest(src) != row["sha256"]:
                raise ValueError(f"unverified firmware: {name}")
            entries[name] = row["sha256"]
    if not entries:
        raise ValueError("empty firmware manifest")
    dirs = {parent for name in entries for parent in Path(FW, name).parents if parent != Path(".")}
    commands = []
    for d in sorted(dirs, key=lambda p: (len(p.parts), str(p))):
        # Existing dirs are common (public CDSP and audio files). mkdir never replaces them.
        commands.append(f"mkdir /{d}")
    for name in entries:
        path = f"/{FW}/{name}"
        commands.extend([f"rm {path}", f"write {path[1:]} {path}",
                         f"set_inode_field {path} uid 0", f"set_inode_field {path} gid 0",
                         f"set_inode_field {path} mode 0100644"])
    run("debugfs", "-w", "-f", "-", image, cwd=directory, stdin="\n".join(commands) + "\n")
    run("debugfs", "-f", "-", image, cwd=directory,
        stdin="".join(f"dump /{FW}/{name} check-{i}\n" for i, name in enumerate(entries)))
    for i, (name, expected) in enumerate(entries.items()):
        if digest(directory / f"check-{i}") != expected:
            raise ValueError(f"firmware readback mismatch: {name}")
    print(f"Firmware verified: {len(entries)} files")


def verify_image_firmware(image, manifest):
    """Check all manifest assets already embedded by rootfs-full without dumping a vendor tree."""
    entries = []
    with manifest.open() as f:
        for row in csv.DictReader(f, delimiter="\t"):
            name = row["target"]
            if (not re.fullmatch(r"[a-zA-Z0-9_+.-]+(?:/[a-zA-Z0-9_+.-]+)*", name)
                    or {"..", "."}.intersection(name.split("/"))):
                raise ValueError("invalid firmware target")
            entries.append((name, int(row["bytes"]), row["sha256"]))
    if not entries:
        raise ValueError("empty firmware manifest")
    with tempfile.TemporaryDirectory(prefix=".tb522fu-fw-check-") as tmp:
        root = Path(tmp)
        commands = "".join(f"dump /{FW}/{name} check-{i}\n" for i, (name, _, _) in enumerate(entries))
        run("debugfs", "-f", "-", image, cwd=root, stdin=commands)
        for i, (name, size, expected) in enumerate(entries):
            path = root / f"check-{i}"
            # debugfs writes relative to its current directory; run it from the scratch dir.
            if not path.is_file() or path.stat().st_size != size or digest(path) != expected:
                raise ValueError(f"embedded firmware missing or mismatched: {name}")
    print(f"Embedded firmware verified: {len(entries)} files")


def prepare(kit, vendor, output):
    if (vendor is not None and not vendor.is_dir()) or output.exists() or output.is_symlink():
        raise ValueError("vendor must be an extracted directory when supplied; output must be unused")
    verify(kit)
    tools = kit / "flash/arch"
    with tempfile.TemporaryDirectory(prefix=".tb522fu-", dir=output.parent) as tmp:
        stage = Path(tmp).resolve()
        image = stage / "root.ext4"
        manifest = tools / "firmware-manifest.tsv"
        run("zstd", "-dq", "--sparse", kit / ROOT, "-o", image)
        if image.stat().st_size != SIZE:
            raise ValueError("unexpected expanded image size")
        if run("debugfs", "-R", "cat /etc/y900-arch-root", image).strip() != "board=lenovo-tb522fu\nroot=arch":
            raise ValueError("wrong root marker")
        if run("blkid", "-p", "-o", "value", "-s", "LABEL", image).strip() != "arch":
            raise ValueError("wrong filesystem label")
        run("e2fsck", "-fn", image)
        run("tune2fs", "-U", "random", image)
        if vendor is None:
            verify_image_firmware(image, manifest)
        else:
            overlay = stage / "fw"
            subprocess.run(["bash", tools / "make-firmware-overlay.sh", vendor, overlay],
                           env={**os.environ, "MANIFEST": str(manifest)}, check=True)
            inject(image, overlay, manifest)
        run("e2fsck", "-fn", image)
        image.chmod(0o600)
        os.link(image, output)  # same directory: atomic creation, never overwrite an existing image
    print(f"Prepared {output}; keep this device-specific image private.", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("action", choices=("verify", "prepare", "flash"))
    parser.add_argument("--vendor", type=Path, help="optional extracted stock vendor/ for legacy/custom kits")
    parser.add_argument("--output", type=Path, help="new local ext4 image")
    args, sep, tail = sys.argv[1:], False, []
    if "--" in args:
        pos = args.index("--")
        args, sep, tail = args[:pos], True, args[pos + 1:]
    opts = parser.parse_args(args)
    if opts.action != "flash" and sep:
        parser.error("only flash accepts arguments after --")
    if opts.action == "verify":
        verify(KIT)
        print("Kit checksums OK")
        return
    if not opts.output:
        parser.error("--output is required")
    if opts.action == "flash" and (not tail or any(a.startswith(("--root", "--boot-image")) for a in tail)):
        parser.error("pass flash-full.py options after -- (image arguments are supplied automatically)")
    output = opts.output.absolute()
    prepare(KIT, opts.vendor.resolve() if opts.vendor else None, output)
    if opts.action == "flash":
        subprocess.run([sys.executable, HERE / "flash-full.py", *tail,
                        "--root-image", output, "--boot-image", KIT / BOOT], check=True)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        sys.exit(f"install-full: {exc}")

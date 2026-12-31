#!/usr/bin/env python3
"""Stage a complete Y900 portable kernel release for offline rootfs assembly."""
from __future__ import annotations

import argparse
import gzip
import hashlib
import json
import os
import re
import shutil
import stat
import struct
import subprocess
import sys
import tarfile
import tempfile
from pathlib import Path, PurePosixPath

REPO = "KIDult2226/linux"
API = "https://api.github.com/repos/{repo}/releases"
CORE = ("Image", "initramfs.cpio.gz", "modules.tar.gz", "sm8750-lenovo-y900-acm.dtb", "SHA256SUMS")
COMPANIONS = (
    "activate", "activate.template", "install-npu-bundle.sh", "cdsp-session.sh",
    "fw.sha256", "tb522fu-cdsp-enable.ko", "tb522fu-cdsp-enable.note",
    "activate-iris.sh", "tb522fu-iris-loom10.service", "tb522fu-camera-loom10.service",
    "tb522fu-aon-cam.service", "70-tb522fu-aon-cam.rules", "tb522fu-gaze-awake",
    "y900-pm3-read-pon", "y900-pm3-pon.service",
)
OPTIONAL = (
    "60-persistent-v4l.rules", "71-y900-cam-icp-no-uaccess.rules",
    "90-y900-cam-icp.rules", "90-y900-cam-icp.conf", "y900-camera-icp-fw.tar.zst",
    "runtime-modules.tar.gz",
)
ASSET_NAME = re.compile(r"^[A-Za-z0-9._+-]+$")
BOOT_SIZE = 96 * 1024 * 1024
PRIVATE_MARKERS = (
    re.compile(rb"-----BEGIN (?:RSA |EC |OPENSSH )?PRIVATE KEY-----"),
    re.compile(rb"\b(?:gh[pousr]_[A-Za-z0-9]{30,}|AKIA[0-9A-Z]{16})\b"),
)
HOME_PATH = re.compile(rb"/home/([A-Za-z0-9_.-]+)/")
BUILD_ID = re.compile(rb"Linux version [^\x00\r\n]{1,300} \(([A-Za-z0-9_.-]+)@([A-Za-z0-9_.-]+)\)")
SAFE_KERNEL_BUILD_USER = "y900"
SAFE_KERNEL_BUILD_HOST = "y900-build"
ALLOWED_KERNEL_BUILDERS = {f"{SAFE_KERNEL_BUILD_USER}@{SAFE_KERNEL_BUILD_HOST}"}
# These were present in the read-only TB522FU runtime inventory. A complete
# release must retain the five Q6APM/PRM modules plus the device companions;
# a trimmed "exact" module subset is not a boot-ready kernel delivery.
REQUIRED_DEVICE_MODULES = frozenset((
    "snd-q6apm.ko", "q6apm-dai.ko", "q6apm-lpass-dais.ko",
    "q6prm.ko", "q6prm-clocks.ko", "tb522fu_pen_charger.ko",
    "camera_qcs9100.ko", "tb522fu_aon_cam.ko", "tb522fu-cdsp-enable.ko",
    "tb522fu_gaze.ko", "tb522fu-iris-enable.ko", "tb522fu_rear_capture.ko",
    "tb522fu_sd.ko", "tb522fu_vi.ko",
))


def safe_name(name: str) -> bool:
    return bool(ASSET_NAME.fullmatch(name)) and name not in {".", ".."}


def require_device_modules(paths: list[str]) -> None:
    found = {PurePosixPath(path).name for path in paths}
    missing = sorted(REQUIRED_DEVICE_MODULES - found)
    if missing:
        raise ValueError("complete TB522FU module archive is missing: " + ", ".join(missing))


def checksum_map(text: str) -> dict[str, str]:
    out: dict[str, str] = {}
    for line in text.splitlines():
        match = re.fullmatch(r"([0-9a-fA-F]{64})  ?\*?(.+)", line)
        if not match:
            continue
        name = match.group(2).removeprefix("./")
        if name in out:
            raise ValueError(f"duplicate checksum entry: {name}")
        out[name] = match.group(1).lower()
    return out


def select_release(releases: list[dict], want: str | None) -> tuple[dict, str, str]:
    for release in releases:
        if not isinstance(release, dict) or release.get("draft"):
            continue
        tag = release.get("tag_name", "")
        if not isinstance(tag, str) or not safe_name(tag) or (want and tag != want):
            continue
        assets = {a.get("name"): a for a in release.get("assets", []) if isinstance(a, dict)}
        boot = f"boot_b-{tag}.img"
        if boot not in assets:
            choices = sorted(n for n in assets if isinstance(n, str) and n.startswith("boot_b-") and n.endswith(".img"))
            boot = next((n for n in choices if "universal" in n), choices[0] if choices else "")
        users = sorted(n for n in assets if isinstance(n, str) and re.fullmatch(r"y900-.*userspace-.*\.tar\.gz", n))
        if boot and users and all(n in assets for n in CORE + COMPANIONS):
            if want and release.get("tag_name") != want:
                continue
            return release, boot, next((n for n in users if "stylus" not in n), users[0])
    raise ValueError(f"no complete portable kernel release found" + (f" for tag {want}" if want else ""))


def api_json(url: str) -> object:
    # curl uses the distro trust store and proxy environment consistently,
    # unlike some Python builds that ship without a configured CA bundle.
    raw = subprocess.run(
        ["curl", "-fLsS", "--retry", "3", "--connect-timeout", "15", "--max-time", "120",
         "-H", "Accept: application/vnd.github+json", "-H", "User-Agent: y900-stage-kernel", url],
        check=True, stdout=subprocess.PIPE,
    ).stdout
    return json.loads(raw)


def download(url: str, dest: Path, *, repo: str, tag: str, name: str) -> None:
    dest.parent.mkdir(parents=True, exist_ok=True)
    tmp = dest.with_name(dest.name + ".part")
    try:
        try:
            subprocess.run(
                ["curl", "-fLsS", "--retry", "3", "--connect-timeout", "15", "--max-time", "1800",
                 "-H", "User-Agent: y900-stage-kernel", "-o", str(tmp), url],
                check=True,
            )
            os.replace(tmp, dest)
        except subprocess.CalledProcessError:
            # Some proxy paths terminate large browser_download_url transfers;
            # gh uses the same public release asset via GitHub's API endpoint.
            if not shutil.which("gh"):
                raise
            tmp.unlink(missing_ok=True)
            subprocess.run(
                ["gh", "release", "download", tag, "--repo", repo, "--pattern", name,
                 "--dir", str(dest.parent), "--clobber"],
                check=True,
            )
            if not dest.is_file():
                raise ValueError(f"gh completed without producing {dest}")
    finally:
        tmp.unlink(missing_ok=True)


def verify(path: Path, expected: str) -> str:
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    got = h.hexdigest()
    if got != expected:
        raise ValueError(f"SHA-256 mismatch for {path.name}: expected {expected}, got {got}")
    return got


def copy_public_cdsp(source_dir: Path, fw_manifest: Path, destination: Path) -> dict[str, dict[str, int | str]]:
    """Install the repo's public TB522FU CDSP files, pinned by release fw.sha256."""
    expected = checksum_map(fw_manifest.read_text(encoding="utf-8"))
    names = sorted(n for n in expected if re.fullmatch(r"cdsp(?:_dtb)?\.[A-Za-z0-9.]+", n))
    local = {}
    for p in source_dir.glob("cdsp*"):
        if p.is_symlink():
            raise ValueError(f"refusing symlinked public CDSP source: {p.name}")
        if p.is_file():
            local[p.name] = p
    if not names:
        raise ValueError("release fw.sha256 contains no CDSP firmware entries")
    if set(names) != set(local):
        raise ValueError(
            "public firmware/npu CDSP set does not match release fw.sha256; "
            f"missing={sorted(set(names) - set(local))}, extra={sorted(set(local) - set(names))}"
        )
    result: dict[str, dict[str, int | str]] = {}
    for name in names:
        digest = expected[name]
        verify(local[name], digest)
        if identity_findings(local[name].read_bytes()):
            raise ValueError(f"public CDSP source contains private identity markers: {name}")
        target = destination / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(local[name], target)
        target.chmod(0o644)
        result[name] = {"sha256": digest, "size": target.stat().st_size}
    return result


def check_overlay_conflicts(overlay: Path, package_root: Path, base_overlay: Path) -> list[dict[str, str]]:
    """Allow only byte-identical collisions with packaged/base-rootfs files."""
    collisions: list[dict[str, str]] = []
    package_dirs = [p for p in package_root.iterdir() if p.is_dir()] if package_root.is_dir() else []
    sources = [("flash/arch/overlay", base_overlay)]
    for relpath in sorted(p for p in overlay.rglob("*") if p.is_file()):
        rel = relpath.relative_to(overlay)
        digest = hashlib.sha256(relpath.read_bytes()).hexdigest()
        mode = stat.S_IMODE(relpath.stat().st_mode)
        for label, base in sources:
            other = base / rel
            if other.is_file():
                if (other.is_symlink() or hashlib.sha256(other.read_bytes()).hexdigest() != digest or
                        stat.S_IMODE(other.stat().st_mode) != mode):
                    raise ValueError(f"kernel overlay conflicts with {label}/{rel.as_posix()}")
                collisions.append({"path": rel.as_posix(), "owner": label, "sha256": digest, "mode": f"{mode:04o}"})
        for package in package_dirs:
            other = package / rel
            if other.is_file():
                if (other.is_symlink() or hashlib.sha256(other.read_bytes()).hexdigest() != digest or
                        stat.S_IMODE(other.stat().st_mode) != mode):
                    raise ValueError(f"kernel overlay conflicts with package {package.name}: {rel.as_posix()}")
                collisions.append({"path": rel.as_posix(), "owner": f"packages/{package.name}",
                                   "sha256": digest, "mode": f"{mode:04o}"})
    return collisions


def identity_findings(data: bytes) -> list[str]:
    findings = []
    if any(rx.search(data) for rx in PRIVATE_MARKERS):
        findings.append("credential-or-private-key-marker")
    home_users = {m.group(1).decode("ascii", "ignore").lower() for m in HOME_PATH.finditer(data)}
    generic_build_users = {"buildslave", "buildbot", "builder", "runner", "github"}
    if home_users - generic_build_users:
        findings.append("personal-home-path")
    for match in BUILD_ID.finditer(data):
        builder = (match.group(1) + b"@" + match.group(2)).decode("ascii", "ignore")
        if builder not in ALLOWED_KERNEL_BUILDERS:
            findings.append("kernel-builder-user-or-host")
            break
    return findings


def _archive_member_path(name: str) -> None:
    p = PurePosixPath(name)
    parts = [part for part in p.parts if part not in ("", ".")]
    if p.is_absolute() or not parts or ".." in parts:
        raise ValueError(f"unsafe archive member path: {name!r}")


def audit_gzip_tar(path: Path) -> list[str]:
    findings: set[str] = set()
    with tarfile.open(path, "r:gz") as tf:
        for member in tf:
            _archive_member_path(member.name)
            if not (member.isdir() or member.isfile()):
                raise ValueError(f"unsafe archive member type: {member.name!r}")
            if member.isfile():
                stream = tf.extractfile(member)
                if stream:
                    findings.update(identity_findings(stream.read()))
    return sorted(findings)


def audit_zstd_tar(path: Path) -> list[str]:
    proc = subprocess.Popen(["zstd", "-q", "-dc", str(path)], stdout=subprocess.PIPE)
    assert proc.stdout is not None
    findings: set[str] = set()
    try:
        with tarfile.open(fileobj=proc.stdout, mode="r|") as tf:
            for member in tf:
                _archive_member_path(member.name)
                if not (member.isdir() or member.isfile()):
                    raise ValueError(f"unsafe archive member type: {member.name!r}")
                if member.isfile():
                    stream = tf.extractfile(member)
                    if stream:
                        findings.update(identity_findings(stream.read()))
    finally:
        proc.stdout.close()
    if proc.wait() != 0:
        raise ValueError(f"could not inspect zstd tar archive: {path.name}")
    return sorted(findings)


def audit_release_identity(paths: dict[str, Path]) -> list[str]:
    """Find private key/token markers and explicit kernel build identity/path strings."""
    findings: set[str] = set()
    for name, path in paths.items():
        if name.endswith(".tar.gz"):
            findings.update(audit_gzip_tar(path))
        elif name.endswith(".tar.zst"):
            findings.update(audit_zstd_tar(path))
        elif name == "initramfs.cpio.gz":
            findings.update(inspect_newc(path)["identity_findings"])
        else:
            findings.update(identity_findings(path.read_bytes()))
    return sorted(findings)


def read_exact(stream, size: int) -> bytes:
    data = stream.read(size)
    if len(data) != size:
        raise ValueError("truncated initramfs CPIO archive")
    return data


def inspect_newc(path: Path) -> dict:
    """Read a gzip-compressed newc CPIO without extracting any member."""
    root_id = None
    module_sha = None
    identity: set[str] = set()
    seen: set[str] = set()
    position = 0
    total = 0
    entries = 0
    with gzip.open(path, "rb") as stream:
        while True:
            header = read_exact(stream, 110)
            if header[:6] not in (b"070701", b"070702"):
                raise ValueError("initramfs is not a supported newc CPIO archive")
            try:
                fields = [int(header[6 + i * 8:14 + i * 8], 16) for i in range(13)]
            except ValueError as exc:
                raise ValueError("invalid CPIO numeric field") from exc
            mode, size, name_size = fields[1], fields[6], fields[11]
            if name_size < 1 or name_size > 4096 or size > 512 * 1024 * 1024:
                raise ValueError("unreasonable CPIO member size")
            position += 110
            raw_name = read_exact(stream, name_size)
            position += name_size
            if not raw_name.endswith(b"\0"):
                raise ValueError("unterminated CPIO member name")
            name = raw_name[:-1].decode("utf-8", "surrogateescape")
            pad = (-position) % 4
            if pad:
                read_exact(stream, pad)
                position += pad
            if name == "TRAILER!!!":
                break
            p = PurePosixPath(name)
            parts = [part for part in p.parts if part not in ("", ".")]
            if p.is_absolute() or not parts or ".." in parts:
                raise ValueError(f"unsafe initramfs CPIO member path: {name!r}")
            name = "/".join(parts)
            if name in seen:
                raise ValueError(f"duplicate initramfs CPIO member: {name}")
            seen.add(name)
            total += size
            if total > 1024 * 1024 * 1024:
                raise ValueError("initramfs expands beyond 1 GiB")
            payload = read_exact(stream, size)
            position += size
            pad = (-position) % 4
            if pad:
                read_exact(stream, pad)
                position += pad
            entries += 1
            identity.update(identity_findings(payload))
            if name == "etc/y900-root-id":
                root_id = payload.strip()
            elif name == "modules.tar.gz":
                module_sha = hashlib.sha256(payload).hexdigest()
        if entries < 1:
            raise ValueError("empty initramfs CPIO archive")
    return {"root_id": root_id, "modules_sha256": module_sha,
            "entry_count": entries, "identity_findings": sorted(identity)}


def verify_boot_contract(boot: Path, image: Path, initramfs: Path, modules: Path) -> dict:
    """Verify the boot header, exact kernel/initramfs payloads and portable root contract."""
    with boot.open("rb") as stream:
        header = read_exact(stream, 4096)
        if header[:8] != b"ANDROID!":
            raise ValueError("portable boot_b is not an Android boot image")
        kernel_size = struct.unpack_from("<I", header, 8)[0]
        ramdisk_size = struct.unpack_from("<I", header, 12)[0]
        version = struct.unpack_from("<I", header, 40)[0]
        if version != 4 or ramdisk_size != 0:
            raise ValueError(f"unexpected portable boot header v{version}, ramdisk={ramdisk_size}")
        if kernel_size != image.stat().st_size:
            raise ValueError("boot_b kernel size does not match Image asset")
        stream.seek(4096)
        with image.open("rb") as kernel:
            if hashlib.sha256(stream.read(kernel_size)).digest() != hashlib.sha256(kernel.read()).digest():
                raise ValueError("boot_b embedded kernel does not match Image asset")
    image_bytes = image.read_bytes()
    initramfs_bytes = initramfs.read_bytes()
    if image_bytes.find(initramfs_bytes) < 0:
        raise ValueError("release initramfs is not embedded in the boot kernel Image")
    init = inspect_newc(initramfs)
    if init["root_id"] != b"portable":
        raise ValueError(f"initramfs root id is not portable: {init['root_id']!r}")
    module_sha = hashlib.sha256(modules.read_bytes()).hexdigest()
    if init["modules_sha256"] != module_sha:
        raise ValueError("initramfs embedded modules.tar.gz does not match release modules.tar.gz")
    return {"android_header_version": version, "kernel_size": kernel_size,
            "external_ramdisk_size": ramdisk_size, "embedded_initramfs": True,
            "portable_root_id": "portable", "module_archive_sha256": module_sha,
            "initramfs_entries": init["entry_count"]}


def extract_safe(archive: Path, root: Path) -> list[str]:
    """Extract only regular files/directories with relative, normalized names."""
    with tarfile.open(archive, "r:gz") as tf:
        members = tf.getmembers()
        checked = []
        seen: set[tuple[str, ...]] = set()
        for m in members:
            p = PurePosixPath(m.name)
            parts = [part for part in p.parts if part not in ("", ".")]
            if p.is_absolute() or not parts or ".." in parts or not (m.isdir() or m.isfile()):
                raise ValueError(f"unsafe archive member: {m.name!r}")
            key = tuple(parts)
            if key in seen:
                raise ValueError(f"duplicate archive member: {m.name!r}")
            seen.add(key)
            checked.append((m, Path(*parts)))
        for m, rel in checked:
            target = root / rel
            if m.isdir():
                target.mkdir(parents=True, exist_ok=True)
                target.chmod(m.mode & 0o755)
            else:
                target.parent.mkdir(parents=True, exist_ok=True)
                source = tf.extractfile(m)
                if source is None:
                    raise ValueError(f"cannot read archive member: {m.name}")
                with source, target.open("wb") as out:
                    shutil.copyfileobj(source, out)
                target.chmod(m.mode & 0o755)
    return [str(rel) for _, rel in checked if _.isfile()]


def extract_safe_zstd(archive: Path, root: Path) -> list[str]:
    """Extract only regular files/directories from a zstd-compressed tar safely."""
    proc = subprocess.Popen(["zstd", "-q", "-dc", str(archive)], stdout=subprocess.PIPE)
    assert proc.stdout is not None
    checked = []
    try:
        with tarfile.open(fileobj=proc.stdout, mode="r|") as tf:
            for m in tf:
                p = PurePosixPath(m.name)
                parts = [part for part in p.parts if part not in ("", ".")]
                if p.is_absolute() or not parts or ".." in parts or not (m.isdir() or m.isfile()):
                    raise ValueError(f"unsafe archive member: {m.name!r}")
                rel = Path(*parts)
                target = root / rel
                if m.isdir():
                    target.mkdir(parents=True, exist_ok=True)
                    target.chmod(m.mode & 0o755)
                else:
                    target.parent.mkdir(parents=True, exist_ok=True)
                    source = tf.extractfile(m)
                    if source is None:
                        raise ValueError(f"cannot read archive member: {m.name}")
                    with source, target.open("wb") as out:
                        shutil.copyfileobj(source, out)
                    target.chmod(m.mode & 0o755)
                    checked.append(str(rel))
    finally:
        proc.stdout.close()
    if proc.wait() != 0:
        raise ValueError(f"could not extract zstd tar archive: {archive.name}")
    return checked


def stage(args: argparse.Namespace) -> None:
    repo = args.repo
    cache = Path(args.cache).expanduser()
    cache.mkdir(parents=True, exist_ok=True)
    if args.offline:
        if not args.kernel_tag:
            raise ValueError("--offline requires --kernel-tag")
        metadata = json.loads((cache / f"release-{args.kernel_tag}.json").read_text())
        release, boot, userspace = select_release([metadata], args.kernel_tag)
    else:
        endpoint = API.format(repo=repo)
        url = f"{endpoint}/tags/{args.kernel_tag}" if args.kernel_tag else endpoint + "?per_page=100"
        data = api_json(url)
        if isinstance(data, dict):
            data = [data]
        if not isinstance(data, list):
            raise ValueError("GitHub Releases API returned an unexpected response")
        release, boot, userspace = select_release(data, args.kernel_tag)
        (cache / f"release-{release['tag_name']}.json").write_text(json.dumps(release, indent=2) + "\n")
    tag = release["tag_name"]
    assets = {a["name"]: a for a in release["assets"]}
    selected = [boot, *CORE, userspace, *COMPANIONS, *(n for n in OPTIONAL if n in assets)]
    sums_path = cache / tag / "SHA256SUMS"
    if not sums_path.is_file():
        download(assets["SHA256SUMS"]["browser_download_url"], sums_path,
                 repo=repo, tag=tag, name="SHA256SUMS")
    sums = checksum_map(sums_path.read_text(encoding="utf-8"))
    missing = [n for n in selected if n != "SHA256SUMS" and n not in sums]
    if missing:
        raise ValueError("SHA256SUMS lacks required entries: " + ", ".join(missing))
    paths: dict[str, Path] = {"SHA256SUMS": sums_path}
    for name in selected:
        if name == "SHA256SUMS":
            continue
        if not safe_name(name):
            raise ValueError(f"unsafe release asset name: {name!r}")
        path = cache / tag / name
        if not path.is_file() or verify(path, sums[name]) != sums[name]:
            if args.offline:
                raise ValueError(f"offline cache missing or corrupt: {path}")
            download(assets[name]["browser_download_url"], path,
                     repo=repo, tag=tag, name=name)
        verify(path, sums[name])
        paths[name] = path
    boot_contract = verify_boot_contract(paths[boot], paths["Image"], paths["initramfs.cpio.gz"], paths["modules.tar.gz"])
    identity_warnings = audit_release_identity(paths)
    if identity_warnings and not args.allow_build_identity:
        raise ValueError(
            "release privacy gate failed: " + ", ".join(identity_warnings) +
            "; inspect the public kernel build metadata, then pass --allow-build-identity only if you accept it"
        )
    if paths[boot].stat().st_size != BOOT_SIZE:
        raise ValueError(f"portable boot_b must be exactly 96 MiB; got {paths[boot].stat().st_size}")

    output = Path(args.output).expanduser().absolute()
    if output.exists() and any(output.iterdir()):
        raise ValueError(f"output directory must be empty: {output}")
    output.mkdir(parents=True, exist_ok=True)
    (output / "overlay").mkdir()
    shutil.copyfile(paths[boot], output / "boot_b.img")
    overlay = output / "overlay"
    modules_root = overlay
    module_files = extract_safe(paths["modules.tar.gz"], modules_root)
    runtime_module_files = []
    if "runtime-modules.tar.gz" in paths:
        runtime_module_files = extract_safe(paths["runtime-modules.tar.gz"], modules_root)
    require_device_modules(module_files + runtime_module_files)
    if not any(re.fullmatch(r"(?:usr/)?lib/modules/[^/]+/modules\.dep", p) for p in module_files):
        # modules.dep is generated by depmod; modules.order is the reliable release signal.
        if not any(re.fullmatch(r"(?:usr/)?lib/modules/[^/]+/modules\.order", p) for p in module_files):
            raise ValueError("modules archive has no recognizable /usr/lib/modules/<release> tree")
    krels = {m.group(1) for p in module_files if (m := re.fullmatch(r"(?:usr/)?lib/modules/([^/]+)/modules\.order", p))}
    if len(krels) != 1:
        raise ValueError(f"expected exactly one kernel module tree, found {sorted(krels)}")
    krel = next(iter(krels))
    (overlay / "boot/dtbs/qcom").mkdir(parents=True, exist_ok=True)
    shutil.copyfile(paths["Image"], overlay / "boot/Image")
    shutil.copyfile(paths["sm8750-lenovo-y900-acm.dtb"], overlay / "boot/dtbs/qcom/sm8750-lenovo-y900-acm.dtb")
    userspace_files = extract_safe(paths[userspace], overlay)
    camera_icp_files = extract_safe_zstd(paths["y900-camera-icp-fw.tar.zst"], overlay) if "y900-camera-icp-fw.tar.zst" in paths else []
    repo_root = Path(__file__).resolve().parents[2]
    cdsp_dir = repo_root / "firmware/npu"
    cdsp_target = overlay / "usr/lib/firmware/qcom/sm8750/lenovo/tb522fu"
    cdsp_assets = copy_public_cdsp(
        cdsp_dir, paths["fw.sha256"], cdsp_target,
    )
    stage_tag = krel.split("-tb522fu-", 1)[1] if "-tb522fu-" in krel else tag
    companion_map = {
        "activate": "usr/local/libexec/y900-npu/activate",
        "activate.template": "usr/local/libexec/y900-npu/activate.template",
        "install-npu-bundle.sh": "usr/local/libexec/y900-npu/install-npu-bundle.sh",
        "cdsp-session.sh": f"var/lib/tb522fu/kernel-stage/{stage_tag}/cdsp-session.sh",
        "fw.sha256": f"var/lib/tb522fu/kernel-stage/{stage_tag}/fw.sha256",
        "tb522fu-cdsp-enable.ko": f"var/lib/tb522fu/kernel-stage/{stage_tag}/tb522fu-cdsp-enable.ko",
        "tb522fu-cdsp-enable.note": f"var/lib/tb522fu/kernel-stage/{stage_tag}/tb522fu-cdsp-enable.note",
        "activate-iris.sh": "usr/local/libexec/tb522fu-iris-activate",
        "tb522fu-iris-loom10.service": "etc/systemd/system/tb522fu-iris-loom10.service",
        "tb522fu-camera-loom10.service": "etc/systemd/system/tb522fu-camera-loom10.service",
        "tb522fu-aon-cam.service": "etc/systemd/system/tb522fu-aon-cam.service",
        "70-tb522fu-aon-cam.rules": "etc/udev/rules.d/70-tb522fu-aon-cam.rules",
        "tb522fu-gaze-awake": "usr/local/libexec/tb522fu-gaze-awake",
        "y900-pm3-read-pon": "usr/local/libexec/y900-pm3-read-pon",
        "y900-pm3-pon.service": "etc/systemd/system/y900-pm3-pon.service",
        "60-persistent-v4l.rules": "etc/udev/rules.d/60-persistent-v4l.rules",
        "71-y900-cam-icp-no-uaccess.rules": "etc/udev/rules.d/71-y900-cam-icp-no-uaccess.rules",
        "90-y900-cam-icp.rules": "etc/udev/rules.d/90-y900-cam-icp.rules",
        "90-y900-cam-icp.conf": "etc/modprobe.d/90-y900-cam-icp.conf",
        "y900-camera-icp-fw.tar.zst": f"var/lib/tb522fu/kernel-stage/{tag}/y900-camera-icp-fw.tar.zst",
    }
    installed_companions = []
    for name in selected:
        if name in companion_map:
            dest = overlay / companion_map[name]
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(paths[name], dest)
            dest.chmod(0o755 if name in {"activate", "install-npu-bundle.sh", "activate-iris.sh", "tb522fu-gaze-awake", "y900-pm3-read-pon"} else 0o644)
            installed_companions.append(companion_map[name])
    (overlay / "var/lib/tb522fu/kernel-stage").mkdir(parents=True, exist_ok=True)
    collisions = check_overlay_conflicts(overlay, repo_root / "packages", repo_root / "flash/arch/overlay")
    info = {
        "schema": 1, "repo": repo, "tag": tag, "kernel_release": krel,
        "boot_b_asset": boot, "userspace_asset": userspace,
        "assets": {
            n: {
                "sha256": (hashlib.sha256(paths[n].read_bytes()).hexdigest()
                           if n == "SHA256SUMS" else sums[n]),
                "size": paths[n].stat().st_size,
            }
            for n in selected
        },
        "public_cdsp_firmware": {
            "source": "KIDult2226/Y900-13-TB522FU-Linux-Mainline:firmware/npu",
            "files": cdsp_assets,
        },
        "portable_boot_contract": boot_contract,
        "identical_overlay_collisions": collisions,
        "privacy_audit": {
            "checks": ["private-key/token markers", "explicit /home/<user> build paths", "Linux builder user@host string"],
            "findings": identity_warnings,
            "override_used": bool(args.allow_build_identity and identity_warnings),
        },
        "overlay_files": sorted(set(module_files + runtime_module_files + userspace_files + camera_icp_files + installed_companions +
                                    [f"usr/lib/firmware/qcom/sm8750/lenovo/tb522fu/{n}" for n in cdsp_assets] +
                                    ["boot/Image", "boot/dtbs/qcom/sm8750-lenovo-y900-acm.dtb"])),
        "notes": ["Release SHA256SUMS verified", "public CDSP files are copied from firmware/npu and pinned against this release's fw.sha256"],
    }
    (output / "sources.json").write_text(json.dumps(info, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(f"staged {repo}@{tag} ({krel}) to {output}")


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--output", required=True, help="new/empty staging directory")
    p.add_argument("--kernel-tag", help="pin a GitHub Release tag; default selects newest complete release")
    p.add_argument("--repo", default=REPO)
    p.add_argument("--cache", default="~/.cache/y900-porting/full-kernel")
    p.add_argument("--offline", action="store_true", help="use only cached metadata and verified assets (requires --kernel-tag)")
    p.add_argument("--allow-build-identity", action="store_true",
                   help="explicitly accept public kernel builder identity/path strings found by the privacy audit")
    args = p.parse_args()
    try:
        stage(args)
    except (OSError, ValueError, KeyError, tarfile.TarError, subprocess.CalledProcessError, json.JSONDecodeError) as exc:
        print(f"stage_kernel: error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

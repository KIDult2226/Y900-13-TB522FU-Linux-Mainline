#!/usr/bin/env python3
"""Host-side, authorization-gated TB522FU EDL first-install writer."""
from __future__ import annotations

import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Sequence

SECTOR = 4096
BOOT_PART = "boot_b"
ROOT_PART = "userdata"
EXPECTED_FIRMWARE = "2.5.10.076"
AUTHORIZATION = "WRITE-TB522FU-USERDATA-AND-BOOT_B"


class Refusal(RuntimeError):
    """A fail-closed precondition failed."""


@dataclass(frozen=True)
class Partition:
    name: str
    start: int
    size: int

    @property
    def sectors(self) -> int:
        if self.size <= 0 or self.size % SECTOR:
            raise Refusal(f"GPT partition {self.name} has invalid 4K-sector size")
        return self.size // SECTOR

    @property
    def end(self) -> int:
        return self.start + self.sectors - 1


@dataclass(frozen=True)
class GptTable:
    lun: int
    backup_lba: int
    first_usable: int
    last_usable: int
    partitions: tuple[Partition, ...]
    primary_header_crc: str
    backup_header_crc: str
    entries_crc: str


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def parse_gpt_listing(text: str, expected_lun: int) -> GptTable:
    meta = re.search(r"(?m)^GPT-VERIFIED\s+(.+)$", text)
    if not meta:
        raise Refusal("qdl-rs 没有输出 GPT-VERIFIED；拒绝将未校验 GPT 用于计划")
    fields = dict(re.findall(r"([a-z_]+)=([0-9A-Fa-f]+)", meta.group(1)))
    required = ("lun", "sector_size", "primary_lba", "backup_lba", "first_usable",
                "last_usable", "primary_header_crc", "backup_header_crc", "entries_crc")
    if any(key not in fields for key in required):
        raise Refusal("qdl-rs GPT 校验输出字段不全")
    if int(fields["lun"]) != expected_lun or int(fields["sector_size"]) != SECTOR:
        raise Refusal("qdl-rs GPT LUN/扇区大小与请求不符")
    if int(fields["primary_lba"]) != 1 or int(fields["backup_lba"]) <= int(fields["last_usable"]):
        raise Refusal("GPT header LBA/usable range 不合理")
    rows = []
    pat = re.compile(r"(?m)^\s*\d+\]\s+(.+?):\s+start_sector\s*=\s*(\d+),\s*([\d,]+) bytes\s*\(")
    for name, start, size in pat.findall(text):
        rows.append(Partition(name.strip(), int(start), int(size.replace(",", ""))))
    if not rows or len({p.name for p in rows}) != len(rows):
        raise Refusal("GPT 分区列表为空或分区名重复")
    table = GptTable(expected_lun, int(fields["backup_lba"]), int(fields["first_usable"]),
                     int(fields["last_usable"]), tuple(rows), fields["primary_header_crc"].lower(),
                     fields["backup_header_crc"].lower(), fields["entries_crc"].lower())
    ordered = sorted(table.partitions, key=lambda p: p.start)
    for p in ordered:
        if p.start < table.first_usable or p.end > table.last_usable:
            raise Refusal(f"GPT partition range outside usable LBAs: {p.name}")
    for left, right in zip(ordered, ordered[1:]):
        if left.end >= right.start:
            raise Refusal(f"GPT partitions overlap: {left.name} / {right.name}")
    return table


def validate_ext4_root(path: Path) -> str:
    """Check ext4 magic/label/UUID and the two required marker files read-only."""
    with path.open("rb") as f:
        f.seek(1024)
        sb = f.read(1024)
    if len(sb) != 1024 or sb[56:58] != b"\x53\xef":
        raise Refusal("root-image 不是有效 ext4 superblock")
    label = sb[120:136].split(b"\0", 1)[0].decode("ascii", "strict")
    if label != "arch":
        raise Refusal(f"root-image ext4 label 必须是 arch（实际 {label!r}）")
    if sb[104:120] == b"\0" * 16:
        raise Refusal("root-image ext4 UUID 为空；每台设备需有 tune2fs 生成的 UUID")
    debugfs = shutil.which("debugfs")
    if not debugfs:
        raise Refusal("缺少 e2fsprogs debugfs，不能只读核验 root marker")
    expected = {
        "/etc/tb522fu/board": "lenovo-tb522fu",
        "/etc/y900-arch-root": "board=lenovo-tb522fu\nroot=arch",
    }
    for inode_path, wanted in expected.items():
        p = subprocess.run([debugfs, "-R", f"cat {inode_path}", str(path)], check=False,
                           text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if p.returncode != 0 or p.stdout.strip() != wanted:
            raise Refusal(f"root-image marker 缺失或不符：{inode_path}")
    return label


class Qdl:
    def __init__(self, binary: Path, loader: Path, serial: str):
        self.binary, self.loader, self.serial = binary, loader, serial

    def call(self, lun: int, *args: str, verify: bool = False) -> str:
        cmd = [str(self.binary), "--backend", "usb", "--serial-no", self.serial,
               "--loader-path", str(self.loader), "--storage-type", "ufs",
               "--phys-part-idx", str(lun), "--sector-size", str(SECTOR)]
        if verify:
            cmd.append("--read-back-verify")
        cmd.extend(args)
        p = subprocess.run(cmd, check=False, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if p.returncode:
            raise Refusal(f"qdl-rs 失败（LUN{lun}）：\n{p.stdout[-5000:]}")
        return p.stdout

    def gpt(self, lun: int) -> GptTable:
        return parse_gpt_listing(self.call(lun, "verify-gpt"), lun)

    def dump_gpt(self, expected: GptTable, outdir: Path) -> None:
        lun = expected.lun
        self.call(lun, "dump-gpt", "-o", str(outdir))
        required = ("GPT-BACKUP.txt", "protective-mbr.bin", "primary-header.bin",
                    "primary-entries.bin", "backup-entries.bin", "backup-header.bin")
        for name in required:
            p = outdir / name
            if not p.is_file() or p.stat().st_size == 0:
                raise Refusal(f"qdl-rs GPT backup incomplete: {p}")
        manifest = dict(line.split("=", 1) for line in (outdir / "GPT-BACKUP.txt").read_text().splitlines()
                        if "=" in line)
        wanted = {
            "lun": str(lun), "sector_size": str(SECTOR),
            "primary_lba": "1",
            "backup_lba": str(expected.backup_lba),
            "first_usable": str(expected.first_usable),
            "last_usable": str(expected.last_usable),
            "primary_header_crc32": expected.primary_header_crc,
            "backup_header_crc32": expected.backup_header_crc,
            "entries_crc32": expected.entries_crc,
        }
        if any(manifest.get(key, "").lower() != value.lower() for key, value in wanted.items()):
            raise Refusal(f"GPT backup manifest does not match live verified LUN{lun}")

    def dump_part(self, lun: int, name: str, outdir: Path) -> Path:
        outdir.mkdir(parents=True, exist_ok=True)
        self.call(lun, "dump-part", name, "-o", str(outdir))
        result = outdir / name
        if not result.is_file() or result.stat().st_size == 0:
            raise Refusal(f"qdl-rs 未生成有效备份：{result}")
        return result

    def dump_prefix(self, lun: int, name: str, sectors: int, output: Path) -> Path:
        self.call(lun, "dump-prefix", name, "--sectors", str(sectors), "--output", str(output))
        if not output.is_file() or output.stat().st_size != sectors * SECTOR:
            raise Refusal(f"qdl-rs 有界读回尺寸错误：{output}")
        return output

    def write_part(self, lun: int, name: str, image: Path) -> None:
        self.call(lun, "write", name, str(image), verify=True)


def require_input(path: Path, label: str) -> int:
    if not path.is_file():
        raise Refusal(f"{label} 不存在或不是普通文件：{path}")
    size = path.stat().st_size
    if size <= 0:
        raise Refusal(f"{label} 为空")
    return size


def attestations(a: argparse.Namespace) -> None:
    for got, expected, label in (
        (a.attest_model, "TB522FU", "机型"),
        (a.attest_firmware, EXPECTED_FIRMWARE, "固件版本"),
        (a.attest_slot, "b", "活动槽"),
        (a.attest_unlocked, "yes", "bootloader 解锁状态"),
    ):
        if got != expected:
            raise Refusal(f"需先人工核验并声明{label}：必须传入 {expected!r}")


def part(table: GptTable, name: str) -> Partition:
    found = [p for p in table.partitions if p.name == name]
    if len(found) != 1:
        raise Refusal(f"LUN{table.lun} 中分区 {name} 必须唯一存在")
    return found[0]


def same_gpt(a: GptTable, b: GptTable) -> bool:
    return (a.lun, a.backup_lba, a.first_usable, a.last_usable,
            a.primary_header_crc, a.backup_header_crc, a.entries_crc,
            sorted((p.name, p.start, p.size) for p in a.partitions)) == (
            b.lun, b.backup_lba, b.first_usable, b.last_usable,
            b.primary_header_crc, b.backup_header_crc, b.entries_crc,
            sorted((p.name, p.start, p.size) for p in b.partitions))


def verify_images_unchanged(a: argparse.Namespace, root_hash: str, boot_hash: str) -> None:
    if sha256(a.root_image) != root_hash or sha256(a.boot_image) != boot_hash:
        raise Refusal("镜像在计划后发生变化；未执行分区写入")


def write_checksum_manifest(root: Path, output: Path) -> None:
    rows = []
    for path in sorted(p for p in root.rglob("*") if p.is_file() and p != output):
        rows.append(f"{sha256(path)}  {path.relative_to(root)}")
    if not rows:
        raise Refusal("没有生成 GPT/boot_b 备份")
    with output.open("x", encoding="ascii") as f:
        f.write("\n".join(rows) + "\n")
        f.flush()
        os.fsync(f.fileno())


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="TB522FU EDL userdata + boot_b writer (default: plan only)")
    p.add_argument("--root-image", type=Path, required=True)
    p.add_argument("--boot-image", type=Path, required=True)
    p.add_argument("--loader", type=Path, required=True)
    p.add_argument("--qdl", type=Path, required=True, help="patched qdl-rs binary; do not use stock 0.1.1")
    p.add_argument("--serial", required=True, help="unique EDL USB serial selected by qdl-rs")
    p.add_argument("--backup-dir", type=Path, required=True, help="new private directory; must not already exist")
    p.add_argument("--attest-model")
    p.add_argument("--attest-firmware")
    p.add_argument("--attest-slot")
    p.add_argument("--attest-unlocked")
    p.add_argument("--write", action="store_true", help="otherwise only read/print the plan")
    p.add_argument("--authorize", help=f"exact phrase: {AUTHORIZATION}")
    p.add_argument("--confirm-serial", help="type the full target serial a second time")
    return p


def run(a: argparse.Namespace, qdl: Qdl | None = None,
        confirm: Callable[[str], str] = input) -> int:
    for label, path in (("root image", a.root_image), ("boot image", a.boot_image),
                        ("loader", a.loader), ("qdl-rs", a.qdl)):
        require_input(path, label)
    root_size, boot_size = a.root_image.stat().st_size, a.boot_image.stat().st_size
    if root_size % SECTOR or boot_size % SECTOR:
        raise Refusal("image sizes must be exact multiples of 4096; no implicit padding")
    validate_ext4_root(a.root_image)
    attestations(a)
    if not a.serial.strip():
        raise Refusal("必须指定目标 EDL serial")
    qdl = qdl or Qdl(a.qdl, a.loader, a.serial)

    # verify-gpt validates both GPT copies and prints their geometry in one qdl session.
    l0, l4 = qdl.gpt(0), qdl.gpt(4)
    root, boot = part(l0, ROOT_PART), part(l4, BOOT_PART)
    if root_size > root.size:
        raise Refusal("root image 超过实际 userdata GPT 分区大小")
    if boot_size != boot.size:
        raise Refusal("boot image 必须与 GPT 的 boot_b 分区等长，避免分区尾部残留")
    print(f"唯一目标 serial: {a.serial}")
    print(f"LUN0 userdata: start={root.start} sectors={root.sectors} bytes={root.size}")
    print(f"LUN4 boot_b: start={boot.start} sectors={boot.sectors} bytes={boot.size}")
    print(f"GPT LUN0 CRC: primary={l0.primary_header_crc} backup={l0.backup_header_crc} entries={l0.entries_crc}")
    print(f"GPT LUN4 CRC: primary={l4.primary_header_crc} backup={l4.backup_header_crc} entries={l4.entries_crc}")
    root_hash, boot_hash = sha256(a.root_image), sha256(a.boot_image)
    print(f"root image: {root_size} bytes sha256={root_hash} label=arch")
    print(f"boot image: {boot_size} bytes sha256={boot_hash}")
    print("计划：备份并校验两份 GPT 与 boot_b；写 userdata 并只读回镜像长度；成功后写 boot_b 并只读回镜像长度。")
    print("个人数据必须单独备份；不写 GPT/boot_a/vbmeta/其它分区，不自动重启。")
    if not a.write:
        print("PLAN ONLY：没有生成备份、没有写盘。")
        return 0

    if a.authorize != AUTHORIZATION:
        raise Refusal(f"写入需要 --write 和精确授权短语 {AUTHORIZATION}")
    if a.confirm_serial != a.serial:
        raise Refusal("--confirm-serial 必须与 --serial 完全一致")
    if not sys.stdin.isatty():
        raise Refusal("写入只允许交互终端确认")
    if confirm(f"目标 {a.serial}；输入 WRITE 继续：") != "WRITE":
        raise Refusal("操作员取消")
    verify_images_unchanged(a, root_hash, boot_hash)

    # No overwrite of an earlier evidence set; all backups precede first write.
    a.backup_dir.mkdir(mode=0o700)
    gpt0_dir, gpt4_dir = a.backup_dir / "gpt-lun0", a.backup_dir / "gpt-lun4"
    qdl.dump_gpt(l0, gpt0_dir)
    qdl.dump_gpt(l4, gpt4_dir)
    if not same_gpt(l0, qdl.gpt(0)) or not same_gpt(l4, qdl.gpt(4)):
        raise Refusal("GPT changed between plan and backup; no partition writes performed")
    boot_backup_dir = a.backup_dir / "boot-backup"
    boot_backup = qdl.dump_part(4, BOOT_PART, boot_backup_dir)
    if boot_backup.stat().st_size != boot.size:
        raise Refusal("boot_b backup size differs from verified GPT")
    backup_manifest = a.backup_dir / "BACKUP-SHA256SUMS"
    write_checksum_manifest(a.backup_dir, backup_manifest)
    print(f"GPT and boot_b backups verified; checksums: {backup_manifest}")

    # qdl-rs write uses ceil(file_len / sector_size) sectors, not the full
    # partition. Images are sector-aligned; the readback is exactly that prefix.
    verify_images_unchanged(a, root_hash, boot_hash)
    qdl.write_part(0, ROOT_PART, a.root_image)
    root_readback = qdl.dump_prefix(0, ROOT_PART, root_size // SECTOR,
                                    a.backup_dir / "userdata-prefix-readback.bin")
    if sha256(root_readback) != root_hash:
        raise Refusal("userdata readback mismatch; boot_b has not been written")
    print("userdata prefix readback passed.")

    if sha256(a.boot_image) != boot_hash:
        raise Refusal("boot image changed after userdata write; boot_b not written")
    qdl.write_part(4, BOOT_PART, a.boot_image)
    boot_readback = qdl.dump_prefix(4, BOOT_PART, boot_size // SECTOR,
                                    a.backup_dir / "boot_b-prefix-readback.bin")
    if sha256(boot_readback) != boot_hash:
        raise Refusal("boot_b readback mismatch; no reboot requested, backups retained")
    print("boot_b prefix readback passed. No reboot issued.")
    return 0


def main(argv: Sequence[str] | None = None) -> int:
    a = build_parser().parse_args(argv)
    try:
        return run(a)
    except (Refusal, OSError, subprocess.SubprocessError) as e:
        print(f"refused/failed closed: {e}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())

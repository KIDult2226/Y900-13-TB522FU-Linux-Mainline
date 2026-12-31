import importlib.util
import subprocess
import sys
from pathlib import Path
from types import SimpleNamespace

import pytest

SCRIPT = Path(__file__).resolve().parents[2] / "flash/arch/flash-full.py"
spec = importlib.util.spec_from_file_location("flash_full", SCRIPT)
flash = importlib.util.module_from_spec(spec)
assert spec.loader
sys.modules[spec.name] = flash
spec.loader.exec_module(flash)


def table(lun, parts, backup_lba=20_000_000):
    return flash.GptTable(lun, backup_lba, 34, backup_lba - 34, tuple(parts),
                          "11aa22bb", "33cc44dd", "55ee66ff")


def root_table(size=32 * 1024**3):
    return table(0, [flash.Partition("userdata", 30_000, size),
                     flash.Partition("misc", 2, 4096)])


def boot_table():
    return table(4, [flash.Partition("boot_b", 20, 96 * 1024**2),
                     flash.Partition("misc", 2, 4096)])


def gpt_text(lun=4, start=40, size=96 * 1024**2, end=19_999_966):
    return (
        f"GPT-VERIFIED lun={lun} sector_size=4096 primary_lba=1 backup_lba=20000000 "
        f"first_usable=34 last_usable={end} disk_guid=0102 "
        "primary_header_crc=11aa22bb backup_header_crc=33cc44dd entries_crc=55ee66ff\n"
        f"1] {'boot_b' if lun == 4 else 'userdata'}: start_sector = {start}, {size} bytes ({size // 1024} kiB)\n"
    )


class MockQdl:
    def __init__(self, tmp, l0=None, l4=None, bad_root_readback=False):
        self.l0 = l0 or root_table()
        self.l4 = l4 or boot_table()
        self.tmp = tmp
        self.calls = []
        self.bad_root_readback = bad_root_readback

    def gpt(self, lun):
        self.calls.append(("gpt", lun))
        return self.l0 if lun == 0 else self.l4

    def dump_gpt(self, expected, outdir):
        lun = expected.lun
        self.calls.append(("dump_gpt", lun))
        outdir.mkdir()
        for name in ("GPT-BACKUP.txt", "protective-mbr.bin", "primary-header.bin",
                     "primary-entries.bin", "backup-entries.bin", "backup-header.bin"):
            (outdir / name).write_bytes(b"mock-verified-" + name.encode())
        (outdir / "GPT-BACKUP.txt").write_text(
            f"qdl-rs-gpt-backup-v1\nlun={lun}\nsector_size={flash.SECTOR}\n"
            f"backup_lba={expected.backup_lba}\n"
            f"primary_header_crc32={expected.primary_header_crc}\n"
            f"backup_header_crc32={expected.backup_header_crc}\nentries_crc32={expected.entries_crc}\n")

    def dump_part(self, lun, name, outdir):
        self.calls.append(("dump_part", lun, name))
        outdir.mkdir(parents=True, exist_ok=True)
        p = outdir / name
        with p.open("wb") as f:
            f.truncate(96 * 1024**2)
            f.write(b"B")
        return p

    def dump_prefix(self, lun, name, sectors, output):
        self.calls.append(("dump_prefix", lun, name, sectors))
        size = sectors * flash.SECTOR
        with output.open("wb") as f:
            f.truncate(size)
            first = b"X" if name == "userdata" and self.bad_root_readback else (
                b"R" if name == "userdata" else b"B")
            f.write(first)
        return output

    def write_part(self, lun, name, image):
        self.calls.append(("write", lun, name, image.stat().st_size))


def args(tmp, write=False):
    root, boot = tmp / "root.img", tmp / "boot.img"
    with root.open("wb") as f:
        f.truncate(16 * 1024**3)
        f.write(b"R")
    with boot.open("wb") as f:
        f.truncate(96 * 1024**2)
        f.write(b"B")
    return SimpleNamespace(
        root_image=root, boot_image=boot, loader=tmp / "loader", qdl=tmp / "qdl",
        serial="USB-SERIAL-1", backup_dir=tmp / "backup",
        attest_model="TB522FU", attest_firmware="2.5.10.076", attest_slot="b",
        attest_unlocked="yes", write=write,
        authorize=flash.AUTHORIZATION, confirm_serial="USB-SERIAL-1",
    )


def prepare(a):
    a.loader.write_bytes(b"synthetic-loader")
    a.qdl.write_bytes(b"synthetic-qdl")


def mock_checks(monkeypatch, a):
    monkeypatch.setattr(flash, "validate_ext4_root", lambda path: "arch")
    def hash_file(path):
        path = Path(path)
        if path.name == "userdata-prefix-readback.bin":
            with path.open("rb") as f:
                return "root-hash" if f.read(1) == b"R" else "wrong-root-hash"
        if path == a.root_image:
            return "root-hash"
        if path == a.boot_image or path.name == "boot_b-prefix-readback.bin":
            return "boot-hash"
        return "backup-hash"
    monkeypatch.setattr(flash, "sha256", hash_file)
    monkeypatch.setattr(flash.sys, "stdin", SimpleNamespace(isatty=lambda: True))


def test_parse_verified_gpt_metadata_and_geometry():
    g = flash.parse_gpt_listing(gpt_text(), 4)
    assert g.backup_lba == 20_000_000
    assert flash.part(g, "boot_b").size == 96 * 1024**2
    with pytest.raises(flash.Refusal, match="GPT-VERIFIED"):
        flash.parse_gpt_listing("1] boot_b: start_sector = 20, 100663296 bytes (98304 kiB)", 4)
    with pytest.raises(flash.Refusal, match="usable"):
        flash.parse_gpt_listing(gpt_text(start=2), 4)


def test_ext4_label_arch_and_random_nonzero_uuid_are_accepted(tmp_path, monkeypatch):
    image = tmp_path / "synthetic.ext4"
    sb = bytearray(1024)
    sb[56:58] = b"\x53\xef"
    sb[104:120] = bytes(range(1, 17))
    sb[120:124] = b"arch"
    with image.open("wb") as f:
        f.seek(1024)
        f.write(sb)
    monkeypatch.setattr(flash.shutil, "which", lambda name: "/usr/bin/debugfs")
    monkeypatch.setattr(flash.subprocess, "run", lambda cmd, **kw: subprocess.CompletedProcess(
        cmd, 0, "lenovo-tb522fu\n" if "/etc/tb522fu/board" in cmd[2] else
        "board=lenovo-tb522fu\nroot=arch\n", ""))
    assert flash.validate_ext4_root(image) == "arch"


def test_ext4_wrong_label_fails_before_debugfs(tmp_path, monkeypatch):
    image = tmp_path / "wrong-label.ext4"
    sb = bytearray(1024)
    sb[56:58] = b"\x53\xef"
    sb[104:120] = bytes(range(1, 17))
    sb[120:127] = b"notarch"
    with image.open("wb") as f:
        f.seek(1024)
        f.write(sb)
    monkeypatch.setattr(flash.shutil, "which", lambda name: pytest.fail("debugfs should not run"))
    with pytest.raises(flash.Refusal, match="label"):
        flash.validate_ext4_root(image)


def test_plan_does_not_create_backup_or_write(tmp_path, monkeypatch, capsys):
    a = args(tmp_path)
    prepare(a)
    mock_checks(monkeypatch, a)
    q = MockQdl(tmp_path)
    assert flash.run(a, q) == 0
    assert q.calls == [("gpt", 0), ("gpt", 4)]
    assert not a.backup_dir.exists()
    assert "PLAN ONLY" in capsys.readouterr().out


def test_success_backs_up_then_writes_userdata_then_boot_and_reads_prefix_only(tmp_path, monkeypatch):
    a = args(tmp_path, write=True)
    prepare(a)
    mock_checks(monkeypatch, a)
    q = MockQdl(tmp_path)
    assert flash.run(a, q, lambda _: "WRITE") == 0
    writes = [c for c in q.calls if c[0] == "write"]
    assert [(c[1], c[2], c[3]) for c in writes] == [
        (0, "userdata", 16 * 1024**3), (4, "boot_b", 96 * 1024**2)]
    assert q.calls.index(("dump_gpt", 0)) < q.calls.index(("dump_part", 4, "boot_b"))
    assert ("dump_prefix", 0, "userdata", 16 * 1024**3 // flash.SECTOR) in q.calls
    assert not any(c[0] == "dump_part" and c[2] == "userdata" for c in q.calls)
    assert (a.backup_dir / "BACKUP-SHA256SUMS").is_file()


def test_userdata_readback_failure_prevents_boot_write(tmp_path, monkeypatch):
    a = args(tmp_path, write=True)
    prepare(a)
    mock_checks(monkeypatch, a)
    q = MockQdl(tmp_path, bad_root_readback=True)
    with pytest.raises(flash.Refusal, match="userdata readback mismatch"):
        flash.run(a, q, lambda _: "WRITE")
    assert ("write", 0, "userdata", 16 * 1024**3) in q.calls
    assert not any(c[0] == "write" and c[2] == "boot_b" for c in q.calls)


@pytest.mark.parametrize("field,value", [
    ("attest_model", "other"), ("attest_firmware", "unknown"),
    ("attest_slot", "a"), ("attest_unlocked", "no"),
])
def test_missing_or_wrong_attestation_fails_before_qdl(tmp_path, field, value):
    a = args(tmp_path)
    prepare(a)
    setattr(a, field, value)
    q = MockQdl(tmp_path)
    with pytest.raises(flash.Refusal):
        flash.run(a, q)
    assert not q.calls


def test_gpt_change_after_backup_refuses_before_any_write(tmp_path, monkeypatch):
    a = args(tmp_path, write=True)
    prepare(a)
    mock_checks(monkeypatch, a)
    changed = root_table()
    q = MockQdl(tmp_path, l0=changed)
    # Return a changed CRC/table on the post-backup verification query.
    original = q.gpt
    count = {0: 0, 4: 0}
    def changing_gpt(lun):
        count[lun] += 1
        got = original(lun)
        if lun == 0 and count[lun] >= 2:
            return flash.GptTable(got.lun, got.backup_lba, got.first_usable, got.last_usable,
                                  got.partitions, got.primary_header_crc, got.backup_header_crc, "deadbeef")
        return got
    q.gpt = changing_gpt
    with pytest.raises(flash.Refusal, match="GPT changed"):
        flash.run(a, q, lambda _: "WRITE")
    assert not any(c[0] == "write" for c in q.calls)


def test_wrong_authorization_and_serial_do_not_write(tmp_path, monkeypatch):
    a = args(tmp_path, write=True)
    prepare(a)
    mock_checks(monkeypatch, a)
    q = MockQdl(tmp_path)
    a.confirm_serial = "OTHER"
    with pytest.raises(flash.Refusal, match="confirm-serial"):
        flash.run(a, q, lambda _: "WRITE")
    assert not any(c[0] == "write" for c in q.calls)

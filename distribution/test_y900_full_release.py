import hashlib
import importlib.util
import json
from pathlib import Path

import pytest

SCRIPT = Path(__file__).with_name("y900_full_release.py")
spec = importlib.util.spec_from_file_location("y900_full_release", SCRIPT)
dist = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dist)


def make_kit(root: Path):
    (root / "flash/arch").mkdir(parents=True)
    (root / "rootfs.ext4.zst").write_bytes(b"rootfs test payload" * 11)
    (root / "boot_b.img").write_bytes(b"boot payload")
    (root / "flash/arch/install-full.py").write_text("#!/usr/bin/env python3\nprint('Kit checksums OK')\n")
    members = ["boot_b.img", "flash/arch/install-full.py", "rootfs.ext4.zst"]
    (root / "SHA256SUMS").write_text("".join(f"{hashlib.sha256((root/n).read_bytes()).hexdigest()}  {n}\n" for n in members))


def run_pack_restore(tmp_path, part_size=31):
    kit = tmp_path / "kit"
    kit.mkdir(); make_kit(kit)
    work = tmp_path / "volumes"
    manifest = dist.pack(kit, work, part_size)
    output = tmp_path / "restored"
    dist.verify_parts(work, manifest, tmp_path / "joined.tar")
    dist.safe_extract(tmp_path / "joined.tar", output)
    assert dist.parse_checksums(output) == dist.parse_checksums(kit)
    assert {p.relative_to(output).as_posix() for p in output.rglob("*") if p.is_file()} == {
        "SHA256SUMS", "boot_b.img", "flash/arch/install-full.py", "rootfs.ext4.zst"}
    return work, manifest


def test_split_reassemble_and_restore(tmp_path):
    work, manifest = run_pack_restore(tmp_path)
    assert len(manifest["parts"]) > 1
    assert max(p["size"] for p in manifest["parts"]) <= 31
    assert all((work / p["name"]).exists() for p in manifest["parts"])


@pytest.mark.parametrize("failure", ["missing", "tampered"])
def test_missing_or_tampered_volume_fails_closed(tmp_path, failure):
    work, manifest = run_pack_restore(tmp_path)
    volume = work / manifest["parts"][0]["name"]
    if failure == "missing":
        volume.unlink()
    else:
        volume.write_bytes(volume.read_bytes() + b"altered")
    with pytest.raises(dist.DistError, match="missing or altered volume"):
        dist.verify_parts(work, manifest, tmp_path / "should-not-restore.tar")


def test_manifest_rejects_oversized_volume(tmp_path):
    doc = {"format": 1, "archive": "y900-full-kit.tar", "size": dist.MAX_ASSET_SIZE + 1,
           "sha256": "a" * 64, "parts": [{"name": f"{dist.PART_PREFIX}000",
                                              "size": dist.MAX_ASSET_SIZE + 1, "sha256": "b" * 64}]}
    with pytest.raises(dist.DistError, match="oversized"):
        dist.read_manifest_data(doc)  # API validates the same schema without touching the network.


def test_extraction_rejects_path_traversal(tmp_path):
    archive = tmp_path / "evil.tar"
    with dist.tarfile.open(archive, "w") as tf:
        payload = tmp_path / "payload"; payload.write_bytes(b"bad")
        ti = tf.gettarinfo(str(payload), arcname="../escape")
        with payload.open("rb") as f: tf.addfile(ti, f)
    with pytest.raises(dist.DistError, match="unsafe archive"):
        dist.safe_extract(archive, tmp_path / "out")
    assert not (tmp_path / "escape").exists()


def test_approval_is_exact_and_defaults_unapproved(tmp_path):
    kit = tmp_path / "kit"; kit.mkdir(); make_kit(kit)
    template = {"scope":"public-release-kit", "tag":"test-tag", "approved":False,
                "reviewed_by":"", "files":dist.parse_checksums(kit)}
    p = tmp_path / "approval.json"; p.write_text(json.dumps(template))
    with pytest.raises(dist.DistError, match="approved=true"):
        dist.load_approval(p, kit)
    template.update(approved=True, reviewed_by="reviewer")
    template["files"]["extra-private.bin"] = "0" * 64
    p.write_text(json.dumps(template))
    with pytest.raises(dist.DistError, match="exactly equal"):
        dist.load_approval(p, kit)

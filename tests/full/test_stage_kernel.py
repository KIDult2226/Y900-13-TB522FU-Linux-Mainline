import importlib.util
import gzip
import io
import os
import shutil
import struct
import subprocess
import tarfile
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[2] / "scripts/full/stage_kernel.py"
spec = importlib.util.spec_from_file_location("stage_kernel", SCRIPT)
stage_kernel = importlib.util.module_from_spec(spec)
assert spec.loader
spec.loader.exec_module(stage_kernel)


class StageKernelTests(unittest.TestCase):
    @staticmethod
    def make_cpio(entries):
        out = bytearray()
        names = list(entries.items()) + [("TRAILER!!!", b"")]
        for ino, (name, payload) in enumerate(names, 1):
            raw_name = name.encode() + b"\0"
            fields = [ino, 0o100644, 0, 0, 1, 0, len(payload), 0, 0, 0, 0, len(raw_name), 0]
            out += b"070701" + b"".join(f"{n:08x}".encode() for n in fields)
            out += raw_name
            out += b"\0" * (-len(out) % 4)
            out += payload
            out += b"\0" * (-len(out) % 4)
        return gzip.compress(bytes(out), mtime=0)

    def test_selects_complete_release_and_portable_boot(self):
        assets = [{"name": name} for name in (*stage_kernel.CORE, *stage_kernel.COMPANIONS,
                  "boot_b-demo.img", "y900-userspace-demo.tar.gz")]
        rel = {"tag_name": "demo", "assets": assets}
        chosen, boot, users = stage_kernel.select_release([rel], "demo")
        self.assertEqual(chosen["tag_name"], "demo")
        self.assertEqual(boot, "boot_b-demo.img")
        self.assertEqual(users, "y900-userspace-demo.tar.gz")

    def test_rejects_incomplete_and_explicit_missing_tag(self):
        with self.assertRaises(ValueError):
            stage_kernel.select_release([{"tag_name": "other", "assets": []}], "missing")

    def test_checksum_parser_and_duplicate_rejection(self):
        digest = "a" * 64
        self.assertEqual(stage_kernel.checksum_map(f"{digest}  file.bin\n"), {"file.bin": digest})
        with self.assertRaises(ValueError):
            stage_kernel.checksum_map(f"{digest}  file.bin\n{digest}  file.bin\n")

    def test_public_cdsp_files_must_match_release_hash_manifest(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            source, dest = root / "firmware", root / "overlay"
            source.mkdir()
            data = b"public test firmware"
            (source / "cdsp.b00").write_bytes(data)
            digest = __import__("hashlib").sha256(data).hexdigest()
            manifest = root / "fw.sha256"
            manifest.write_text(f"{digest}  cdsp.b00\n", encoding="utf-8")
            result = stage_kernel.copy_public_cdsp(source, manifest, dest)
            self.assertEqual((dest / "cdsp.b00").read_bytes(), data)
            self.assertEqual(result["cdsp.b00"]["sha256"], digest)
            (source / "cdsp.b00").write_bytes(b"modified")
            with self.assertRaises(ValueError):
                stage_kernel.copy_public_cdsp(source, manifest, dest)

    def test_overlay_conflicts_must_be_identical(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            overlay, packages, base = root / "overlay", root / "packages", root / "base"
            (overlay / "usr/local/bin").mkdir(parents=True)
            (packages / "support/usr/local/bin").mkdir(parents=True)
            (base / "etc/systemd/system").mkdir(parents=True)
            (overlay / "usr/local/bin/helper").write_text("same", encoding="utf-8")
            (packages / "support/usr/local/bin/helper").write_text("same", encoding="utf-8")
            (overlay / "etc/systemd/system/camera.service").parent.mkdir(parents=True)
            (overlay / "etc/systemd/system/camera.service").write_text("same", encoding="utf-8")
            (base / "etc/systemd/system/camera.service").write_text("same", encoding="utf-8")
            result = stage_kernel.check_overlay_conflicts(overlay, packages, base)
            self.assertEqual(len(result), 2)
            (packages / "support/usr/local/bin/helper").write_text("different", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "conflicts with package"):
                stage_kernel.check_overlay_conflicts(overlay, packages, base)

    def test_privacy_audit_flags_kernel_builder_identity_and_private_key(self):
        self.assertEqual(stage_kernel.identity_findings(b"Linux version 1.0 (alice@build-host) #1"),
                         ["kernel-builder-user-or-host"])
        self.assertEqual(stage_kernel.identity_findings(b"/home/alice/private/source"),
                         ["personal-home-path"])
        self.assertEqual(stage_kernel.identity_findings(b"/home/buildslave/worktree/source"), [])
        self.assertEqual(stage_kernel.identity_findings(b"-----BEGIN PRIVATE KEY-----"),
                         ["credential-or-private-key-marker"])
        self.assertEqual(stage_kernel.identity_findings(b"portable kernel release"), [])
        self.assertEqual(stage_kernel.identity_findings(
            b"Linux version 1.0 (y900@y900-build) #1"), [])

    def test_kernel_check_allows_neutral_builder_and_rejects_local_prefix(self):
        import importlib
        checker_spec = importlib.util.spec_from_file_location(
            "kernel_check", SCRIPT.with_name("kernel-check.py"))
        checker = importlib.util.module_from_spec(checker_spec)
        assert checker_spec.loader
        checker_spec.loader.exec_module(checker)
        with tempfile.TemporaryDirectory() as td:
            out = Path(td) / "artifacts"
            out.mkdir()
            (out / "Image").write_bytes(b"Linux version 1.0 (y900@y900-build) #1\n")
            clean = checker.audit_output(out, [str(Path(td) / "private-work")])
            self.assertFalse(clean["findings"])
            self.assertTrue(clean["required_builder_found"])
            (out / "leak.txt").write_text(str(Path(td) / "private-work/source"), encoding="utf-8")
            dirty = checker.audit_output(out, [str(Path(td) / "private-work")])
            self.assertIn("forbidden-local-build-path", dirty["findings"][0]["issues"])
            (out / "leak.txt").unlink()
            (out / "Image").write_bytes(b"Linux version 1.0 (alice@laptop) #1\n")
            unsafe = checker.audit_output(out, [])
            self.assertEqual(unsafe["findings"][0]["issues"], ["kernel-builder-user-or-host"])

    @staticmethod
    def make_fake_kernel_source(root: Path, leak: bool = False) -> Path:
        source = root / "kernel-source"
        (source / "y900").mkdir(parents=True)
        (source / "y900/loom10.config").write_text("CONFIG_TEST=y\n", encoding="utf-8")
        (source / "untracked-artifact.o").write_bytes(b"stale object")
        script = '''#!/usr/bin/env bash
set -euo pipefail
[[ ! -e untracked-artifact.o ]]
[[ -f y900/loom10.config ]]
[[ $KBUILD_BUILD_USER == y900 && $KBUILD_BUILD_HOST == y900-build ]]
[[ $KBUILD_BUILD_VERSION == 1 ]]
[[ $KCFLAGS == *"-ffile-prefix-map=$PWD=/y900/linux"* ]]
[[ $KRUSTFLAGS == *"--remap-path-scope=all"* ]]
[[ $KRUSTFLAGS == *"--remap-path-prefix=$PWD=/y900/linux"* ]]
[[ $TMPDIR == "$Y900_BUILD_TMP" && -d "$TMPDIR" ]]
scratch=$(mktemp "$TMPDIR/scratch.XXXXXX")
echo scratch > "$scratch"
mkdir -p "$OUT"
'''
        if leak:
            script += 'printf "%s\\n" "$PWD" > "$OUT/leak.txt"\n'
        script += '''printf 'Linux version 7.4.0-test (y900@y900-build) #1\\n' > "$OUT/Image"
printf 'CONFIG_INITRAMFS_SOURCE="/y900-build/initramfs.cpio.gz"\\n' > "$OUT/.config"
printf 'fresh-copy\\n' > generated-inside-copy.txt
printf 'fresh-copy-ok\\n' > "$OUT/status.txt"
'''
        (source / "y900/build-kernel.sh").write_text(script, encoding="utf-8")
        subprocess.run(["git", "init", "-q", str(source)], check=True)
        subprocess.run(["git", "-C", str(source), "add", "y900/build-kernel.sh", "y900/loom10.config"], check=True)
        return source

    def test_kernel_build_wrapper_isolates_snapshot_and_sets_safe_env(self):
        wrapper = SCRIPT.with_name("kernel-build-env.sh")
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            source = self.make_fake_kernel_source(root)
            output = root / "build-output"
            work = root / "build-work"
            env = os.environ.copy()
            env.update({"KBUILD_BUILD_USER": "alice", "KBUILD_BUILD_HOST": "laptop",
                        "KCFLAGS": "-ffile-prefix-map=/private=/x", "KRUSTFLAGS": "--bad"})
            result = subprocess.run(["bash", str(wrapper), "--source", str(source),
                                     "--output", str(output), "--work", str(work)],
                                    env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                    encoding="utf-8")
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("kernel privacy check passed", result.stdout)
            self.assertEqual((output / "status.txt").read_text(), "fresh-copy-ok\n")
            self.assertFalse((source / "generated-inside-copy.txt").exists())
            self.assertTrue((source / "untracked-artifact.o").is_file())
            self.assertTrue(list((work / "tmp").glob("scratch.*")))
            retry = subprocess.run(["bash", str(wrapper), "--source", str(source),
                                    "--output", str(output), "--work", str(work)],
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE, encoding="utf-8")
            self.assertNotEqual(retry.returncode, 0)
            self.assertIn("work path already exists", retry.stderr)

    def test_kernel_build_wrapper_fails_closed_on_leaked_path(self):
        wrapper = SCRIPT.with_name("kernel-build-env.sh")
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            source = self.make_fake_kernel_source(root, leak=True)
            output = root / "build-output"
            result = subprocess.run(["bash", str(wrapper), "--source", str(source),
                                     "--output", str(output), "--work", str(root / "work")],
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, encoding="utf-8")
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("kernel privacy check FAILED", result.stderr)
            self.assertTrue((output / "leak.txt").is_file())

    def test_portable_boot_contract_checks_embedded_initramfs_and_modules(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            modules = b"release modules archive"
            initramfs = self.make_cpio({
                "etc/y900-root-id": b"portable\n",
                "modules.tar.gz": modules,
                "init": b"#!/bin/sh\n",
            })
            image_bytes = b"ARM64 test kernel" + initramfs
            image, init, mods, boot = (root / n for n in ("Image", "initramfs.gz", "modules.tar.gz", "boot.img"))
            image.write_bytes(image_bytes)
            init.write_bytes(initramfs)
            mods.write_bytes(modules)
            header = bytearray(4096)
            header[:8] = b"ANDROID!"
            struct.pack_into("<I", header, 8, len(image_bytes))
            struct.pack_into("<I", header, 12, 0)
            struct.pack_into("<I", header, 40, 4)
            boot.write_bytes(header + image_bytes)
            contract = stage_kernel.verify_boot_contract(boot, image, init, mods)
            self.assertTrue(contract["embedded_initramfs"])
            self.assertEqual(contract["portable_root_id"], "portable")
            self.assertEqual(contract["initramfs_entries"], 3)

    def test_portable_boot_contract_rejects_bound_root_id(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            modules = b"modules"
            archive_data = self.make_cpio({"etc/y900-root-id": b"device-bound\n", "modules.tar.gz": modules})
            image_data = b"kernel" + archive_data
            image, init, mods, boot = (root / n for n in ("Image", "initramfs.gz", "modules.tar.gz", "boot.img"))
            image.write_bytes(image_data)
            init.write_bytes(archive_data)
            mods.write_bytes(modules)
            header = bytearray(4096)
            header[:8] = b"ANDROID!"
            struct.pack_into("<I", header, 8, len(image_data))
            struct.pack_into("<I", header, 40, 4)
            boot.write_bytes(header + image_data)
            with self.assertRaisesRegex(ValueError, "root id is not portable"):
                stage_kernel.verify_boot_contract(boot, image, init, mods)

    def test_extract_rejects_traversal_and_links(self):
        with tempfile.TemporaryDirectory() as td:
            archive = Path(td) / "bad.tar.gz"
            with tarfile.open(archive, "w:gz") as tf:
                info = tarfile.TarInfo("../escape")
                info.size = 1
                tf.addfile(info, io.BytesIO(b"x"))
            with self.assertRaises(ValueError):
                stage_kernel.extract_safe(archive, Path(td) / "out")

    def test_extract_rejects_symlink(self):
        with tempfile.TemporaryDirectory() as td:
            archive = Path(td) / "link.tar.gz"
            with tarfile.open(archive, "w:gz") as tf:
                info = tarfile.TarInfo("usr/lib/modules/link")
                info.type = tarfile.SYMTYPE
                info.linkname = "../../etc/passwd"
                tf.addfile(info)
            with self.assertRaises(ValueError):
                stage_kernel.extract_safe(archive, Path(td) / "out")

    def test_privacy_audit_reads_tar_members_without_extracting(self):
        with tempfile.TemporaryDirectory() as td:
            archive = Path(td) / "userspace.tar.gz"
            with tarfile.open(archive, "w:gz") as tf:
                data = b"/home/alice/private/config"
                info = tarfile.TarInfo("etc/example.conf")
                info.size = len(data)
                tf.addfile(info, io.BytesIO(data))
            self.assertEqual(stage_kernel.audit_gzip_tar(archive), ["personal-home-path"])

    def test_extract_regular_member(self):
        with tempfile.TemporaryDirectory() as td:
            archive = Path(td) / "ok.tar.gz"
            with tarfile.open(archive, "w:gz") as tf:
                info = tarfile.TarInfo("usr/lib/modules/demo/modules.order")
                data = b"kernel/foo.ko\n"
                info.size = len(data)
                info.mode = 0o644
                tf.addfile(info, io.BytesIO(data))
            out = Path(td) / "out"
            names = stage_kernel.extract_safe(archive, out)
            self.assertEqual(names, ["usr/lib/modules/demo/modules.order"])
            self.assertEqual((out / names[0]).read_bytes(), b"kernel/foo.ko\n")

    def test_extract_preserves_all_five_q6apm_prm_modules(self):
        module_names = (
            "snd-q6apm.ko",
            "q6apm-dai.ko",
            "q6apm-lpass-dais.ko",
            "q6prm.ko",
            "q6prm-clocks.ko",
        )
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            archive = root / "modules.tar.gz"
            expected = {
                f"usr/lib/modules/test/extra/{name}": name.encode()
                for name in module_names
            }
            with tarfile.open(archive, "w:gz") as tf:
                for member, payload in expected.items():
                    info = tarfile.TarInfo(member)
                    info.size = len(payload)
                    info.mode = 0o644
                    tf.addfile(info, io.BytesIO(payload))
            out = root / "overlay"
            extracted = stage_kernel.extract_safe(archive, out)
            for member, payload in expected.items():
                self.assertIn(member, extracted)
                self.assertEqual((out / member).read_bytes(), payload)

    def test_boot_ready_gate_requires_live_audio_and_device_modules(self):
        required = stage_kernel.REQUIRED_DEVICE_MODULES
        with self.assertRaisesRegex(ValueError, "complete TB522FU module archive is missing"):
            stage_kernel.require_device_modules(["usr/lib/modules/demo/extra/snd-q6apm.ko"])
        stage_kernel.require_device_modules([
            f"usr/lib/modules/demo/extra/{name}" for name in sorted(required)
        ])

if __name__ == "__main__":
    unittest.main()

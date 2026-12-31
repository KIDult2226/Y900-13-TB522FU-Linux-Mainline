#!/usr/bin/env python3
from __future__ import annotations

import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "scripts/full/config-delta/apply-config-delta.py"


def write_root(root: Path, pacman: bytes) -> dict[str, bytes]:
    etc = root / "etc"
    etc.mkdir(parents=True)
    (etc / "y900-arch-root").write_text("board=lenovo-tb522fu\nroot=arch\n")
    (etc / "pacman.conf").write_bytes(pacman)
    module = root / "usr/lib/modules/7.4.0-test/extra/tb522fu_sd.ko"
    module.parent.mkdir(parents=True)
    module.write_bytes(b"test module placeholder")
    keyboard_unit = root / "usr/lib/systemd/system/tb522fu-keyboard-light.service"
    keyboard_unit.parent.mkdir(parents=True)
    keyboard_unit.write_bytes(b"package-owned unit placeholder")
    # Sentinel files: the delta must not mutate generated identity/fstab/startup state.
    sentinels = {
        "passwd": b"root:x:0:0:root:/root:/bin/bash\nnew-user:x:1000:1000::/home/new-user:/bin/bash\n",
        "shadow": b"root:!:1:0:99999:7:::\nnew-user:!:1:0:99999:7:::\n",
        "fstab": b"LABEL=arch / ext4 defaults 0 1\n",
        "systemd/system/multi-user.target.wants/y900-full-firstboot.service":
            b"/usr/lib/systemd/system/y900-full-firstboot.service\n",
    }
    for rel, content in sentinels.items():
        path = etc / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(content)
    return sentinels


def invoke(
    root: Path, mode: str, *, no_landlock: bool = False
) -> subprocess.CompletedProcess[str]:
    command = [sys.executable, str(SCRIPT), "--rootfs", str(root)]
    if no_landlock:
        command.append("--target-kernel-no-landlock")
    command.append(mode)
    return subprocess.run(
        command,
        text=True, capture_output=True, check=False,
    )


class ConfigDeltaTests(unittest.TestCase):
    def test_dry_run_apply_idempotence_and_protected_files(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp) / "rootfs"
            sentinels = write_root(
                root,
                b"[options]\nArchitecture = aarch64\n\n[core]\nInclude = /etc/pacman.d/mirrorlist\n",
            )
            conf = root / "etc/pacman.conf"
            before = conf.read_bytes()
            hashes = {
                rel: hashlib.sha256((root / "etc" / rel).read_bytes()).hexdigest()
                for rel in sentinels
            }

            check = invoke(root, "--check", no_landlock=True)
            self.assertEqual(check.returncode, 0, check.stderr)
            self.assertIn("planned missing entries:", check.stdout)
            self.assertIn("planned missing entries: 6", check.stdout)
            self.assertEqual(conf.read_bytes(), before)

            applied = invoke(root, "--apply", no_landlock=True)
            self.assertEqual(applied.returncode, 0, applied.stderr)
            text = conf.read_text()
            options = text.split("[core]", 1)[0]
            self.assertEqual(options.count("DisableSandbox"), 1)
            self.assertLess(text.index("DisableSandbox"), text.index("[core]"))

            again = invoke(root, "--apply", no_landlock=True)
            self.assertEqual(again.returncode, 0, again.stderr)
            self.assertIn("unchanged:", again.stdout)
            self.assertEqual(conf.read_text().count("DisableSandbox"), 1)
            verified = invoke(root, "--verify", no_landlock=True)
            self.assertEqual(verified.returncode, 0, verified.stderr)
            link = root / "etc/systemd/system/systemd-modules-load.service.wants/tb522fu-module-index.service"
            self.assertTrue(link.is_symlink())
            self.assertEqual(os.readlink(link), "/etc/systemd/system/tb522fu-module-index.service")
            keyboard_link = root / (
                "etc/systemd/system/systemd-backlight@leds:lenovo:white:kbd_backlight.service.wants/"
                "tb522fu-keyboard-light.service"
            )
            self.assertTrue(keyboard_link.is_symlink())
            self.assertEqual(
                os.readlink(keyboard_link),
                "/usr/lib/systemd/system/tb522fu-keyboard-light.service",
            )
            for rel in (
                "etc/systemd/system/tb522fu-module-index.service",
                "etc/systemd/system/tb522fu-module-index.service.d/30-coldplug.conf",
                "etc/systemd/system/upower.service.d/10-wait-battery-ready.conf",
            ):
                self.assertEqual(
                    (root / rel).read_bytes(),
                    (SCRIPT.parent / "overlay" / rel).read_bytes(),
                )

            for rel, digest in hashes.items():
                self.assertEqual(
                    hashlib.sha256((root / "etc" / rel).read_bytes()).hexdigest(),
                    digest, f"protected file changed: {rel}",
                )

    def test_existing_option_is_unchanged(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp) / "rootfs"
            write_root(root, b"[options]\nDisableSandbox\n\n[core]\n")
            conf = root / "etc/pacman.conf"
            before = conf.read_bytes()
            result = invoke(root, "--apply", no_landlock=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(conf.read_bytes(), before)

    def test_conflicting_option_fails_without_changes(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp) / "rootfs"
            write_root(root, b"[options]\nEnableSandbox\n\n[core]\n")
            conf = root / "etc/pacman.conf"
            before = conf.read_bytes()
            result = invoke(root, "--apply", no_landlock=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(conf.read_bytes(), before)

    def test_ambiguous_or_missing_options_fails_without_changes(self) -> None:
        for config in (b"[core]\n", b"[options]\n\n[options]\n"):
            with self.subTest(config=config), tempfile.TemporaryDirectory() as temp:
                root = Path(temp) / "rootfs"
                write_root(root, config)
                conf = root / "etc/pacman.conf"
                before = conf.read_bytes()
                result = invoke(root, "--apply", no_landlock=True)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(conf.read_bytes(), before)

    def test_wrong_root_markers_refuse_to_write(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp) / "rootfs"
            write_root(root, b"[options]\n\n[core]\n")
            (root / "etc/y900-arch-root").write_text("board=other\nroot=arch\n")
            conf = root / "etc/pacman.conf"
            before = conf.read_bytes()
            result = invoke(root, "--apply", no_landlock=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(conf.read_bytes(), before)

    def test_refuses_root_directory(self) -> None:
        result = subprocess.run(
            [sys.executable, str(SCRIPT), "--rootfs", "/", "--check"],
            text=True, capture_output=True, check=False,
        )
        self.assertNotEqual(result.returncode, 0)

    def test_default_apply_does_not_change_pacman_sandbox_policy(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp) / "rootfs"
            write_root(root, b"[options]\nArchitecture = aarch64\n\n[core]\n")
            conf = root / "etc/pacman.conf"
            before = conf.read_bytes()
            checked = invoke(root, "--check")
            self.assertEqual(checked.returncode, 0, checked.stderr)
            self.assertNotIn("pacman.conf", checked.stdout)
            applied = invoke(root, "--apply")
            self.assertEqual(applied.returncode, 0, applied.stderr)
            self.assertEqual(conf.read_bytes(), before)
            self.assertEqual(invoke(root, "--verify").returncode, 0)

    def test_enable_sandbox_conflict_only_blocks_explicit_no_landlock_delta(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp) / "rootfs"
            write_root(root, b"[options]\nEnableSandbox\n\n[core]\n")
            conf = root / "etc/pacman.conf"
            before = conf.read_bytes()
            result = invoke(root, "--apply", no_landlock=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(conf.read_bytes(), before)

    def test_missing_kernel_module_fails_before_any_write(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp) / "rootfs"
            write_root(root, b"[options]\n\n[core]\n")
            (root / "usr/lib/modules/7.4.0-test/extra/tb522fu_sd.ko").unlink()
            conf = root / "etc/pacman.conf"
            before = conf.read_bytes()
            result = invoke(root, "--apply")
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("kernel module", result.stderr)
            self.assertEqual(conf.read_bytes(), before)
            self.assertFalse((root / "etc/systemd/system/tb522fu-module-index.service").exists())

    def test_template_conflict_fails_without_partial_pacman_change(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp) / "rootfs"
            write_root(root, b"[options]\n\n[core]\n")
            target = root / "etc/systemd/system/tb522fu-module-index.service"
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text("user/generated unit; preserve\n")
            conf = root / "etc/pacman.conf"
            before = conf.read_bytes()
            result = invoke(root, "--apply")
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("refusing overwrite", result.stderr)
            self.assertEqual(conf.read_bytes(), before)
            self.assertEqual(target.read_text(), "user/generated unit; preserve\n")


if __name__ == "__main__":
    unittest.main(verbosity=2)

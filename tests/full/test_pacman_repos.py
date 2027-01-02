#!/usr/bin/env python3
"""Offline checks for signed pacman repository configuration in a staged rootfs."""
from __future__ import annotations

import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest

REPO = pathlib.Path(__file__).resolve().parents[2]
HELPER = REPO / "scripts/full/configure-pacman-repos.sh"
KEYS = REPO / "docs/pacman/keys"


def make_rootfs(root: pathlib.Path, pacman_conf: str | None = None) -> None:
    (root / "etc/pacman.d").mkdir(parents=True, exist_ok=True)
    (root / "etc/pacman.conf").write_text(
        pacman_conf
        if pacman_conf is not None
        else (
            "[options]\n"
            "Architecture = aarch64\n"
            "Include = /etc/pacman.d/tb522fu.conf\n\n"
            "[core]\n"
            "Include = /etc/pacman.d/mirrorlist\n\n"
            "[extra]\n"
            "Include = /etc/pacman.d/mirrorlist\n"
        )
    )


class PacmanRepoConfigureTests(unittest.TestCase):
    def run_helper(self, target: str) -> subprocess.CompletedProcess[str]:
        command = ["bash", str(HELPER), target]
        if shutil.which("fakeroot") and not os.environ.get("FAKEROOTKEY") and os.geteuid() != 0:
            command = ["fakeroot", *command]
        return subprocess.run(command, text=True, capture_output=True, check=False)

    def tempdir(self) -> tempfile.TemporaryDirectory[str]:
        base = os.environ.get("TMPDIR")
        if base:
            pathlib.Path(base).mkdir(parents=True, exist_ok=True)
        return tempfile.TemporaryDirectory(prefix="y900-pacman-repos-test-", dir=base)

    def test_installs_keys_mirrors_and_signed_managed_block_before_official_repos(self) -> None:
        with self.tempdir() as tmp:
            root = pathlib.Path(tmp) / "rootfs"
            root.mkdir()
            make_rootfs(root)
            result = self.run_helper(str(root))
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            conf = (root / "etc/pacman.conf").read_text()
            self.assertIn("# BEGIN dux-repo-migrate\n", conf)
            self.assertIn("# END dux-repo-migrate\n", conf)
            self.assertNotIn("[y900]", conf)
            self.assertNotIn("[y900-local]", conf)
            self.assertNotIn("Optional TrustAll", conf)
            self.assertIn(
                "[dux-aarch64]\nSigLevel = PackageRequired DatabaseRequired TrustedOnly\n"
                "Include = /etc/pacman.d/dux-aarch64.mirrors\n",
                conf,
            )
            self.assertIn(
                "[y900-device]\nSigLevel = PackageRequired DatabaseRequired TrustedOnly\n"
                "Include = /etc/pacman.d/y900-device.mirrors\n",
                conf,
            )
            self.assertLess(conf.index("[dux-aarch64]"), conf.index("[core]"))
            self.assertLess(conf.index("[y900-device]"), conf.index("[core]"))
            self.assertEqual(
                (root / "etc/pacman.d/dux-aarch64.mirrors").read_text(),
                "# Managed by dux-repo-migrate\n"
                "Server = https://github.com/KIDult2226/dux-kidult226-pacman/releases/latest/download\n",
            )
            self.assertEqual(
                (root / "etc/pacman.d/y900-device.mirrors").read_text(),
                "# Managed by dux-repo-migrate\n"
                "Server = https://github.com/KIDult2226/y900-pacman/releases/latest/download\n",
            )
            for name in ("dux-kidult226-pacman.asc", "y900-pacman.asc"):
                self.assertEqual(
                    (root / "etc/pacman.d/keys" / name).read_bytes(),
                    (KEYS / name).read_bytes(),
                )
            # Idempotent: running the builder again keeps the same configuration.
            again = self.run_helper(str(root))
            self.assertEqual(again.returncode, 0, again.stdout + again.stderr)
            self.assertEqual((root / "etc/pacman.conf").read_text(), conf)

    def test_refuses_legacy_private_or_unmanaged_target_sections(self) -> None:
        cases = {
            "legacy-y900": "[options]\n\n[y900]\nSigLevel = Optional TrustAll\n\n[core]\n",
            "legacy-y900-local": "[options]\n\n[y900-local]\nServer = file:///srv/y900-local-repo\n",
            "unmanaged-target": "[options]\n\n[dux-aarch64]\nServer = https://example.invalid\n",
        }
        for name, conf in cases.items():
            with self.subTest(case=name), self.tempdir() as tmp:
                root = pathlib.Path(tmp) / "rootfs"
                root.mkdir()
                make_rootfs(root, conf)
                before = (root / "etc/pacman.conf").read_bytes()
                result = self.run_helper(str(root))
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual((root / "etc/pacman.conf").read_bytes(), before)
                self.assertFalse((root / "etc/pacman.d/keys").exists())

    def test_refuses_symlinked_pacman_conf(self) -> None:
        with self.tempdir() as tmp:
            root = pathlib.Path(tmp) / "rootfs"
            root.mkdir()
            (root / "etc/pacman.d").mkdir(parents=True)
            target = root / "etc/pacman.conf.real"
            target.write_text("[options]\n[core]\n")
            (root / "etc/pacman.conf").symlink_to(target)
            result = self.run_helper(str(root))
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("regular /etc/pacman.conf", result.stderr)


if __name__ == "__main__":
    unittest.main()

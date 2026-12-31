from __future__ import annotations

import os
from pathlib import Path
import subprocess
import tempfile
import unittest


REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "scripts/full/kernel-finalize.sh"
MODULES = REPO / "scripts/full/runtime-modules-required.txt"


class KernelFinalizeTests(unittest.TestCase):
    def make_fixture(self, root: Path) -> tuple[Path, Path]:
        krel = "7.4.0-test"
        module_root = root / "usr/lib/modules" / krel
        for rel in MODULES.read_text(encoding="utf-8").splitlines():
            if rel and not rel.startswith("#"):
                module = module_root / rel
                module.parent.mkdir(parents=True, exist_ok=True)
                module.write_bytes(b"synthetic test module")
        units = root / "usr/lib/systemd/system"
        units.mkdir(parents=True)
        for name in (
            "tb522fu-aon-cam.service",
            "tb522fu-camera-loom10.service",
            "tb522fu-iris-loom10.service",
        ):
            (units / name).write_text("[Unit]\n", encoding="utf-8")
        fakebin = root.parent / "bin"
        fakebin.mkdir()
        depmod = fakebin / "depmod"
        depmod.write_text("#!/bin/sh\nexit 0\n", encoding="utf-8")
        depmod.chmod(0o755)
        return root, fakebin

    def run_finalize(self, root: Path, fakebin: Path) -> subprocess.CompletedProcess[str]:
        env = os.environ.copy()
        env["PATH"] = f"{fakebin}:{env['PATH']}"
        return subprocess.run(
            ["bash", str(SCRIPT), str(root), "7.4.0-test"],
            env=env,
            check=False,
            text=True,
            capture_output=True,
        )

    def test_requires_all_22_runtime_only_modules(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root, fakebin = self.make_fixture(Path(temp) / "rootfs")
            result = self.run_finalize(root, fakebin)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("kernel overlay finalized", result.stdout)

    def test_missing_runtime_only_module_fails_closed(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root, fakebin = self.make_fixture(Path(temp) / "rootfs")
            missing = root / "usr/lib/modules/7.4.0-test/kernel/fs/btrfs/btrfs.ko"
            missing.unlink()
            result = self.run_finalize(root, fakebin)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("missing required TB522FU runtime module", result.stderr)


if __name__ == "__main__":
    unittest.main()

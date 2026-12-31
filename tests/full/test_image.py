"""Offline tests: synthetic filesystem only, no mounts, USB or root."""
import hashlib
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

REPO = Path(__file__).resolve().parents[2]


def load(name, source):
    spec = importlib.util.spec_from_file_location(name, REPO / source)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


install = load("install_full", "flash/arch/install-full.py")
audit = load("audit_full", "scripts/full/audit.py")


class FullImageTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = Path(tmp.name).resolve()
        self.root = self.dir / "staged"
        for name in audit.NEEDED:
            self.write(name)
        self.write("etc/passwd", "root:x:0:0:root:/root:/bin/bash\n")
        self.write("etc/shadow", "root:!:18000:0:99999:7:::\n")
        self.write("etc/tb522fu/board", "lenovo-tb522fu\n")
        self.write("etc/y900-arch-root", "board=lenovo-tb522fu\nroot=arch\n")
        self.write("etc/pacman.conf", "[options]\n")
        self.write("usr/lib/modules/test/modules.dep")
        name = "y900-full-firstboot.service"
        link = self.root / "etc/systemd/system/multi-user.target.wants" / name
        link.parent.mkdir(parents=True)
        link.symlink_to("/usr/lib/systemd/system/" + name)

    def write(self, name, value=""):
        file = self.root / name
        file.parent.mkdir(exist_ok=True, parents=True)
        file.write_text(value)
        return file

    def test_audit_minimal_fixture(self):
        for d in ("srv/http", "srv/ftp", "etc/cryptsetup-keys.d"):
            (self.root / d).mkdir(parents=True)
        self.assertEqual(list(audit.check(self.root)), [])

    def test_credentials_fail_closed(self):
        for name, value in (("etc/shadow", "root:$6$bad:1::\n"),
                            ("etc/NetworkManager/system-connections/home.nmconnection", "psk=private"),
                            ("etc/ssh/ssh_host_rsa_key", "private"), ("home/user/.cache/session", "data"),
                            ("var/lib/systemd/random-seed", "a"), ("etc/machine-id", "123"),
                            ("etc/skel/.config/app", "/home/real-user/Downloads"),
                            ("etc/skel/.config/plugin.json", '{"apiKey": "secret-value"}'),
                            ("etc/skel/.config/devices", "AA:BB:CC:DD:EE:FF"),
                            ("srv/http/index", "private"), ("srv/other", "private"),
                            ("etc/skel/test", "-----BEGIN OPENSSH PRIVATE KEY-----")):
            with self.subTest(name=name):
                path = self.root / name
                original = path.read_text() if path.is_file() else None
                self.write(name, value)
                self.assertTrue(list(audit.check(self.root)))
                if original is None:
                    path.unlink()
                    while path.parent != self.root and not any(path.parent.iterdir()):
                        path = path.parent
                        path.rmdir()
                else:
                    path.write_text(original)

    def test_firmware_readback(self):
        image = self.dir / "test.img"
        with image.open("wb") as f:
            f.truncate(64 * 1024**2)
        subprocess.run(["mke2fs", "-q", "-t", "ext4", "-d", self.root, image], check=True)
        payload = self.write("usr/lib/firmware/fake/board.bin", "synthetic\n")
        manifest = self.dir / "firmware.tsv"
        manifest.write_text("target\tbytes\tsha256\nfake/board.bin\t10\t" + install.digest(payload) + "\n")
        install.inject(image, self.root, manifest)
        install.verify_image_firmware(image, manifest)
        self.assertEqual(install.run("debugfs", "-R", "cat /usr/lib/firmware/fake/board.bin", image),
                         "synthetic\n")
        install.run("e2fsck", "-fn", image)
        payload.write_text("modified\n")
        with self.assertRaises(ValueError):
            install.inject(image, self.root, manifest)

    def test_kit_integrity_and_no_escape(self):
        sums = self.root / "SHA256SUMS"
        sha = hashlib.sha256(b"").hexdigest()
        for bad in ("../escape", "/etc/passwd", "missing", "etc/passwd", "etc/../etc/passwd"):
            sums.write_text(f"{sha}  {bad}\n")
            with self.assertRaises(ValueError):
                install.verify(self.root)
        sums.write_text(f"{sha}  usr/bin/greetd\n")
        with self.assertRaisesRegex(ValueError, "incomplete kit"):
            install.verify(self.root)

    def test_no_image_overwrite(self):
        path = self.write("existing.img", "keep")
        with self.assertRaises(ValueError):
            install.prepare(self.root, self.dir, path)
        self.assertEqual(path.read_text(), "keep")

    def test_build_refuses_host(self):
        if not Path("/.dockerenv").exists() or os.geteuid():
            p = subprocess.run(["bash", REPO / "scripts/full/build.sh"], capture_output=True)
            self.assertNotEqual(p.returncode, 0)


if __name__ == "__main__":
    unittest.main()

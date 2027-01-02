#!/usr/bin/env python3
"""Offline staging/safety tests; operate only on a disposable fake rootfs."""
from __future__ import annotations

import json
import os
import pty
import select
import pathlib
import shutil
import subprocess
import tempfile
import time
import unittest


REPO = pathlib.Path(__file__).resolve().parents[2]
CONFIGURE = REPO / "scripts/full/configure.sh"
FIRSTBOOT = REPO / "flash/arch/full-overlay/usr/local/libexec/y900-full-firstboot"
UNIT = REPO / "flash/arch/full-overlay/usr/lib/systemd/system/y900-full-firstboot.service"


def make_rootfs(root: pathlib.Path, *, marker: str = "board=lenovo-tb522fu\nroot=arch\n") -> None:
    for rel in (
        "etc", "usr/bin", "usr/lib/systemd/user", "home/alarm",
    ):
        (root / rel).mkdir(parents=True, exist_ok=True)
    (root / "etc/y900-arch-root").write_text(marker)
    (root / "etc/passwd").write_text(
        "root:x:0:0:root:/root:/bin/bash\n"
        "alarm:x:1000:1000:Arch Linux ARM:/home/alarm:/bin/bash\n"
    )
    (root / "etc/shadow").write_text(
        "root:$6$shared-looking-hash:1:0:99999:7:::\n"
        "alarm:$6$alarm-hash:1:0:99999:7:::\n"
    )
    (root / "etc/group").write_text("root:x:0:\nalarm:x:1000:\nwheel:x:998:alarm\n")
    (root / "etc/gshadow").write_text("root:!::\nalarm:!::\nwheel:!::alarm\n")
    executables = ("pacman", "niri", "niri-session", "dms", "greetd", "dms-greeter")
    for name in executables:
        p = root / "usr/bin" / name
        p.write_text("#!/bin/sh\nexit 0\n")
        p.chmod(0o755)
    for name in ("dms.service", "niri-rotate.service"):
        (root / "usr/lib/systemd/user" / name).write_text("[Unit]\nDescription=fixture\n")


class ConfigureTests(unittest.TestCase):
    def run_configure(self, target: str) -> subprocess.CompletedProcess[str]:
        # fakeroot lets the offline test exercise install -o 0 without host root.
        command = ["bash", str(CONFIGURE), target]
        if shutil.which("fakeroot") and not os.environ.get("FAKEROOTKEY") and os.geteuid() != 0:
            command = ["fakeroot", *command]
        return subprocess.run(command, text=True, capture_output=True, check=False)

    def run_configure_as_real_root(self, target: str) -> subprocess.CompletedProcess[str]:
        """Run the image installation with real chmod/chown semantics in a user namespace.

        fakeroot's synthetic chown metadata can make chmod 0440 appear as 0640 on
        the backing file. A mapped user namespace executes as real uid 0 for the
        image tree, while its backing files remain disposable and host-local.
        """
        unshare = shutil.which("unshare")
        visudo = shutil.which("visudo")
        if not unshare or not visudo:
            self.skipTest("actual sudoers install test requires unshare and visudo")
        probe = subprocess.run([unshare, "--user", "--map-root-user", "--", "true"],
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
        if probe.returncode != 0:
            self.skipTest("user namespaces are unavailable in this host/CI sandbox")
        script = r'''set -eu
bash "$1" "$2"
file="$2/etc/sudoers.d/10-y900-wheel"
test "$(stat -c '%u:%g:%a' -- "$file")" = '0:0:440'
visudo -c -f "$file"
printf '%s\n' 'sudoers-install-check: uid=0 gid=0 mode=0440 visudo=ok'
'''
        env = os.environ.copy()
        for key in ("FAKEROOTKEY", "FAKEROOT_FD_BASE", "FAKED_MODE", "LD_PRELOAD"):
            env.pop(key, None)
        return subprocess.run(
            [unshare, "--user", "--map-root-user", "--", "sh", "-eu", "-c", script,
             "sudoers-install-test", str(CONFIGURE), target],
            env=env, text=True, capture_output=True, check=False,
        )

    def tempdir(self) -> tempfile.TemporaryDirectory[str]:
        base = os.environ.get("TMPDIR")
        if base:
            pathlib.Path(base).mkdir(parents=True, exist_ok=True)
        return tempfile.TemporaryDirectory(prefix="y900-full-test-", dir=base)

    def test_refuses_root_and_relative_paths(self) -> None:
        for arg in ("/", "."):
            with self.subTest(arg=arg):
                self.assertNotEqual(self.run_configure(arg).returncode, 0)

    def test_configures_only_marked_rootfs_and_removes_alarm(self) -> None:
        with self.tempdir() as tmp:
            root = pathlib.Path(tmp) / "rootfs"
            root.mkdir()
            make_rootfs(root)
            result = self.run_configure(str(root))
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("verified greeter executable: /usr/bin/dms-greeter", result.stdout)
            self.assertNotIn("alarm:", (root / "etc/passwd").read_text())
            self.assertNotIn("alarm:", (root / "etc/shadow").read_text())
            self.assertNotIn("alarm", (root / "etc/group").read_text())
            self.assertIn("root:!:", (root / "etc/shadow").read_text())
            self.assertFalse((root / "home/alarm").exists())
            self.assertEqual((root / "etc/sudoers.d/10-y900-wheel").read_text(), "%wheel ALL=(ALL:ALL) ALL\n")
            # Mode/ownership are checked in a real mapped-root install below;
            # do not infer actual backing-file permissions from fakeroot.
            self.assertTrue((root / "etc/locale.conf").is_file())
            self.assertIn("zh_CN.UTF-8 UTF-8", (root / "etc/locale.gen").read_text())
            analyze = shutil.which("systemd-analyze")
            # The disposable fixture has only the units this test creates, not a
            # complete systemd root; only run systemd-analyze when the fixture
            # includes the target dependency chain it requires.
            if analyze and (root / "usr/lib/systemd/system/sysinit.target").exists():
                checked = subprocess.run(
                    [analyze, f"--root={root}", "verify", "/usr/lib/systemd/system/y900-full-firstboot.service"],
                    text=True, capture_output=True, check=False,
                )
                self.assertEqual(checked.returncode, 0, checked.stdout + checked.stderr)

    def test_sudoers_install_is_root_owned_0440_and_visudo_valid(self) -> None:
        with self.tempdir() as tmp:
            root = pathlib.Path(tmp) / "rootfs"
            root.mkdir()
            make_rootfs(root)
            result = self.run_configure_as_real_root(str(root))
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("sudoers-install-check: uid=0 gid=0 mode=0440 visudo=ok", result.stdout)
            sudoers = root / "etc/sudoers.d/10-y900-wheel"
            self.assertEqual(sudoers.read_text(), "%wheel ALL=(ALL:ALL) ALL\n")
            # On disk the user-namespace root is mapped to the invoking host UID;
            # inspect mode directly, and root:root was asserted inside the namespace.
            self.assertEqual(sudoers.stat().st_mode & 0o777, 0o440)

    def test_whitelisted_user_templates_are_root_owned_and_machine_clean(self) -> None:
        with self.tempdir() as tmp:
            root = pathlib.Path(tmp) / "rootfs"
            root.mkdir()
            make_rootfs(root)
            preexisting = root / "etc/skel/.config"
            preexisting.mkdir(parents=True)
            preexisting.chmod(0o711)
            result = self.run_configure(str(root))
            self.assertEqual(result.returncode, 0, result.stderr)
            skel = root / "etc/skel/.config"
            self.assertEqual(skel.stat().st_mode & 0o777, 0o711)
            niri = (skel / "niri/config.kdl").read_text()
            self.assertIn("/home/USER/.local/libexec/tb522fu-media-key", niri)
            self.assertNotIn("/home/example-user", niri)
            dms = json.loads((skel / "dms/settings.json").read_text())
            serialized = json.dumps(dms, ensure_ascii=False)
            self.assertNotIn("deviceName", serialized)
            self.assertNotIn("ktz8866-backlight", serialized)
            self.assertNotIn("Lenovo Group Limited", serialized)
            self.assertFalse((skel / "dms/monitors.json").exists())
            self.assertFalse((skel / "dms/icc.json").exists())
            self.assertFalse((skel / "dms/clsettings.json").exists())
            for path in skel.rglob("*"):
                if path.is_file() and not path.is_symlink():
                    content = path.read_text(errors="ignore")
                    self.assertNotIn("/home/example-user", content, str(path))
                    self.assertNotIn("-----BEGIN PRIVATE KEY-----", content, str(path))
            plugin = json.loads((skel / "dms/plugin_settings.json").read_text())
            self.assertTrue(plugin["virtualKeyboard"]["enabled"])
            self.assertFalse(plugin["powerUsagePlugin"]["enabled"])
            self.assertEqual(
                (skel / "niri/dms/outputs.kdl").read_text().strip(),
                "// DMS writes machine-local outputs here after the first session.",
            )
            for rel in (
                "niri/config.kdl", "niri/layout.kdl", "niri/animations.kdl",
                "niri/dms/outputs.kdl", "dms/settings.json", "dms/plugin_settings.json",
            ):
                expected_owner = 0 if os.geteuid() == 0 or os.environ.get("FAKEROOTKEY") else os.getuid()
                self.assertEqual((skel / rel).stat().st_uid, expected_owner, rel)
            for unit in ("dms.service", "niri-rotate.service"):
                link = skel / "systemd/user/graphical-session.target.wants" / unit
                self.assertEqual(os.readlink(link), f"/usr/lib/systemd/user/{unit}")
            self.assertTrue((skel / "systemd/user/graphical-session.target.wants/dms.service").is_symlink())
            niri_bin = shutil.which("niri")
            if niri_bin:
                env = os.environ.copy()
                env["HOME"] = str(root / "etc/skel")
                env["XDG_CONFIG_HOME"] = str(skel)
                checked = subprocess.run([niri_bin, "validate"], env=env, text=True,
                                         capture_output=True, check=False)
                self.assertEqual(checked.returncode, 0, checked.stdout + checked.stderr)

    def test_rejects_missing_real_greeter_before_account_changes(self) -> None:
        with self.tempdir() as tmp:
            root = pathlib.Path(tmp) / "rootfs"
            root.mkdir()
            make_rootfs(root)
            greeter = root / "usr/bin/dms-greeter"
            greeter.unlink()
            greeter.symlink_to("/bin/true")
            before = (root / "etc/passwd").read_bytes()
            result = self.run_configure(str(root))
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("/usr/bin/dms-greeter", result.stderr)
            self.assertEqual((root / "etc/passwd").read_bytes(), before)

    def test_refuses_wrong_root_marker_without_modifying_accounts(self) -> None:
        with self.tempdir() as tmp:
            root = pathlib.Path(tmp) / "rootfs"
            root.mkdir()
            make_rootfs(root, marker="board=not-y900\nroot=arch\n")
            before = (root / "etc/passwd").read_bytes()
            result = self.run_configure(str(root))
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual((root / "etc/passwd").read_bytes(), before)

    def test_firstboot_reconnect_pending_password_and_nofollow_guards(self) -> None:
        firstboot = FIRSTBOOT.read_text()
        self.assertIn("/dev/ttyGS0", firstboot)
        self.assertIn("USB serial disconnected", firstboot)
        self.assertIn("pending-user", firstboot)
        self.assertIn("O_NOFOLLOW", firstboot)
        self.assertIn("content.replace(b'/home/USER', home.encode())", firstboot)
        self.assertIn("至少 12 个 UTF-8 字符", firstboot)
        self.assertIn("chpasswd", firstboot)
        self.assertNotRegex(firstboot, r'(?m)^\s*passwd\s+')
        self.assertLess(firstboot.index('mv -Tf "$tmp" "$pending"'), firstboot.index('useradd -m'))
        self.assertIn("locale-gen", firstboot)
        self.assertIn("pacman-key --init", firstboot)
        self.assertIn("pacman-key --populate archlinuxarm", firstboot)
        self.assertIn("pacman-key --add", firstboot)
        self.assertIn("dux-kidult226-pacman", firstboot)
        self.assertIn("y900-pacman", firstboot)
        self.assertIn("9EF89E1A74CF61579F5C2D1A8A1D43BE97D62A27", firstboot)
        self.assertIn("FA4AD3B58D3840EC887B830A17631ED838728863", firstboot)
        self.assertIn("pacman-key --lsign-key", firstboot)
        unit = UNIT.read_text()
        self.assertIn("Restart=on-failure", unit)
        self.assertIn("Before=network-pre.target NetworkManager.service serial-getty@ttyGS0.service", unit)
        self.assertNotIn("TTYPath=", unit)
        self.assertIn("ConditionPathExists=/var/lib/y900-firstboot/complete", (
            REPO / "flash/arch/full-overlay/usr/lib/systemd/system/serial-getty@ttyGS0.service.d/10-y900-firstboot.conf"
        ).read_text())

    def test_console_pty_prompts_and_hides_password_without_creating_accounts(self) -> None:
        master, slave = pty.openpty()
        tty_name = os.ttyname(slave)
        env = os.environ.copy()
        env["Y900_FIRSTBOOT_TTY"] = tty_name
        proc = subprocess.Popen(
            [str(FIRSTBOOT), "--console-test"], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            env=env, text=False,
        )
        captured = bytearray()

        def read_until(needle: bytes) -> None:
            deadline = time.monotonic() + 10
            while needle not in captured:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise AssertionError(f"PTY prompt timeout for {needle!r}: {bytes(captured)!r}")
                ready, _, _ = select.select([master], [], [], remaining)
                if ready:
                    captured.extend(os.read(master, 4096))

        try:
            read_until(b"Username: ")
            os.write(master, b"fixture-user\n")
            read_until(b"Password (hidden): ")
            tty_fds = []
            for fd in pathlib.Path(f"/proc/{proc.pid}/fd").iterdir():
                try:
                    if os.path.realpath(fd) == os.path.realpath(tty_name):
                        tty_fds.append(fd.name)
                except OSError:
                    pass
            self.assertEqual(len(tty_fds), 1, f"serial PTY descriptors leaked: {tty_fds}")
            password = b"fixture-password-123\n"
            os.write(master, password)
            read_until(b"value withheld")
            self.assertNotIn(password.splitlines()[0], captured)
            self.assertEqual(proc.wait(timeout=10), 0, (proc.stdout.read(), proc.stderr.read()))
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait(timeout=5)
            if proc.stdout: proc.stdout.close()
            if proc.stderr: proc.stderr.close()
            os.close(master)
            os.close(slave)

    def test_enables_power_widget_only_when_root_backend_is_installed(self) -> None:
        with self.tempdir() as tmp:
            root = pathlib.Path(tmp) / "rootfs"
            root.mkdir()
            make_rootfs(root)
            for rel in ("usr/local/libexec/y900-bypass-bar", "usr/local/bin/y900-charge"):
                p = root / rel
                p.parent.mkdir(parents=True, exist_ok=True)
                p.write_text("#!/bin/sh\nexit 0\n")
                p.chmod(0o755)
            result = self.run_configure(str(root))
            self.assertEqual(result.returncode, 0, result.stderr)
            dms = json.loads((root / "etc/skel/.config/dms/settings.json").read_text())
            def plugin_widgets(value: object) -> list[bool]:
                if isinstance(value, dict):
                    found = [value["enabled"]] if value.get("id") == "powerUsagePlugin" else []
                    return found + [x for child in value.values() for x in plugin_widgets(child)]
                if isinstance(value, list):
                    return [x for child in value for x in plugin_widgets(child)]
                return []
            enabled = plugin_widgets(dms)
            self.assertTrue(enabled and all(enabled))
            plugin = json.loads((root / "etc/skel/.config/dms/plugin_settings.json").read_text())
            self.assertTrue(plugin["powerUsagePlugin"]["enabled"])


if __name__ == "__main__":
    unittest.main()

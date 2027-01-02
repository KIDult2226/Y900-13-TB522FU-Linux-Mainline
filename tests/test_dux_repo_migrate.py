from __future__ import annotations

import contextlib
import importlib.util
import io
import json
import os
import platform
import stat
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts" / "dux-repo-migrate.py"
SPEC = importlib.util.spec_from_file_location("dux_repo_migrate", SCRIPT)
assert SPEC and SPEC.loader
dux = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(dux)

DUX_PRIMARY = "9EF89E1A74CF61579F5C2D1A8A1D43BE97D62A27"
DUX_SUBKEY = "D029A9F414DD1AEB120653E511A610F9D228AC2D"
Y900_PRIMARY = "FA4AD3B58D3840EC887B830A17631ED838728863"
Y900_SUBKEY = "90BECBA4E924D053C21C0F274C88154EE170427E"

BASE_CONFIG = """[options]
CacheDir = /var/cache/pacman/pkg
Include = /etc/pacman.d/tb522fu.conf

[y900]
SigLevel = Optional TrustAll
Server = https://github.com/KIDult2226/desktop-env-forks/releases/latest/download

[y900-local]
SigLevel = Optional TrustAll
Server = file:///srv/y900-local-repo

[core]
Include = /etc/pacman.d/mirrorlist
"""

X86_CONFIG = """[options]
Include = /etc/pacman.d/mirrorlist

[core]
Include = /etc/pacman.d/mirrorlist
"""


def make_fake_bin(root: Path) -> Path:
    bindir = root / "fakebin"
    bindir.mkdir(parents=True, exist_ok=True)
    gpg = bindir / "gpg"
    gpg.write_text(
        """#!/usr/bin/env bash
set -euo pipefail
last=\"${!#}\"
case \"$last\" in
  9EF89E1A74CF61579F5C2D1A8A1D43BE97D62A27) key=dux; sub=D029A9F414DD1AEB120653E511A610F9D228AC2D;;
  FA4AD3B58D3840EC887B830A17631ED838728863) key=y900; sub=90BECBA4E924D053C21C0F274C88154EE170427E;;
  *) exit 1;;
esac
if [[ \" ${FAKE_TRUSTED_KEYS:-} \" != *\" $key \"* ]]; then
  exit 1
fi
validity=u
[[ \"${FAKE_TRUST_STATE:-trusted}\" == untrusted ]] && validity=-
printf 'pub:%s:255:22:ABCDEF0123456789:0:0:0:::u:::scESC::::::23::0:\\n' \"$validity\"
printf 'fpr:::::::::%s:\\n' \"$last\"
printf 'sub:u:255:22:1122334455667788:0:0:0:::u::::::23::0:\\n'
printf 'fpr:::::::::%s:\\n' \"$sub\"
""",
        encoding="utf-8",
    )
    gpg.chmod(gpg.stat().st_mode | stat.S_IXUSR)
    return bindir


def create_root(tmp: Path, config: str, *, y900: bool) -> Path:
    root = tmp / "root"
    for rel in ("etc/pacman.d", "etc/pacman.d/gnupg", "var/lib/pacman", "proc/device-tree", "etc/tb522fu"):
        (root / rel).mkdir(parents=True, exist_ok=True)
    (root / "etc/pacman.conf").write_text(config, encoding="utf-8")
    (root / "etc/pacman.d/tb522fu.conf").write_text("", encoding="utf-8")
    (root / "etc/pacman.d/mirrorlist").write_text("Server = https://mirror.invalid/$repo/os/$arch\n", encoding="utf-8")
    if y900:
        (root / "etc/tb522fu/board").write_text("lenovo-tb522fu\n", encoding="utf-8")
        (root / "proc/device-tree/compatible").write_bytes(b"lenovo,y900\0qcom,sm8750\0")
    make_fake_bin(tmp)
    return root


def run_tool(root: Path, args: list[str], *, trusted: str, arch: str = "x86_64", extra_env: dict[str, str] | None = None) -> tuple[int, str, str]:
    env = {
        **os.environ,
        "PATH": f"{root.parent / 'fakebin'}:{os.environ['PATH']}",
        "FAKE_TRUSTED_KEYS": trusted,
    }
    if extra_env:
        env.update(extra_env)
    out = io.StringIO()
    err = io.StringIO()
    with mock.patch.object(dux.platform, "machine", return_value=arch), \
         mock.patch.dict(os.environ, env, clear=False), \
         contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = dux.main(["--root", str(root), "--lang", "both", *args])
    return code, out.getvalue(), err.getvalue()


class DuxRepoMigrateTests(unittest.TestCase):
    def test_y900_plan_apply_verify_rollback(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_name:
            tmp = Path(tmp_name)
            root = create_root(tmp, BASE_CONFIG, y900=True)
            if True:
                code, out, err = run_tool(root, ["plan", "--json"], trusted="dux y900", arch="aarch64")
                self.assertEqual(code, 0, err)
                plan = json.loads(out)
                self.assertEqual(plan["targets"], ["dux-aarch64", "y900-device"])
                self.assertEqual(plan["platform"]["device"], "y900")
                self.assertTrue(plan["ready_for_apply"])
                self.assertEqual([a["kind"] for a in plan["actions"]], ["modify_pacman_conf", "write_file", "write_file"])
                digest = plan["plan_digest"]
                self.assertEqual(len(digest), 64)
                saved = root / "var/tmp/dux-repo-migrate/plans" / f"{digest}.json"
                self.assertTrue(saved.is_file())

                code, out, err = run_tool(root, ["apply", "--plan", digest, "--no-sync"], trusted="dux y900", arch="aarch64")
                self.assertEqual(code, 0, err)
                config = (root / "etc/pacman.conf").read_text(encoding="utf-8")
                self.assertIn("[dux-aarch64]", config)
                self.assertIn("[y900-device]", config)
                self.assertIn("[y900-local]", config)
                active_lines = [line.strip() for line in config.splitlines() if line.strip() and not line.lstrip().startswith("#")]
                self.assertNotIn("[y900]", active_lines)
                self.assertLess(config.index("[dux-aarch64]"), config.index("[core]"))
                self.assertLess(config.index("[y900-device]"), config.index("[core]"))
                self.assertIn("SigLevel = PackageRequired DatabaseRequired TrustedOnly", config)
                self.assertIn("Include = /etc/pacman.d/dux-aarch64.mirrors", config)
                self.assertTrue((root / "etc/pacman.d/dux-aarch64.mirrors").is_file())
                self.assertTrue((root / "etc/pacman.d/y900-device.mirrors").is_file())
                backups = list((root / "var/lib/dux-repo-migrate/backups").iterdir())
                self.assertEqual(len(backups), 1)
                backup_id = backups[0].name
                self.assertIn(backup_id, out)

                # verify fails before sync DBs exist, then passes once they exist.
                code, _, _ = run_tool(root, ["verify"], trusted="dux y900", arch="aarch64")
                self.assertNotEqual(code, 0)
                sync = root / "var/lib/pacman/sync"
                sync.mkdir(parents=True, exist_ok=True)
                for repo in ("dux-aarch64", "y900-device"):
                    (sync / f"{repo}.db").write_bytes(b"db")
                    (sync / f"{repo}.db.sig").write_bytes(b"sig")
                code, out, err = run_tool(root, ["verify", "--json"], trusted="dux y900", arch="aarch64")
                self.assertEqual(code, 0, err)
                self.assertTrue(json.loads(out)["ok"])

                # A second plan is idempotent.
                code, out, err = run_tool(root, ["plan", "--json"], trusted="dux y900", arch="aarch64")
                self.assertEqual(code, 0, err)
                self.assertEqual(json.loads(out)["actions"], [])

                # rollback restores original config and removes newly created mirror files.
                code, _, err = run_tool(root, ["rollback", "--id", backup_id], trusted="dux y900", arch="aarch64")
                self.assertEqual(code, 0, err)
                self.assertEqual((root / "etc/pacman.conf").read_text(encoding="utf-8"), BASE_CONFIG)
                self.assertFalse((root / "etc/pacman.d/dux-aarch64.mirrors").exists())
                self.assertFalse((root / "etc/pacman.d/y900-device.mirrors").exists())

    def test_x86_plan_and_custom_mirror_conflict(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_name:
            tmp = Path(tmp_name)
            root = create_root(tmp, X86_CONFIG, y900=False)
            code, out, err = run_tool(root, ["plan", "--json"], trusted="dux")
            self.assertEqual(code, 0, err)
            plan = json.loads(out)
            self.assertEqual(plan["targets"], ["dux-x86_64"])
            self.assertEqual(plan["platform"]["device"], "generic-x86_64")
            code, out, err = run_tool(root, ["apply", "--plan", plan["plan_digest"], "--no-sync"], trusted="dux")
            self.assertEqual(code, 0, err)
            config = (root / "etc/pacman.conf").read_text(encoding="utf-8")
            self.assertIn("[dux-x86_64]", config)
            self.assertNotIn("[dux-aarch64]", config)
            mirror = root / "etc/pacman.d/dux-x86_64.mirrors"
            self.assertIn("KIDult2226/dux-kidult226-pacman", mirror.read_text(encoding="utf-8"))

        with tempfile.TemporaryDirectory() as tmp_name:
            tmp = Path(tmp_name)
            root = create_root(tmp, X86_CONFIG, y900=False)
            mirror = root / "etc/pacman.d/dux-x86_64.mirrors"
            mirror.write_text("Server = https://custom.example/$repo\n", encoding="utf-8")
            code, _, err = run_tool(root, ["plan"], trusted="dux")
            self.assertEqual(code, 2)
            self.assertIn("non-managed", err)

    def test_untrusted_keys_block_plan_and_apply(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_name:
            tmp = Path(tmp_name)
            root = create_root(tmp, X86_CONFIG, y900=False)
            code, out, err = run_tool(root, ["plan", "--json"], trusted="")
            self.assertEqual(code, 2)
            plan = json.loads(out)
            self.assertEqual(plan["missing_keys"], ["dux-kidult226-pacman"])
            digest = plan["plan_digest"]
            code, _, err = run_tool(root, ["apply", "--plan", digest, "--no-sync"], trusted="")
            self.assertEqual(code, 2)
            self.assertIn("not trusted", err.lower())

    def test_plan_drift_blocks_apply(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_name:
            tmp = Path(tmp_name)
            root = create_root(tmp, X86_CONFIG, y900=False)
            code, out, err = run_tool(root, ["plan", "--json"], trusted="dux")
            self.assertEqual(code, 0, err)
            digest = json.loads(out)["plan_digest"]
            with (root / "etc/pacman.conf").open("a", encoding="utf-8") as stream:
                stream.write("\n# edited after plan\n")
            code, _, err = run_tool(root, ["apply", "--plan", digest, "--no-sync"], trusted="dux")
            self.assertEqual(code, 2)
            self.assertIn("changed after plan", err.lower())

    def test_generic_aarch64_ignores_non_y900_device_tree(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_name:
            tmp = Path(tmp_name)
            root = create_root(tmp, X86_CONFIG, y900=False)
            (root / "proc/device-tree/compatible").write_bytes(b"vendor,other-board\0")
            code, out, err = run_tool(root, ["plan", "--json"], trusted="dux", arch="aarch64")
            self.assertEqual(code, 0, err)
            plan = json.loads(out)
            self.assertEqual(plan["platform"]["device"], "generic-aarch64")
            self.assertEqual(plan["targets"], ["dux-aarch64"])

    def test_bilingual_human_plan_output(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_name:
            tmp = Path(tmp_name)
            root = create_root(tmp, X86_CONFIG, y900=False)
            code, out, _ = run_tool(root, ["plan"], trusted="dux")
            self.assertEqual(code, 0)
            self.assertIn("目标仓库", out)
            self.assertIn("Target repositories", out)
            self.assertIn("下一步", out)
            self.assertIn("Next:", out)

    def test_apply_sync_failure_rolls_back_config(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_name:
            tmp = Path(tmp_name)
            root = create_root(tmp, X86_CONFIG, y900=False)
            fake_pacman = tmp / "fakebin" / "pacman"
            fake_pacman.write_text("#!/usr/bin/env bash\nexit 1\n", encoding="utf-8")
            fake_pacman.chmod(fake_pacman.stat().st_mode | stat.S_IXUSR)
            code, out, err = run_tool(root, ["plan", "--json"], trusted="dux")
            self.assertEqual(code, 0, err)
            digest = json.loads(out)["plan_digest"]
            code, _, _ = run_tool(root, ["apply", "--plan", digest], trusted="dux")
            self.assertEqual(code, 1)
            self.assertEqual((root / "etc/pacman.conf").read_text(encoding="utf-8"), X86_CONFIG)
            self.assertFalse((root / "etc/pacman.d/dux-x86_64.mirrors").exists())

    def test_plan_never_contains_raw_pacman_conf(self) -> None:
        with tempfile.TemporaryDirectory() as tmp_name:
            tmp = Path(tmp_name)
            root = create_root(tmp, X86_CONFIG, y900=False)
            code, out, _ = run_tool(root, ["plan", "--json"], trusted="dux")
            self.assertEqual(code, 0)
            plan = json.loads(out)
            self.assertNotIn("Core repository", json.dumps(plan))
            self.assertNotIn("pacman.conf", json.dumps(plan["summary"]))


if __name__ == "__main__":
    unittest.main()
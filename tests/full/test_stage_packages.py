import importlib.util
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch


SCRIPT = Path(__file__).resolve().parents[2] / "scripts/full/stage_packages.py"
spec = importlib.util.spec_from_file_location("stage_packages", SCRIPT)
stage_packages = importlib.util.module_from_spec(spec)
assert spec.loader
spec.loader.exec_module(stage_packages)


class ParseSumsTests(unittest.TestCase):
    def test_parses_gnu_and_binary_checksum_lines(self):
        digest = "a" * 64
        self.assertEqual(stage_packages.parse_sums(f"{digest}  a.pkg\n{digest} *b.pkg\n".encode()), {"a.pkg": digest, "b.pkg": digest})

    def test_rejects_traversal_and_duplicate_entries(self):
        digest = "a" * 64
        for payload in (f"{digest}  ../bad.pkg\n", f"{digest}  a.pkg\n{digest}  a.pkg\n"):
            with self.subTest(payload=payload), self.assertRaises(stage_packages.StageError):
                stage_packages.parse_sums(payload.encode())


class PackageValidationTests(unittest.TestCase):
    def test_full_support_manifest_keeps_public_calibrated_audio_package(self):
        manifest_path = SCRIPT.parent / "public-packages.json"
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        self.assertIn("y900-audio-firmware", manifest["support"]["packages"])

    def test_archive_member_paths_are_confined(self):
        for member in ("home/alice/test", "root/.config", "../escape", "/absolute", "usr/../../escape", "bad\nname", r"usr\escape"):
            with self.subTest(member=member), self.assertRaises(stage_packages.StageError):
                stage_packages.validate_member_path(member, "sample.pkg.tar.zst")

    def test_link_targets_may_normalize_inside_but_not_outside_package(self):
        stage_packages.validate_link_target("usr/bin/tool", "../lib/tool", False, "sample.pkg.tar.zst")
        with self.assertRaisesRegex(stage_packages.StageError, "escapes package root"):
            stage_packages.validate_link_target("usr/tool", "../../etc/passwd", False, "sample.pkg.tar.zst")

    def test_conflicts_between_selected_packages_are_rejected(self):
        with self.assertRaisesRegex(stage_packages.StageError, "conflict"):
            stage_packages.validate_selected_conflicts([
                {"name": "alpha", "provides": [], "conflicts": ["beta"]},
                {"name": "beta", "provides": [], "conflicts": []},
            ])

    def test_external_dependencies_are_allowed_for_alarm_repo(self):
        stage_packages.validate_selected_conflicts([
            {"name": "alpha", "depends": ["glibc"], "provides": ["alpha-compat"], "conflicts": ["alpha-compat"]}
        ])


class ReleaseSelectionTests(unittest.TestCase):
    def test_skips_draft_prerelease_and_incomplete_release(self):
        releases = [
            {"tag_name": "desktop-next", "draft": False, "prerelease": True, "assets": [{"name": "SHA256SUMS"}]},
            {"tag_name": "desktop-old", "draft": False, "prerelease": False, "assets": []},
            {"tag_name": "desktop-good", "draft": False, "prerelease": False, "assets": [{"name": "SHA256SUMS"}]},
        ]
        with patch.object(stage_packages, "github_json", return_value=releases):
            self.assertEqual(stage_packages.release_for("owner/repo", "desktop-", None)["tag_name"], "desktop-good")

    def test_chooses_aarch64_asset_not_x86(self):
        release = {"tag_name": "desktop-x", "assets": [
            {"name": "niri-1-x86_64.pkg.tar.zst"},
            {"name": "niri-2-aarch64.pkg.tar.zst"},
        ]}
        self.assertEqual(stage_packages.choose_asset(release, "niri")["name"], "niri-2-aarch64.pkg.tar.zst")

    def test_prefers_stable_candidate_when_release_keeps_beta(self):
        release = {"tag_name": "desktop-x", "assets": [
            {"name": "dux-shell-touch-2.2.0-1-aarch64.pkg.tar.zst"},
            {"name": "dux-shell-touch-2.3.beta.r215-1-aarch64.pkg.tar.zst"},
        ]}
        self.assertEqual(stage_packages.choose_asset(release, "dux-shell-touch")["name"], "dux-shell-touch-2.2.0-1-aarch64.pkg.tar.zst")


class StageTests(unittest.TestCase):
    def test_frozen_desktop_handoff_uses_exact_checksums_and_includes_companion(self):
        frozen = SCRIPT.parents[2] / "private-inputs/desktop/frozen-20270101"
        config = json.loads((SCRIPT.parent / "public-packages.json").read_text(encoding="utf-8"))
        records, source, sums = stage_packages.stage_frozen_desktop(frozen, config)
        self.assertEqual(len(records), 8)
        self.assertIn("y900-porting-services", {record["info"]["name"] for record in records})
        niri = next(record for record in records if record["info"]["name"] == "niri-dux-touch")
        self.assertEqual(niri["info"]["sha256"], "1686fc96b219d8ba713489d42519ac1d8de8f7f47c3aa936940b45d84a4e36c4")
        self.assertEqual(source["kind"], "desktop-frozen")
        self.assertIn(b"MANIFEST.tsv", sums)

    def test_stage_writes_only_selected_packages_and_metadata(self):
        checksum = "b" * 64
        desktop_assets = [{"name": "SHA256SUMS", "browser_download_url": "sum-d"}]
        support_assets = [{"name": "SHA256SUMS", "browser_download_url": "sum-s"}]
        for pkg in ("niri", "support"):
            name = f"{pkg}-1-aarch64.pkg.tar.zst"
            asset = {"name": name, "browser_download_url": name, "digest": f"sha256:{checksum}"}
            (desktop_assets if pkg == "niri" else support_assets).append(asset)
        releases = {
            "desktop": {"tag_name": "desktop-test", "assets": desktop_assets},
            "support": {"tag_name": "y900-device-support-test", "assets": support_assets},
        }
        config = {
            "architecture": "aarch64",
            "desktop": {"repository": "o/d", "tag_prefix": "desktop-", "packages": {"niri": "niri"}},
            "support": {"repository": "o/s", "tag_prefix": "y900-device-support-", "packages": ["support"]},
        }
        def get_release(repo, prefix, tag):
            return releases["desktop" if prefix == "desktop-" else "support"]
        def fetch(url, limit=None):
            if url == "sum-d":
                return f"{checksum}  niri-1-aarch64.pkg.tar.zst\n".encode()
            if url == "sum-s":
                return f"{checksum}  support-1-aarch64.pkg.tar.zst\n".encode()
            return b""
        def fake_cached(asset, expected, repository, tag, cache_root):
            dest = cache_root / asset["name"]
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(b"validated fixture")
            return dest
        def fake_inspect(path, name, arch):
            return {"name": name, "version": "1-1", "architecture": arch, "depends": [], "conflicts": [], "provides": []}
        with tempfile.TemporaryDirectory() as tmp, \
             patch.object(stage_packages, "MANIFEST_PATH", Path(tmp) / "manifest.json"), \
             patch.object(stage_packages, "release_for", side_effect=get_release), \
             patch.object(stage_packages, "fetch_bytes", side_effect=fetch), \
             patch.object(stage_packages, "cached_package", side_effect=fake_cached), \
             patch.object(stage_packages, "inspect_package", side_effect=fake_inspect):
            stage_packages.MANIFEST_PATH.write_text(__import__("json").dumps(config))
            target = Path(tmp) / "out"
            stage_packages.stage(target, None, None)
            self.assertEqual((target / "packages.txt").read_text(), "niri\nsupport\n")
            self.assertTrue((target / "niri-1-aarch64.pkg.tar.zst").is_file())
            self.assertEqual(len(__import__("json").loads((target / "sources.json").read_text())["sources"]), 2)


class CacheTests(unittest.TestCase):
    def test_reuses_verified_cache_and_preserves_bad_cache(self):
        data = b"cached public package fixture"
        digest = __import__("hashlib").sha256(data).hexdigest()
        asset = {"name": "demo-1-aarch64.pkg.tar.zst", "browser_download_url": "https://example.invalid/demo"}
        with tempfile.TemporaryDirectory() as tmp:
            cache_root = Path(tmp)
            calls = []
            def fake_download(url, destination, expected, repository, tag):
                calls.append(url)
                destination.write_bytes(data)
            with patch.object(stage_packages, "download", side_effect=fake_download):
                first = stage_packages.cached_package(asset, digest, "owner/repo", "tag", cache_root)
                second = stage_packages.cached_package(asset, digest, "owner/repo", "tag", cache_root)
            self.assertEqual(first, second)
            self.assertEqual(calls, [asset["browser_download_url"]])
            first.write_bytes(b"not the expected asset")
            with self.assertRaisesRegex(stage_packages.StageError, "preserved, not overwritten"):
                stage_packages.cached_package(asset, digest, "owner/repo", "tag", cache_root)
            self.assertEqual(first.read_bytes(), b"not the expected asset")


if __name__ == "__main__":
    unittest.main()

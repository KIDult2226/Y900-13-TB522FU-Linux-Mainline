import importlib.util
import json
import os
import tempfile
import unittest
from pathlib import Path


SCRIPT = Path(__file__).resolve().parents[2] / "scripts/full/reference.py"
SPEC = importlib.util.spec_from_file_location("reference", SCRIPT)
reference = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(reference)


class ReferenceInventoryTests(unittest.TestCase):
    def test_parse_packages_and_current_source_matching(self):
        packages = reference.parse_packages("alpha 1-1\nbeta 2-3\ninvalid\n")
        repos = reference.parse_repo_packages(
            "core alpha 1-1\nextra beta 2-2\ncommunity beta 2-3\n"
        )
        self.assertEqual(packages, {"alpha": "1-1", "beta": "2-3"})
        sources = reference.source_records(packages, repos)
        self.assertEqual(sources["alpha"], {"status": "matched", "repo": "core"})
        self.assertEqual(sources["beta"]["status"], "matched")
        self.assertEqual(sources["beta"]["repo"], "community")

    def test_source_uncertainty_for_foreign_or_stale_package(self):
        result = reference.source_records(
            {"foreign": "1", "stale": "2"},
            {"stale": [("extra", "3")]},
        )
        self.assertEqual(result["foreign"]["reason"], "not-in-current-repos")
        self.assertEqual(result["stale"]["reason"], "version-not-in-current-repos")

    def test_enabled_services_reject_instances_and_non_services(self):
        raw = """dbus.service enabled enabled
foo@bar.service enabled enabled
foo@.service enabled enabled
bad.service/instance enabled enabled
timer.timer enabled enabled
"""
        self.assertEqual(reference.parse_services(raw), ["dbus.service"])

    def test_compare_reports_missing_versions_and_extra(self):
        result = reference.compare(
            {"packages": {"a": "1", "b": "2"}},
            {"packages": {"a": "3", "c": "4"}},
        )
        self.assertEqual(result["missing"], ["b"])
        self.assertEqual(result["extra"], ["c"])
        self.assertEqual(result["version_differences"],
                         [{"name": "a", "reference": "1", "target": "3"}])

    def test_candidates_only_exact_official_source_matches(self):
        inventory = {"packages": {"a": "1", "custom": "1", "uncertain": "1"},
                     "sources": {"a": {"status": "matched", "repo": "core"},
                                 "custom": {"status": "matched", "repo": "y900"},
                                 "uncertain": {"status": "uncertain", "repo": "extra"}}}
        self.assertEqual(reference.official_candidates(inventory), ["a"])

    def test_existing_parent_mode_unchanged(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "inventory.json"
            path.parent.chmod(0o750)
            reference.write_private(path, {"schema": 1})
            self.assertEqual(path.parent.stat().st_mode & 0o777, 0o750)

    def test_private_write_mode(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "nested" / "inventory.json"
            reference.write_private(path, {"schema": 1})
            self.assertEqual(path.stat().st_mode & 0o777, 0o600)
            self.assertEqual(path.parent.stat().st_mode & 0o777, 0o700)
            self.assertEqual(json.loads(path.read_text()), {"schema": 1})


if __name__ == "__main__":
    unittest.main()

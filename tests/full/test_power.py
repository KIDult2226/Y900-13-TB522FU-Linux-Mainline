import tempfile
from pathlib import Path
import unittest
from scripts.full.power import check, POLICY

REPO = Path(__file__).resolve().parents[2]


class PowerPolicyTests(unittest.TestCase):
    def test_reject_stale_or_missing_policy(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            path = root / POLICY
            path.parent.mkdir(parents=True)
            with self.assertRaises(ValueError):
                check(root)
            config = ("[cpufreq]\nBalancedSustainablePowerUw=2000000\n"
                      "BalancedSwitchOnMilliC=55000\nBalancedThermalTripMilliC=60000\n"
                      "ScxLavd=false\nPowerSaverMaxFrequency=40%\n")
            path.write_text(config)
            check(root)
            for invalid in (config.replace("2000000", "250000"),
                            config.replace("55000", "45000"),
                            config.replace("ScxLavd=false", "ScxLavd=true")):
                path.write_text(invalid)
                with self.assertRaises(ValueError):
                    check(root)

    def test_public_recipe_builds_fixed_ppd_and_policy_is_package_owned(self):
        recipe = REPO / "packages/power-profiles-daemon"
        pkgbuild = (recipe / "PKGBUILD").read_text()
        self.assertIn("pkgver=0.30", pkgbuild)
        self.assertIn("pkgrel=18", pkgbuild)
        self.assertIn("0010-y900-balanced-ipa-tuning.patch", pkgbuild)
        self.assertIn("90-y900-power.conf", pkgbuild)
        self.assertTrue((recipe / "0010-y900-balanced-ipa-tuning.patch").is_file())
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            target = root / POLICY
            target.parent.mkdir(parents=True)
            target.write_text((recipe / "etc/power-profiles-daemon.conf.d/90-y900-power.conf").read_text())
            check(root)
        build = (REPO / "scripts/full/build.sh").read_text()
        self.assertIn("makepkg -C --nodeps --nocheck", build)
        self.assertIn("PKGDEST=/stage/ppd-out", build)
        self.assertIn("install -m644 \"$built_ppd\" /stage/", build)
        self.assertIn("(vercmp \"$ppd_ver\" 0.30-16) >= 0", build)
        self.assertNotIn("power_mode=disabled", build)
        self.assertIn("targets[$ppd]=\"y900-build/$ppd\"", build)

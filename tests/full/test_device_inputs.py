"""Verify narrowly selected TB522FU factory sensor calibration inputs."""
import subprocess
import tarfile
import tempfile
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "firmware/device-inputs/tb522fu-sensor-factory-calibration.tar.gz"
SCRIPT = ROOT / "flash/arch/make-device-runtime-overlay.sh"


class DeviceInputTests(unittest.TestCase):
    def test_factory_calibration_archive_is_exact_and_state_is_filtered(self):
        with tarfile.open(ARCHIVE, "r:gz") as archive:
            members = archive.getmembers()
            names = {member.name for member in members}
            self.assertEqual(len(members), 31)
            self.assertTrue(all(member.isfile() for member in members))
            self.assertTrue(all(
                name == "registry/ads610x_cali.dat"
                or (name.startswith("registry/") and "fac_cal" in name)
                for name in names
            ))
            self.assertFalse(any(
                token in name for name in names
                for token in ("serial", "mac", "parsed_file_list", "gyro_cal_persist", "gyro_cal_table")
            ))

    def test_runtime_overlay_imports_only_pinned_factory_calibration_records(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "runtime"
            subprocess.run(["bash", str(SCRIPT), str(out)], check=True, capture_output=True, text=True)
            state = out / "usr/share/qcom/sm8750/Lenovo/TB522FU/sensors/state"
            files = {p.relative_to(state).as_posix() for p in (state / "registry").iterdir()}
            with tarfile.open(ARCHIVE, "r:gz") as archive:
                self.assertEqual(files, {m.name for m in archive.getmembers()})
                for member in archive.getmembers():
                    extracted = archive.extractfile(member)
                    assert extracted
                    self.assertEqual((state / member.name).read_bytes(), extracted.read())
            self.assertFalse((state / "parsed_file_list.csv").exists())
            self.assertFalse((state / "registry/sns_gyro_cal_persist_s0").exists())
            self.assertFalse((state / "vendor").exists())


if __name__ == "__main__":
    unittest.main()

"""Verify narrowly selected TB522FU factory sensor calibration inputs."""
import subprocess
import tarfile
import tempfile
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "firmware/device-inputs/tb522fu-sensor-factory-calibration.tar.gz"
CAMERA_ARCHIVE = ROOT / "firmware/device-inputs/tb522fu-camera-module-calibration.tar.gz"
SCRIPT = ROOT / "flash/arch/make-device-runtime-overlay.sh"
FIRMWARE_SCRIPT = ROOT / "flash/arch/make-firmware-overlay.sh"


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
            camera_root = out / "usr/share/qcom/sm8750/Lenovo/TB522FU/camera-calibration"
            with tarfile.open(CAMERA_ARCHIVE, "r:gz") as archive:
                for member in archive.getmembers():
                    payload = archive.extractfile(member)
                    assert payload
                    self.assertEqual((camera_root / member.name).read_bytes(), payload.read())

    def test_camera_archive_keeps_calibration_images_and_redacts_known_serial(self):
        expected = {
            "ov02b10-otp.bin": 32,
            "ov13b10-eeprom.bin": 8192,
            "sc820acs-eeprom.bin": 4096,
        }
        with tarfile.open(CAMERA_ARCHIVE, "r:gz") as archive:
            members = {member.name: member for member in archive.getmembers()}
            self.assertEqual(set(members), set(expected))
            self.assertTrue(all(member.isfile() for member in members.values()))
            for name, size in expected.items():
                payload = archive.extractfile(members[name])
                assert payload
                data = payload.read()
                self.assertEqual(len(data), size)
                if name == "ov13b10-eeprom.bin":
                    self.assertEqual(data[0x1840:0x1850], bytes(16))

    def test_camera_archive_records_parse_as_functional_calibration(self):
        source = r'''#include "y900_eeprom_parse.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv) {
    (void)argc;
    unsigned char data[8192];
    size_t size = fread(data, 1, sizeof(data), stdin);
    struct y900_eep_parsed parsed;
    struct y900_eep_opts options;
    memset(&parsed, 0, sizeof(parsed));
    y900_eep_default_opts(&options);
    int rc = y900_eep_parse((enum y900_eep_sensor)atoi(argv[1]), data, size,
                            &options, &parsed);
    printf("%d %u %u %u %u %u\n", rc, parsed.awb.present,
           parsed.awb.has_golden, parsed.af.present, parsed.lsc.present,
           parsed.pdaf.present);
    return rc != Y900_EEP_OK;
}'''
        with tempfile.TemporaryDirectory() as tmp:
            temp = Path(tmp)
            c_file = temp / "parse.c"
            binary = temp / "parse"
            c_file.write_text(source)
            subprocess.run([
                "cc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror",
                "-I", str(ROOT / "packages/y900-ipe-3a"), str(c_file),
                str(ROOT / "packages/y900-ipe-3a/y900_eeprom_parse.c"),
                "-o", str(binary),
            ], check=True, capture_output=True, text=True)
            with tarfile.open(CAMERA_ARCHIVE, "r:gz") as archive:
                cases = (
                    ("ov13b10-eeprom.bin", "0", "0 1 1 1 1 1\n"),
                    ("sc820acs-eeprom.bin", "1", "0 1 1 0 1 0\n"),
                    ("ov02b10-otp.bin", "2", "0 1 1 0 0 0\n"),
                )
                for name, sensor, expected in cases:
                    payload = archive.extractfile(name)
                    assert payload
                    result = subprocess.run(
                        [str(binary), sensor], input=payload.read(),
                        check=True, capture_output=True,
                    )
                    self.assertEqual(result.stdout.decode(), expected)

    def test_bundled_firmware_overlay_matches_108_entry_manifest(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "firmware"
            result = subprocess.run(
                ["bash", str(FIRMWARE_SCRIPT), "bundled", str(out)],
                check=True, capture_output=True, text=True,
            )
            self.assertIn("firmware manifest verified: 108 files", result.stdout)
            self.assertEqual(
                (out / "usr/lib/firmware/qcom/sm8750/TB522FU-skt-tplg.bin").read_bytes(),
                (ROOT / "audio/firmware/TB522FU-skt-tplg.bin").read_bytes(),
            )


if __name__ == "__main__":
    unittest.main()

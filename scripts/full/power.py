#!/usr/bin/env python3
"""Check the final package-owned TB522FU policy; never turn on the outdated balanced defaults."""
import configparser
from pathlib import Path
import sys

POLICY = "etc/power-profiles-daemon.conf.d/90-y900-power.conf"
EXPECTED = {
    "BalancedSustainablePowerUw": "2000000",
    "BalancedSwitchOnMilliC": "55000",
    "BalancedThermalTripMilliC": "60000",
    "ScxLavd": "false",
}


def check(root):
    policy = root / POLICY
    if policy.is_symlink() or not policy.is_file():
        raise ValueError("missing package-owned Y900 power configuration")
    config = configparser.ConfigParser(interpolation=None)
    config.optionxform = str
    config.read(policy)
    for key, value in EXPECTED.items():
        if config.get("cpufreq", key, fallback=None) != value:
            raise ValueError(f"review {key} before enabling Y900 PPD (expected {value})")


if __name__ == "__main__":
    check(Path(sys.argv[1]))

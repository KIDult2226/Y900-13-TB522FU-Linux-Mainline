#!/usr/bin/env python3
"""Export TB522FU Dolby DAP2 profile parameter dumps from dax-default.xml.

The proprietary DMS parameter dump for profile Music / tuning speaker_landscape
is the base template (already packaged in the private runtime archive).  The
XML profile block supplies every profile-dependent field; tuning-level data is
already present in the base dump.  Generated files use the DMS helper format:
one `pid count values...` line per DAP2 parameter.
"""
from __future__ import annotations

import argparse
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

# Profile fields mapped to 4-character Dap2Process parameter ids (little-endian).
PROFILE_PARAMS = {
    "iea": "ieq-amount",
    "dea": "dialog-enhancer-amount",
    "vmb": "volmax-boost",
    "dsb": "surround-boost",
    "dvla": "volume-leveler-amount",
    "mdle": "mi-dv-leveler-steering-enable",
    "msce": "mi-surround-compressor-steering-enable",
    "miee": "mi-ieq-steering-enable",
    "mave": "mi-adaptive-virtualizer-steering-enable",
    "mvbe": "mi-virtualizer-binaural-steering-enable",
    "deon": "dialog-enhancer-enable",
    "dvle": "volume-leveler-enable",
    "geon": "graphic-equalizer-enable",
    "beon": "bass-enhancer-enable",
    "hpon": "hearing-protection-enable",
    "ieon": "ieq-enable",
    "mdee": "mi-dialog-enhancer-steering-enable",
}

PROFILES = (("dynamic", "Dynamic"), ("movie", "Movie"),
            ("music", "Music"), ("game", "game"))


def param_id(name: str) -> int:
    raw = name.encode("ascii")
    if len(raw) not in (3, 4):
        raise SystemExit(f"bad parameter name: {name!r}")
    return int.from_bytes(raw, "little")


def xml_profile_fields(root: ET.Element, name: str) -> dict[str, int]:
    for prof in root.findall("profile"):
        if prof.attrib.get("name") != name:
            continue
        out: dict[str, int] = {}
        data = prof.find("data")
        if data is None:
            raise SystemExit(f"profile {name!r} has no data")
        nodes = [c for c in data if c.tag != "endpoint_type" and len(c) == 0]
        for ep in data.findall("endpoint_type"):
            if ep.attrib.get("id") != "speaker":
                continue
            nodes.extend(c for c in ep if len(c) == 0)
        for child in nodes:
            value = child.attrib.get("value")
            if value is None:
                continue
            if value == "true":
                out[child.tag] = 1
            elif value == "false":
                out[child.tag] = 0
            else:
                try:
                    out[child.tag] = int(value)
                except ValueError:
                    pass
        return out
    raise SystemExit(f"profile {name!r} not found in XML")


def read_params(path: Path) -> list[tuple[int, list[int]]]:
    rows: list[tuple[int, list[int]]] = []
    for lineno, line in enumerate(path.read_text().splitlines(), 1):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        nums = [int(x) for x in line.split()]
        if len(nums) < 2 or nums[1] != len(nums) - 2:
            raise SystemExit(f"{path}:{lineno}: malformed params line")
        rows.append((nums[0], nums[2:]))
    return rows


def patch_params(rows: list[tuple[int, list[int]]],
                 fields: dict[str, int]) -> list[tuple[int, list[int]]]:
    want = {param_id(code): (code, field)
            for code, field in PROFILE_PARAMS.items()}
    seen = set()
    out: list[tuple[int, list[int]]] = []
    for pid, values in rows:
        if pid in want:
            code, field = want[pid]
            if field not in fields:
                raise SystemExit(f"XML profile missing field {field} for {code}")
            if len(values) != 1:
                raise SystemExit(f"params {code} has {len(values)} values")
            values = [fields[field]]
            seen.add(pid)
        out.append((pid, values))
    missing = sorted(set(want) - seen)
    if missing:
        raise SystemExit("base params missing fields: " +
                         ", ".join(want[p][1] for p in missing))
    return out


def write_params(path: Path, rows: list[tuple[int, list[int]]]) -> None:
    lines = []
    for pid, values in rows:
        lines.append(" ".join(str(x) for x in (pid, len(values), *values)))
    path.write_text("\n".join(lines) + "\n")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("xml", type=Path)
    ap.add_argument("base_landscape", type=Path)
    ap.add_argument("base_portrait", type=Path)
    ap.add_argument("out_dir", type=Path)
    args = ap.parse_args()

    root = ET.parse(args.xml).getroot()
    base_l = read_params(args.base_landscape)
    base_p = read_params(args.base_portrait)
    # Sanity: the base landscape dump is the XML Music speaker profile.
    music = xml_profile_fields(root, "Music")
    for code, field in PROFILE_PARAMS.items():
        pid = param_id(code)
        row = dict(base_l).get(pid)
        if row is None:
            raise SystemExit(f"base missing {code}")
        if row != [music[field]]:
            raise SystemExit(f"base {code}={row} != XML Music {field}={music[field]}")

    args.out_dir.mkdir(parents=True, exist_ok=True)
    outputs: dict[str, list[tuple[int, list[int]]]] = {}
    for short, xml_name in PROFILES:
        fields = xml_profile_fields(root, xml_name)
        landscape = patch_params(base_l, fields)
        portrait = patch_params(base_p, fields)
        write_params(args.out_dir / f"{short}-landscape.params", landscape)
        write_params(args.out_dir / f"{short}-portrait.params", portrait)
        outputs[short] = landscape
        print(f"{short}: landscape/profile fields applied from {xml_name}")
    # Legacy names stay valid for rotation wrapper/backward compatibility.
    (args.out_dir / "landscape.params").write_bytes(
        (args.out_dir / "music-landscape.params").read_bytes())
    (args.out_dir / "portrait.params").write_bytes(
        (args.out_dir / "music-portrait.params").read_bytes())
    (args.out_dir / "game.params").write_bytes(
        (args.out_dir / "game-landscape.params").read_bytes())
    return 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Export TB522FU Dolby DAP2 profile parameter dumps from dax-default.xml.

The raw DMS parameter dump for profile Music / tuning speaker_landscape is a
skeleton: it supplies the 80 DAP2 parameter ids/row layout and order.  Every
profile-level field and every tuning-level field (speaker_landscape,
speaker_portrait, speaker_game) is read from the stock vendor XML and patched
into the skeleton.  The loud profile is generated from the real speaker_game
(landscape) / speaker_portrait (portrait) tuning baseplates with raised
loudness targets.

Generated files use the DMS helper format: one `pid count values...` line per
DAP2 parameter.
"""
from __future__ import annotations

import argparse
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

# Dap2Process setParam ids (3/4 ASCII chars packed little-endian) mapped to
# XML profile fields.  Types: int | bool | list.
PROFILE_PARAMS = {
    "iea": ("ieq-amount", "int"),
    "dea": ("dialog-enhancer-amount", "int"),
    "ded": ("dialog-enhancer-ducking", "int"),
    "vmb": ("volmax-boost", "int"),
    "dsb": ("surround-boost", "int"),
    "dvla": ("volume-leveler-amount", "int"),
    "dvli": ("volume-leveler-in-target", "int"),
    "dvlo": ("volume-leveler-out-target", "int"),
    "dplp": ("peak-value", "int"),
    "plb": ("calibration-boost", "int"),
    "svsb": ("virtualizer-start-band", "int"),
    "mdle": ("mi-dv-leveler-steering-enable", "bool"),
    "msce": ("mi-surround-compressor-steering-enable", "bool"),
    "miee": ("mi-ieq-steering-enable", "bool"),
    "mave": ("mi-adaptive-virtualizer-steering-enable", "bool"),
    "mvbe": ("mi-virtualizer-binaural-steering-enable", "bool"),
    "mdee": ("mi-dialog-enhancer-steering-enable", "bool"),
    "deon": ("dialog-enhancer-enable", "bool"),
    "dvle": ("volume-leveler-enable", "bool"),
    "geon": ("graphic-equalizer-enable", "bool"),
    "beon": ("bass-enhancer-enable", "bool"),
    "hpon": ("hearing-protection-enable", "bool"),
    "ieon": ("ieq-enable", "bool"),
    "ngon": ("surround-decoder-enable", "bool"),
    "hpaa": ("hearing-protection-attenuation-attack-time", "int"),
    "hpat": ("hearing-protection-rms-attenuation-target", "int"),
    "hpar": ("hearing-protection-attenuation-release-time", "int"),
    "hptw": ("hearing-protection-rms-averaging-time-win-len", "int"),
    "dvme": ("volume-modeler-enable", "bool"),
    "rvsa": ("reverb-suppression-amount", "int"),
    "rvse": ("reverb-suppression-enable", "bool"),
    "hvm": ("headphone-virtualizer-mode", "int"),
    "hvrc": ("advanced-headphone-virtualizer-rendering-config", "list"),
    "hlra": ("advanced-headphone-virtualizer-lr-angle", "int"),
    "sdfa": ("surround-decoder-diffuse-relocating-to-front-amount", "int"),
    "vssd": ("headphone-virtualizer-steerer-source-distance", "int"),
}

# Tuning names selected for each orientation.  Every profile uses the stock
# matching speaker tuning; the previous export used speaker_landscape for all
# outputs, which hid the genuine portrait and game tuning differences.
TUNING_NAMES = {
    "landscape": "speaker_landscape",
    "portrait": "speaker_portrait",
}
PROFILE_TUNING_NAMES = {
    ("game", "landscape"): "speaker_game",
    ("loud", "landscape"): "speaker_game",
    ("loud", "portrait"): "speaker_portrait",
}

PROFILES = (("dynamic", "Dynamic"), ("movie", "Movie"),
            ("music", "Music"), ("game", "game"))

# Loud profile overrides relative to the real speaker_game / speaker_portrait
# baseplates.  Values are DAP Q4 dB where applicable.  Tuning thresholds in
# arbs are relaxed by LOUD_ARBS_RELAX_Q4 on isolated bands so the regulator
# engages later; vmb/dvlo raise the loudness ceiling and leveler target by 4 dB
# over a typical 8 dB ceiling / -16 dBFS target.  See README for QEMU
# measurements.
LOUD_VMB = 192          # 12 dB (Q4)
LOUD_DVLO = -192        # -12 dBFS (Q4)
LOUD_DVLA = 3           # mild volume-leveler amount (Q4 steps as stock Movie)
LOUD_ARBS_RELAX_Q4 = 48 # +3 dB relaxation of isolated-band regulator thresholds


def param_id(name: str) -> int:
    raw = name.encode("ascii")
    if len(raw) not in (3, 4):
        raise SystemExit(f"bad parameter name: {name!r}")
    return int.from_bytes(raw, "little")


def _scalar_int(value: str) -> int:
    if value == "true":
        return 1
    if value == "false":
        return 0
    return int(value)


def _scalar_list(value: str) -> list[int]:
    return [int(x) for x in value.split(",") if x != ""]


def xml_profile_fields(root: ET.Element, name: str) -> dict[str, object]:
    for prof in root.findall("profile"):
        if prof.attrib.get("name") != name:
            continue
        out: dict[str, object] = {}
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
            if child.tag in ("advanced-headphone-virtualizer-rendering-config",):
                out[child.tag] = _scalar_list(value)
            else:
                out[child.tag] = _scalar_int(value)
        return out
    raise SystemExit(f"profile {name!r} not found in XML")


def xml_tuning_data(root: ET.Element, name: str) -> ET.Element:
    for tuning in root.findall("tuning"):
        if tuning.attrib.get("name") != name:
            continue
        if tuning.attrib.get("endpoint_type") != "speaker":
            raise SystemExit(f"tuning {name!r} is not a speaker tuning")
        data = tuning.find("data")
        if data is None:
            raise SystemExit(f"tuning {name!r} has no data")
        return data
    raise SystemExit(f"tuning {name!r} not found in XML")


def _leaf_int(data: ET.Element, tag: str) -> int:
    node = data.find(tag)
    if node is None or node.attrib.get("value") is None:
        raise SystemExit(f"tuning missing field {tag}")
    return _scalar_int(node.attrib["value"])


def _leaf_csv(data: ET.Element, tag: str) -> list[int]:
    node = data.find(tag)
    if node is None or node.attrib.get("value") is None:
        raise SystemExit(f"tuning missing field {tag}")
    return _scalar_list(node.attrib["value"])


def xml_tuning_fields(root: ET.Element, name: str) -> dict[str, list[int]]:
    data = xml_tuning_data(root, name)

    def enc_aobs() -> list[int]:
        bands = data.findall("audio-optimizer-bands/band_optimizer")
        if not bands:
            raise SystemExit("tuning has no audio-optimizer-bands")
        return ([len(bands), 2]
                + [int(b.attrib["frequency"]) for b in bands]
                + [int(b.attrib["gain_left"]) for b in bands]
                + [int(b.attrib["gain_right"]) for b in bands])

    def enc_arbs() -> list[int]:
        bands = data.findall("regulator-tuning/band_regulator")
        if not bands:
            raise SystemExit("tuning has no regulator-tuning")
        return ([len(bands)]
                + [int(b.attrib["frequency"]) for b in bands]
                + [int(b.attrib["threshold_low"]) for b in bands]
                + [int(b.attrib["threshold_high"]) for b in bands]
                + [1 if b.attrib["isolated_band"] == "true" else 0
                   for b in bands])

    def enc_rssa() -> list[int]:
        left = _leaf_csv(data, "regulator-sibilance-suppress-amounts-left")
        right = _leaf_csv(data, "regulator-sibilance-suppress-amounts-right")
        if len(left) != len(right):
            raise SystemExit("sibilance suppress left/right length mismatch")
        return [2, len(left)] + left + right

    def enc_ceqt() -> list[int]:
        left = _leaf_csv(data, "complex-equalizer-tuning-left")
        right = _leaf_csv(data, "complex-equalizer-tuning-right")
        if len(left) != len(right):
            raise SystemExit("complex-equalizer left/right length mismatch")
        return [2, len(left)] + left + right

    def enc_dom() -> list[int]:
        matrix = data.findall("output-mode/mix_matrix/element")
        if not matrix:
            raise SystemExit("tuning has no output-mode/mix_matrix")
        out = [0, 0, 1]
        for el in matrix:
            out.extend(_scalar_list(el.attrib["value"]))
        return out

    def enc_freqs(tag: str) -> list[int]:
        node = data.find(tag)
        if node is None:
            raise SystemExit(f"tuning missing field {tag}")
        return [int(node.attrib["frequency_low"]),
                int(node.attrib["frequency_high"])]

    def enc_subgains() -> list[int]:
        node = data.find("virtual-bass-subgains")
        if node is None:
            raise SystemExit("tuning missing virtual-bass-subgains")
        return [int(node.attrib[f"harmonic_{h}"]) for h in (2, 3, 4)]

    def enc_arsa() -> list[int]:
        vals = _leaf_csv(data, "regulator-stress-amount")
        if len(vals) < 2:
            raise SystemExit("tuning regulator-stress-amount too short")
        # Stock DMS dump carries a stereo pair (count=2) from the XML list.
        return [2, vals[0], vals[1]]

    encoders = {
        "aobs": enc_aobs,
        "arbs": enc_arbs,
        "rssa": enc_rssa,
        "ceqt": enc_ceqt,
        "dom": enc_dom,
        "beb": lambda: [_leaf_int(data, "bass-enhancer-boost")],
        "becf": lambda: [_leaf_int(data, "bass-enhancer-cutoff-frequency")],
        "bew": lambda: [_leaf_int(data, "bass-enhancer-width")],
        "ceon": lambda: [_leaf_int(data, "complex-equalizer-enable")],
        "dvlc": lambda: [_leaf_int(data, "volume-leveler-compressor-enable")],
        "dvmc": lambda: [_leaf_int(data, "volume-modeler-calibration")],
        "svm": lambda: [_leaf_int(data, "speaker-virtualizer-mode")],
        "svrc": lambda: _leaf_csv(
            data, "advanced-speaker-virtualizer-rendering-config"),
        "avsb": lambda: [_leaf_int(data, "advanced-speaker-virtualizer-start-bin")],
        "arod": lambda: [_leaf_int(data, "regulator-overdrive")],
        "arsa": enc_arsa,
        "artp": lambda: [_leaf_int(data, "regulator-timbre-preservation")],
        "ards": lambda: [_leaf_int(data, "regulator-distortion-slope")],
        "aron": lambda: [_leaf_int(data, "regulator-enable")],
        "arde": lambda: [_leaf_int(data, "regulator-speaker-dist-enable")],
        "rsse": lambda: [_leaf_int(data, "regulator-sibilance-suppress-enable")],
        "dhfm": lambda: [_leaf_int(data, "height-filter-mode")],
        "vbm": lambda: [_leaf_int(data, "virtual-bass-mode")],
        "vbog": lambda: [_leaf_int(data, "virtual-bass-overall-gain")],
        "vbsg": lambda: [_leaf_int(data, "virtual-bass-slope-gain")],
        "vbmf": lambda: enc_freqs("virtual-bass-mix-freqs"),
        "vbsf": lambda: enc_freqs("virtual-bass-src-freqs"),
        "vbhg": enc_subgains,
        "vbhm": lambda: _leaf_csv(data, "virtual-bass-harmgains"),
        "vbhb": lambda: _leaf_csv(data, "virtual-bass-hybgains"),
        "vbrg": lambda: [_leaf_int(data, "virtual-bass-rolloff-gain")],
        "vbbg": lambda: [_leaf_int(data, "virtual-bass-blend-linear-gain")],
        "vbmx": lambda: _leaf_csv(data, "virtual-bass-mix-frequency"),
        "vbct": lambda: _leaf_csv(data, "virtual-bass-compressor-tuning"),
        "bmdt": lambda: _leaf_csv(data, "bass-mbdrc-tuning"),
        "bmde": lambda: [_leaf_int(data, "bass-mbdrc-enable")],
        "dfsa": lambda: [_leaf_int(data, "virtualizer-front-speaker-angle")],
        "dhsa": lambda: [_leaf_int(data, "virtualizer-height-speaker-angle")],
        "dsa": lambda: [_leaf_int(data, "virtualizer-surround-speaker-angle")],
        "drsa": lambda: [_leaf_int(data, "virtualizer-rear-surround-speaker-angle")],
        "drha": lambda: [_leaf_int(data, "virtualizer-rear-height-speaker-angle")],
    }
    return {code: fn() for code, fn in encoders.items()}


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


def patch_rows(rows: list[tuple[int, list[int]]],
               fields: dict[str, list[int]]) -> list[tuple[int, list[int]]]:
    want = {param_id(code): (code, values)
            for code, values in fields.items()}
    seen = set()
    out: list[tuple[int, list[int]]] = []
    for pid, values in rows:
        if pid in want:
            code, new_values = want[pid]
            if len(new_values) != len(values):
                raise SystemExit(
                    f"params {code} length mismatch: xml={len(new_values)} "
                    f"base={len(values)}")
            values = new_values
            seen.add(pid)
        out.append((pid, values))
    missing = sorted(set(want) - seen)
    if missing:
        raise SystemExit("base params missing fields: " +
                         ", ".join(sorted(want[p][0] for p in missing)))
    return out


def patch_params(rows: list[tuple[int, list[int]]],
                 profile: dict[str, object],
                 tuning: dict[str, list[int]]) -> list[tuple[int, list[int]]]:
    fields: dict[str, list[int]] = {}
    for code, (field, kind) in PROFILE_PARAMS.items():
        if field not in profile:
            raise SystemExit(f"XML profile missing field {field} for {code}")
        value = profile[field]
        if kind == "bool":
            fields[code] = [int(value)]
        elif kind == "int":
            fields[code] = [int(value)]
        elif kind == "list":
            fields[code] = [int(x) for x in value]
        else:
            raise SystemExit(f"bad profile field type {kind}")
    fields.update(tuning)
    return patch_rows(rows, fields)


def override_values(rows: list[tuple[int, list[int]]],
                    values: dict[str, int]) -> list[tuple[int, list[int]]]:
    want = {param_id(code): (code, val) for code, val in values.items()}
    seen = set()
    out: list[tuple[int, list[int]]] = []
    for pid, row in rows:
        if pid in want:
            code, val = want[pid]
            if len(row) != 1:
                raise SystemExit(f"override {code} expects a single value")
            row = [int(val)]
            seen.add(pid)
        out.append((pid, row))
    missing = sorted(set(want) - seen)
    if missing:
        raise SystemExit("override missing fields: " + ", ".join(missing))
    return out


def relax_arbs(rows: list[tuple[int, list[int]]],
               relax_q4: int) -> list[tuple[int, list[int]]]:
    """Raise regulator isolated-band thresholds (less attenuation)."""
    pid = param_id("arbs")
    out = []
    for row_pid, values in rows:
        if row_pid != pid:
            out.append((row_pid, values))
            continue
        if not values:
            raise SystemExit("empty arbs")
        n = values[0]
        if len(values) != 1 + 4 * n:
            raise SystemExit("unexpected arbs layout")
        freqs = values[1:1 + n]
        low = values[1 + n:1 + 2 * n]
        high = values[1 + 2 * n:1 + 3 * n]
        isolated = values[1 + 3 * n:1 + 4 * n]
        low = [min(0, v + relax_q4) if iso else v
               for v, iso in zip(low, isolated)]
        high = [min(0, v + relax_q4) if iso else v
                for v, iso in zip(high, isolated)]
        out.append((row_pid, [n] + freqs + low + high + isolated))
    return out


def make_loud(rows: list[tuple[int, list[int]]]) -> list[tuple[int, list[int]]]:
    rows = override_values(rows, {
        "vmb": LOUD_VMB,
        "dvlo": LOUD_DVLO,
        "dvla": LOUD_DVLA,
    })
    rows = relax_arbs(rows, LOUD_ARBS_RELAX_Q4)
    return rows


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
    if [p for p, _ in base_l] != [p for p, _ in base_p]:
        raise SystemExit("base landscape/portrait parameter sets differ")

    # Sanity: profile ids present and Music profile matches skeleton values.
    music = xml_profile_fields(root, "Music")
    base_map = dict(base_l)
    for code, (field, kind) in PROFILE_PARAMS.items():
        pid = param_id(code)
        row = base_map.get(pid)
        if row is None:
            raise SystemExit(f"base missing profile param {code}")
        expected = ([int(x) for x in music[field]]
                    if kind == "list" else [int(music[field])])
        if row != expected:
            raise SystemExit(
                f"base {code}={row} != XML Music {field}={expected}")

    args.out_dir.mkdir(parents=True, exist_ok=True)
    outputs: dict[tuple[str, str], list[tuple[int, list[int]]]] = {}
    for short, xml_name in PROFILES:
        profile = xml_profile_fields(root, xml_name)
        for orient in ("landscape", "portrait"):
            tuning_name = PROFILE_TUNING_NAMES.get((short, orient),
                                                  TUNING_NAMES[orient])
            tuning = xml_tuning_fields(root, tuning_name)
            base = base_l if orient == "landscape" else base_p
            rows = patch_params(base, profile, tuning)
            outputs[(short, orient)] = rows
            write_params(args.out_dir / f"{short}-{orient}.params", rows)
            print(f"{short}-{orient}: profile {xml_name} + tuning {tuning_name}")

    # Loud: based on real speaker_game / speaker_portrait tunings with raised
    # loudness targets.  Use game profile fields for landscape and music
    # profile fields for portrait (the stock game/portrait pairings).
    landscape_loud_input = outputs[("game", "landscape")]
    portrait_loud_input = outputs[("music", "portrait")]
    loud_landscape = make_loud(landscape_loud_input)
    loud_portrait = make_loud(portrait_loud_input)
    outputs[("loud", "landscape")] = loud_landscape
    outputs[("loud", "portrait")] = loud_portrait
    write_params(args.out_dir / "loud-landscape.params", loud_landscape)
    write_params(args.out_dir / "loud-portrait.params", loud_portrait)
    print("loud-landscape: game profile + speaker_game tuning + loud overrides")
    print("loud-portrait: music profile + speaker_portrait tuning + loud overrides")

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

# y900-audio-firmware

Verified selected topology firmware bc25 for the Y900 / TB522FU speaker path:

`/usr/lib/firmware/qcom/sm8750/TB522FU-skt-tplg.bin`
(also visible at `/lib/firmware/qcom/sm8750/TB522FU-skt-tplg.bin`)

## Selected asset (board verified)

- Variant: factory PCM_LL speaker SKTune bc25341d (ACDB subgraphs 0xb00001bb/0xb00001c1, DevicePP_Rx ac000037/35)
- File: `TB522FU-skt-tplg.bin`
- Size: 28280 bytes
- SHA-256: `8efa4d5add7b8e9f616320d116f0c7ffa68f3ed1ec786946736674d449541e08`
- Installed package version: `y900-audio-firmware 1.0.0-10` (pkgrel 10), published in [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230)
- Pinned public source: <https://raw.githubusercontent.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/912e3318e0462e2535c35f5d27df9aaadbe6f316/audio/firmware/TB522FU-skt-tplg.bin>
  (merged into `main` from commit `912e3318e0462e2535c35f5d27df9aaadbe6f316`)

## Provenance / build

Built on the host with the updated `linux` `y900/audio/topology/build-topology.py`
(`--iir --skt-variant bc25`) from the vendor ACDB
`QRD_sun_sku2_acdb_cal.acdb`. The 11,052-byte `0x10013d26` payload was extracted
from ACDB subgraph(s) factory PCM_LL speaker SKTune bc25341d (ACDB subgraphs 0xb00001bb/0xb00001c1, DevicePP_Rx ac000037/35), rebound to APM instance `0x6103`, and wrapped in
the same full companion chain as the deployed 642c package: SKTune `0x10013d02`
-> vol_ctrl `0x4057` -> MFC `0x6101` -> SAL `0x4012` -> logger `0x4617` ->
SP_RX `0x49fb` -> SPLITTER `0x418e` (max_op=8) -> logger `0x4007` -> TDM_RX
`0x49f6`, with IIR MBDRC `0x4017`/`MFC 0x6105` present but bypassed by default
(`iir_mbdrc_enable=0`). Binary is 28,280 bytes; outside the 11,052-byte SKT payload
it is byte-identical to the board-verified 1.0.0-8 (642c) topology.

## Status

Host static validation passed (markers, module IDs/instances, SKT parameter
structure and 8-byte padding, diff isolation to the SKT payload). Board A/B
verification on Y900 passed 2026-12-29 (same-position pink-noise mic RMS with
pink16, old DAP profile, waiver off): `642c` 1.0.0-8 median `-39.323 dBFS`;
`5c7d` 1.0.0-9 median `-37.757 dBFS` (+1.57 dB); `bc25` 1.0.0-10 median
`-31.585 dBFS` (+7.74 dB vs 642c). All arms had clipped=0, six
`monitor_state` `faulted=0 / monitor_failed=0 / errors=0`, `aw_feedback`
`te=23-25`, `limited=36` (`5c7d` 34). `bc25` kept installed. Rollback target:
`y900-audio-firmware 1.0.0-8`.

## Installation

```bash
sudo python3 safe_pacman_install.py y900-local/y900-audio-firmware
```

The first install may need the release helper to overwrite the unowned
`/lib/firmware/qcom/sm8750/TB522FU-skt-tplg.bin` path; never overwrite owned
system files. The rendered firmware binary is not stored in this recipe; makepkg
downloads the pinned raw URL and verifies `sha256sums`.

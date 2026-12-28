# y900-audio-firmware

Installs the TB522FU stock low-latency speaker topology firmware used by the
`y900/audio-chains` kernel:

`/usr/lib/firmware/qcom/sm8750/TB522FU-skt-tplg.bin`
(also visible at `/lib/firmware/qcom/sm8750/TB522FU-skt-tplg.bin`)

## Asset

- File: `TB522FU-skt-tplg.bin`
- Size: 28,280 bytes
- SHA-256: `18a77d5851dc16e75f570367f84c56d74f0a83e21a77665fce033fd80c88402b`
- Public source: <https://github.com/KIDult2226/y900-porting/tree/main/audio/firmware>
  (the PKGBUILD pins an immutable raw commit; release
  `y900-device-support-20261226` now ships this 28,280 B 642c topology as
  `y900-audio-firmware-1.0.0-8` and in `y900-audio-firmware.tar.zst`.
  Y900/TB522FU-only, no per-unit serial/calibration).
- Built from `TB522FU-full.m4 --iir` with the deep-buffer SKTune/awinic
  payload `642c01f2...` extracted from ACDB subgraph `0xb0000008`, plus the full
  companion chain `SAL 0x4012` -> `SP_RX` -> `SPLITTER 0x418e` and
  `vol_ctrl 0x4057` (IIR MBDRC present but disabled by `iir_mbdrc_enable=0`).
  `aw88461_acf.bin`, `sp-bank.bin`, `sp-re.bin` are published alongside it.

## Why this package

The merged `loom10` kernel and `y900-dolby-dap` service expect the SKT
topology with `vol_ctrl`/`SP_RX`. A board whose unowned
`/lib/firmware/qcom/sm8750/TB522FU-skt-tplg.bin` is the older 22,344-byte
baseline (`73042073…`) fails every PCM open with `No graph found with id 40`
(`APM_CMD_GRAPH_OPEN` error 18) and WirePlumber exposes no Speaker sink.

## Installation

The old topology was previously an unowned file, so the first install must
overwrite that exact path with the release helper (or `--overwrite` for this
path only):

```bash
sudo python3 safe_pacman_install.py y900-local/y900-audio-firmware
```

After installation, reload the audio stack or reboot once in the next batch
window; the currently running kernel has firmware cached per module load.
Rollback: reinstall the prior firmware / kernel batch. Do not hand-edit
ownership of other `/usr/lib/firmware` files.

The rendered firmware binary is intentionally **not** stored in this recipe;
makepkg downloads it from the pinned y900-porting raw URL and verifies the
sha256sums above.

## Hardware verification (2026-12-28)

Built on GitHub-hosted `build-local.yml`, installed on Y900 with `pacman -U`
(prerelease `y900-local-2026-12-28-audio642c-rc6`, pkgrel 8) over the matching
Mojito A/B baseline `1.0.0-7` (same full topology with SKTune `f47e5b66…`). Both
arms ran `GRAPH_OPEN` + media-format `SET_CFG` cleanly (`MBDRC`/`SKTune`/`OOB`
`rc=0`, zero ASoC/DSP errors) and exposed the HiFi speaker sink. Same-position
mic capture of the same pink-noise stimulus at 100% volume: Mojito median
`-38.176 dBFS` (3 runs `-38.159/-38.176/-38.203`), 642c median `-33.809 dBFS`
(`-33.796/-33.815/-33.809`), delta `+4.37 dB`; six ACF monitor channels
`faulted=0 errors=0`, VMAX offset forwarded to SP_RX.

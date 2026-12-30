# y900-ipe-3a

> 公开源码与配方位于本目录（`KIDult2226/Y900-13-TB522FU-Linux-Mainline` `packages/y900-ipe-3a/`），已同步至 `0.3.8-1`。当前已发布的公开 release [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) 中预编译包仍为 `y900-ipe-3a-0.3.7-6-aarch64.pkg.tar.zst`，待下次公开 release 资产刷新时替换为 `0.3.8-1`。
> 适用设备：**Lenovo Y900 13（TB522FU / SM8750）**，不含逐机序列号、校准或用户数据。
>
> 板端验证：`0.3.8-1` 已在 Y900 通过（CP661：动态预览 `VBLANK`、拍照长曝光降增益、高 ISO IQ、`P2_TUNING=1`/`EEPROM=1` 默认开启、opt-in `DYN_ANR142=0`；三摄实拍 `σ_mean(Y)` 降 28%–41%，`ov02b10-otp4` 首次实机加载通过，零 fault）。
> 默认配置：`DYN_IQ=1`、`LINEAR_GAMMA152=0`、`BAYER_WB=1`、`DYN_VBLANK=1`、`P2_TUNING=1`、`EEPROM=1`；`DYN_ANR142=0`、`STOCK_3A=0`、`TF241=0` 默认关闭。

Qualcomm IPE still-capture frontend for Y900 / TB522FU. Loads the downstream
camera/ICP modules plus the runtime pcoff overlay on demand, routes a sensor
through VFE PIX, runs `ife980-fd-3a` 3A calibration, then runs tuned HWL IPE
with `qcom-jenc` DMABUF output to a JPEG.

0.3.3+ defaults the broker to the IPE preview backend on install/upgrade
(`20-ipe.conf`, Mode1 `Y900_IPE_DYN_IQ=1`, TF241 off). `disable-preview`
removes the drop-in and restores `ife980-fd-hw` / IFE980 FD; the explicit
opt-out is remembered in `/var/lib/y900-ipe/preview-disabled` across upgrades.
Requires root, exclusive camera access and no concurrent Dux/WeMeet/DroidLoom
camera stream. Unloads modules and restores `firmware_class.path`/udev on exit.

## Commands

```sh
sudo y900-ipe still ov13b10 /tmp/ov13.jpg      # rear main 4204x3120 VFE -> 4224x3120 JPEG
sudo y900-ipe still sc820acs /tmp/front.jpg    # front 3260x2448 VFE -> 3264x2448 JPEG
sudo y900-ipe still ov02b10 /tmp/macro.jpg     # rear sub 1596x1200 VFE -> 1600x1200 JPEG (180° physical)
sudo y900-ipe status
sudo y900-ipe load && sudo y900-ipe unload
sudo y900-ipe enable-preview                   # Mode1 default: 20-ipe.conf (Gamma152=0, Bayer WB=1, y_target=2200)
sudo y900-ipe enable-preview --no-dyn-iq       # Mode0 baseline (frozen HWL)
sudo y900-ipe enable-preview --linear-gamma    # Opt-in A/B: 1:1 Gamma152 (raw linear, y_target=3075)
sudo y900-ipe enable-preview --no-bayer-wb     # A/B: WB folded into CC131 instead of WB141
sudo y900-ipe disable-preview                  # back to default y900-fd-3a 10-fd.conf (remembers opt-out)
```

`enable-preview` writes
`/etc/systemd/system/y900-camera-broker.service.d/20-ipe.conf` with
`Y900_BROKER_HW_CMD=/usr/lib/y900-ipe/bin/ife980-ipe-hw`,
`Y900_IPE_DYN_IQ=1`, `Y900_IPE_LINEAR_GAMMA152=0`, `Y900_IPE_BAYER_WB=1`
(0.3.6-2+) and `Y900_IPE_TF241=0` by default, runs
`systemctl daemon-reload` and restarts `y900-camera-broker`. `disable-preview`
removes that drop-in, restarts the broker to the unmodified `y900-fd-3a`
`10-fd.conf` default, and writes `/var/lib/y900-ipe/preview-disabled` so a
package upgrade does not re-enable IPE against an explicit opt-out. The
package's `.INSTALL` hook enables the IPE preview backend after fresh install
and upgrades unless that marker exists.

Options: `--frames N` (default 1), `--cal-frames N` (default 60), `--no-calib`.

`ov02b10` is physically upside down; 0.1.1+ losslessly rotates its JPEG 180°
with the bundled libjpeg-turbo helper (`ipe-rotate-jpeg`, tjTransform).
0.1.0 did not rotate. `sc820acs` calibration path uses the same 1632x1224 3A
route as `y900-fd-3a` and was board-verified in CP538.

## Assets

- `modules/camera_qcs9100.ko`, `modules/cam_ovl.ko` — trace33 bundle, built for
  `7.4.0-rc7-tb522fu-loom10`; `y900-ipe` checks `vermagic` against `uname -r`
  and refuses mismatches. Kernel-release integration of the downstream camera
  driver is still required for a future kernel bump.
- `fw/CAMERA_ICP.*` — stock vendor ICP firmware segments (private package).
- `hwl/hwl_ov13_4224_jenc`, `hwl/hwl_sc820_3264_jenc`,
  `hwl/hwl_ov02_1600_jenc` — offline-generated tuned HWL packages (uv split
  into B_OUTUV for qcom-jenc), kept flat for `y900-ipe still` compatibility.
- `hwl/preview-hwl/hwl_ov13_1408`, `hwl/preview-hwl/hwl_sc820_1664`,
  `hwl/preview-hwl/hwl_ov02_832` — preview tuned HWL packages consumed by the
  persistent `ife980-ipe-hw` provider. The package width is the VFE 64-byte
  aligned stride/bpl (1408/1664/832); the provider keeps the active display
  width separate (1400/1632/800) and crops the padding during GPU render.
- `bin/ife980-ipe-hw` — persistent broker provider built from source during
  packaging; `bin/ipe-rotate-jpeg` — libjpeg-turbo rotation helper.
- `bin/camtest_vfe-*-jenc` — host cross-compiled aarch64 capture binaries
  (source `camtest_hwl.c` included for reference).
- `y900-stock-3a-bionic-0.3.7.4.tar.zst` — clean-room Stock 3A worker/shims for
  optional `Y900_IPE_STOCK_3A=1`; original vendor libraries/tuning bins are not
  bundled and must be extracted locally with `extract-y900-stock-3a.sh`.
- `cam-ipe-pcoff.dtbo` — reference overlay (the runtime overlay is embedded in
  `cam_ovl.ko`).

Evidence: `CP536` (trace33 ov02), `CP535` (trace32 ov13 3A calibrated),
`CP534` (trace30 sc820 IPE→qcom-jenc), `CP533` (trace29 DMABUF jenc).
All three sensors have trace-level PASS results; the production wrapper itself
still needs one board verification window (`y900-ipe still` for each sensor)
and preview-direct IPE integration is pending.

## 0.1.3

- Unload order fixed: `camera_qcs9100` is removed before `cam_ovl`, so the
  dynamic DT overlay is removed only after the camera platform driver has
  unregistered.  The previous order (overlay first) produced OF memory-leak
  warnings and could make a back-to-back `y900-ipe still` invocation fail with
  `insmod camera_qcs9100: No such device`.
- `insmod camera_qcs9100` gets one clean overlay re-apply retry if the live
  overlay node is briefly not visible after the previous teardown.

## 0.1.4

- After loading `camera_qcs9100`, wait (up to 5 s) for both
  `/sys/class/video4linux/*/name` entries `cam-req-mgr` and `cam-icp0` before
  route/3A/camtest.  Platform child probes can finish after the module init
  returns; without this wait a fast back-to-back `y900-ipe still` could fail
  with `IPE_HWL: open device failed ... errno=2`.

## 0.1.5 (Route D Phase 1 static-DT compatibility)

- `resolve_assets()` selects the system `camera_qcs9100.ko` when a static
  `/proc/device-tree/soc@0/qcom,camera` node exists, without requiring
  `cam_ovl.ko`; firmware is detected in the standard
  `/lib/firmware/qcom/sm8750/lenovo/tb522fu` (or `/usr/lib/firmware/...`)
  layout and the global `firmware_class.path` is left untouched there.
- `load_modules`/`unload_modules` in static mode load and unload only
  `camera_qcs9100` (never `cam_ovl`); dynamic-overlay mode keeps the previous
  behavior as a fallback.

## 0.2.0 (Route D Phase 2 persistent preview provider)

- Builds `bin/ife980-ipe-hw` from vendored source (`ife980-ipe-hw.c`,
  `ipe_provider.c`, `ipe_pkg.c`, `fd_gpu.c`, `ipe_3a.c` + downstream UAPI
  headers under `uapi/media/`) and installs the preview-resolution tuned HWL
  packages under `hwl/preview-hwl/`. Still HWL packages remain flat under
  `hwl/`; the provider falls back to flat `hwl/` when `still-hwl/` is absent.
- Adds explicit opt-in broker switching:
  `y900-ipe enable-preview` writes
  `/etc/systemd/system/y900-camera-broker.service.d/20-ipe.conf` and restarts
  `y900-camera-broker`; `disable-preview` removes it and restarts the broker
  back to `y900-fd-3a` `10-fd.conf`. `status` reports the active backend and
  drop-in state.
- Requires `y900-fd-3a>=0.1.10` for dynamic qcom-camss media discovery in
  `fd_route.sh`; runtime GPU preview loads EGL/GLESv2/GBM dynamically
  (`libglvnd`/`mesa`). Static DT boot (`y900-loom10-20261226-ipe-phase1f`+)
  needs no overlay module.

## 0.2.1 (preview HWL 首帧 SMMU fault 修复)

- Preview HWL packages under `hwl/preview-hwl/` are regenerated from real
  CamX host-harness scenes at the actual preview resolutions (`1408x1040`
  qtech_ov13b10, `1632x1224` ofilm_sc820acs, `800x600` qtech_ov02b10), not by
  relabeling full-resolution still scenes. `strp.bin` and `streams.bin` now
  come from the matching scene; `patches.txt` (224 patches each) maps both
  input UV references (`fw in 192/66376 W*H`) and output UV to the separate
  `B_OUTUV` DMABUF (`fw outuv 480 0`).
- `pack_hwl_generic.py` now emits `fw outuv 480 0` for the output UV half and
  accepts `--cdm-size` (default 1 MiB).
- CDM pool sizes are now populated from the striping/harness `cdmBufferSize`
  instead of hardcoded `0x100000` when needed: preview packages use
  602,624 / 650,624 / 524,288 bytes; still packages use 1,203,584 /
  1,059,584 / 602,624 bytes (`fw+0x14` and `plan.json cdm_size` match).
- `ife980-ipe-hw.c`: timed-out/failed frame sync objects are no longer
  destroyed while firmware may still reference them. `run_frame` keeps
  per-frame fences pending; `ipe_dev_release` first calls `CAM_RELEASE_DEV`,
  then destroys pending/persistent syncs and only then frees packet buffers.
  `real_close` stops VFE, calls `fd_route.sh down`, releases IPE devices and
  only afterwards frees output DMABUFs. A process-preview failure closes the
  stream instead of resubmitting the broken device.
- Asset archive modes normalized (all directories 0755, bin executables 0755,
  other files 0644).

## 0.2.2 (preview second-frame SMMU fault and package ownership fixes)

- `ife980-ipe-hw.c`: `CAMERA_ICP.elf` relocates command buffers in place
  (`B_STRP`/`B_FW`) and writes `B_CDM` on the first frame. The persistent
  provider reuses these buffers across frames; without restoring them, the
  second frame repeats relocation on already-relocated copies and triggers
  SMMU `iova=0x01e40467` / `CAMNOC SLAVE IRQ` / ICP watchdog. `run_frame` now
  restores `B_FW`, `B_IQ`, `B_STRP`, `B_CDMARR`, `B_STREAMS` and `B_CLK` from
  the package blobs and zeroes `B_CDM` before each frame, flushes those plus
  `B_PKT` before `CAM_CONFIG_DEV`, flushes `B_FW`/`B_CDMARR`/`B_STREAMS`/
  `B_CLK` after it, and keeps `B_DMI` as a read-only LUT cleaned once at
  acquire.
- `fd_gpu.c`: the format preview shader now uses
  `vy = floor(floor(uvp.y) * 0.5)`, matching the half-height interleaved UV
  plane (previously sampled the wrong UV row).
- `PKGBUILD`: the `y900-ipe-assets.tar.zst` extraction uses
  `--no-same-owner`, so archived files cannot inherit the build user's
  (`alarm`) ownership; avoids `pacman -Qkk` UID/GID mismatches when upgrading
  an existing install.

## 0.2.3 (preview VFE stride / active-width separation)

- Preview HWL packages regenerated from real CamX harness scenes at the
  actual VFE 64-byte aligned stride: `hwl_sc820_1664` (`1664x1224`, active
  `1632x1224`), `hwl_ov02_832` (`832x600`, active `800x600`), and
  `hwl_ov13_1408` (`1408x1040`, active `1400x1040`). Each HWL `plan.width`
  equals VFE `bytesperline`; `plane_off == W*H`; `fw in 192/66376` patches use
  `W*H`; `fw outuv 480 0` remains split to `B_OUTUV`; fake-IOVA scan is clean.
  CDM sizes: `650,624` (sc820), `530,560` (ov02), `602,624` (ov13).
- `ipe_provider.c` / `ife980-ipe-hw.c`: `start_preview()` now receives the
  active width/height separately from the HWL/VFE stride (`pitch`); the
  backend reads back VFE `S_FMT` width/height/bpl and refuses a mismatch
  (`bpl != pkg->width`) with an explicit diagnostic. GPU EGL slots retain
  `src_w/src_h` (stride buffer) and `active_w/active_h` separately and crop
  the padding before mirroring/scaling.
- `fd_gpu.c`: `fd_gpu_egl_slot` stores active dimensions explicitly and
  renders the active rectangle from the stride-sized dmabuf.

## 0.2.4 (persistent-provider still VFE timeout fix)

- `ife980-ipe-hw.c:capture_vfe_one()`: still VFE capture now queues `N_VFE_SLOTS`
  (4) MMAP buffers instead of one, matching the validated `camtest` path, and
  always tears down with `VIDIOC_STREAMOFF` + `VIDIOC_REQBUFS(count=0)` on both
  success and failure paths.
- Before full-res still capture, explicitly re-run `fd_route.sh up` for the
  sensor and then `fmt` to the full-res VFE geometry, with a 50 ms settle; this
  covers a preview stop that left the media route down or the VFE PIX source
  pad at preview dimensions.
- VFE poll timeout now logs the camera, video node, requested/actual geometry,
  `bytesperline`, `sizeimage`, requested/queued buffer count, `G_FMT` result,
  poll result and `revents`; successful `DQBUF` logs the selected index.
- `real_capture_still()` always restores preview after a still attempt (success
  or failure): it re-applies `fd_route.sh up`, restores preview format, and
  restarts the VFE ring; failures are logged with the original error and leave
  `active_preview=0` only if preview restore itself fails.
- No change to preview HWL packages, still HWL packages, `y900-fd-3a 0.1.10`, or
  `10-fd.conf`.


## 0.2.5 (still active-width crop / padded padding removal)

- `ipe_still_crop.{c,h}`: pure row-copy crop of the IPE still output from the
  HWL padded width (4224/3264/1600) to the VFE active width
  (4204/3260/1596), producing tightly packed NV12 Y/UV buffers with the
  requested stride.
- `ife980-ipe-hw.c`: `real_capture_still()` honors the qcom-jenc 16-pixel
  width/height step: it crops the IPE output to the 16-aligned width
  (4208/3264/1600), feeds tightly packed NV12 DMABUFs to `qcom-jenc`, then
  losslessly removes the remaining right-edge padding columns with
  libjpeg-turbo `tjTransform(TJXOPT_CROP)` to the exact VFE active width
  (4204/3260/1596). `ov02b10` still applies the 180-degree JPEG rotation
  after crop. The padded HWL width is never written into the final JPEG
  dimensions and the right-edge padding (green columns) is removed.
- `ipe_still_crop.c` is part of the host `ipe_mock_test` crop-dimension checks
  and the aarch64 package build; `y900-fd-3a 0.1.10` and `10-fd.conf` are
  unchanged.

## 0.3.0 (Phase 3: Dynamic IQ, `sc820acs` green-cast fix, `TF241` TNR loopback, dynamic striping hook)

- **Dynamic IQ patcher (`iq_patch.c`/`.h`) & `sc820acs` green-cast elimination**:
  - Fixes the `±0.02` G-row CCM drift in `y900_fd_calib.h` for `sc820acs` at
    `4800K`/`5300K` and `6200K` against stock `com.qti.tuned.ofilm_sc820acs_front.bin`
    (`0xc2e85` / `0xc2f89`).
  - Eliminates the root cause of the `sc820acs` green cast and shadow lift:
    previously IFE980 (`ipe_3a.c`) applied `CC131` (WB×CCM) + `GLUT160`
    (gamma/lift/contrast) and IPE680's frozen HWL applied stock `CC141` +
    `Gamma152` a second time (`CC141 × CC131` and `Gamma152 × GLUT160`).
    `fd_gpu.c`'s preview format shader performs pure BT.601 NV12→BGRA with no
    extra CCM or gamma.
  - When live 3A calibration is active (`Y900_IPE_DYN_IQ=1`, default),
    `ife980-ipe-hw` restores `B_STREAMS` and `B_DMI` from pristine package blobs
    before each frame, neutralizes IPE680 `CC141` to identity and `Gamma152` to
    a 255/255 continuous linear 1:1 LUT, drives `CE121`/`HNR111`/`ASF352`/`LTM203`
    dynamically from live 3A telemetry (`gain_x`, `y_mean`, `lift`, sensor ID),
    preserves the `AnrFull 0x4900=1` single-pass guard and all 154/164 protected
    `OP1` DMI IOVA relocation slots, verifies CDM framing on first frame (or
    every frame with `Y900_IPE_VERIFY_IQ=1`), and cleans `B_DMI` cache prior to
    `CAM_CONFIG_DEV`.
  - Broker full-res still capture (`capture_vfe_one`) and post-still preview
    restart now re-apply IFE980 3A/IQ controls after `VIDIOC_STREAMON` so
    `CC131`/`GLUT160`/`LSC502` stay latched across VFE geometry switches.
  - `y900-ipe still` also invokes `ife980-ipe-hw --patch-hwl` on its temporary
    staged HWL copy when 3A calibration is enabled (`--no-dyn-iq` or
    `Y900_IPE_DYN_IQ=0` disables dynamic patching for clean A/B comparison).
- **`TF241` temporal noise reduction (`tf241.c`/`.h`)**:
  - Implements 2-buffer ping-pong loopback across `fw+0x3c..0x48`
    (`TfFull..TfDc64`), `fw+0xbc` stride-36 slots (`IN_REF=slot[4..7]`
    `0x14c..0x1b8`, `OUT_REF=slot[10..13]` `0x224..0x290`), DWARF-verified
    `B_IQ` `tfParameters` (`+0x5c0`, stride `0x1c4`, Frame 0 / reset
    `invalidMctfpImage=1` + `TF_BLEND_MODE_CUR_IMG_PASSTHRU`), and `B_CDMARR`
    `ptype` (`0x43`/`0x25` active vs `0xff` skip). All reference buffer sizes
    are derived dynamically from `pkg->width`/`pkg->height`/`pkg->int_sizes[]`
    and freed cleanly in `ipe_dev_release` after `CAM_RELEASE_DEV`.
  - Gated via `Y900_IPE_TF241` (default `0` off; `1` auto-enables on dual-input
    HWLs and safely auto-disables with a log line on single-input HWLs whose
    `cfg.bin` lacks `images[4/10]`; `2`/`force` enables experimental force-probe
    mode for board bringup). Also selectable via `y900-ipe enable-preview --tf241`.
- **Dynamic striping readiness (`ipe_striping.c`/`.h`)**:
  - Qualcomm's `libipebpsstriping.so` is an Android 35 Bionic ELF (`BIND_NOW`,
    32 Bionic-versioned symbols `@LIBC`/`@LIBC_OMR1`/`@LIBLOG`) and cannot be
    `dlopen()`'d from Arch Linux ARM64 glibc.
  - `0.3.0` keeps pure glibc linkage and static pre-generated HWL `strp.bin` by
    default (preserving reproducible `PKGBUILD` builds on `ubuntu-24.04-arm`),
    while exposing a serialized out-of-process hook (`Y900_IPE_STRIPING_HELPER`)
    with verified Titan 980 parameters (`titan=0x90800`, `hw=1`, 30×26 ICA min
    pyramid stop, header validation, and automatic fallback to static `strp.bin`).
- **0.2.5 still active-width crop retained**: still output is cropped to the 16-aligned qcom-jenc width and then losslessly cropped with libjpeg-turbo to VFE active width (4204/3260/1596), removing right-edge padding/green columns while keeping ov02b10 180-degree rotation.
- **0.2.3 alignment compatibility**:
  - All dynamic IQ, TF241, and striping code derives dimensions and strides
    exclusively from `pkg->width`/`pkg->height`/`pkg->plane_off`/`pkg->int_sizes[]`
    (zero hardcoded `1632` or `800` widths), working seamlessly with 64-byte
    aligned preview HWL packages (`hwl_ov13_1408`, `hwl_sc820_1664`, `hwl_ov02_832`).


## 0.3.1 (dynamic IQ brightness/bitfield hotfix; Mode0 default)

- Disabled the unsafe LTM203 sel6/7 scaling in `iq_patch.c`: the vendor
  `dmi.bin` bytes are packed bitfields (e.g. `[40, 0, 40, 0, 0x4028, 1]`), not
  scalar `uint16_t` curves.  Blind multiplication produced sharp banding and
  shadow black-crush.  Original LTM203 bytes are now preserved.
- `ipe_iq_compute_params()` now performs **chroma-only** dynamic IQ when
  `Y900_IPE_DYN_IQ=1`: CC141 identity (sc820acs green-cast fix) plus
  gain-adaptive CE121/HNR111/ASF352; Gamma152 and LTM203 remain untouched so
  Mode1 brightness tracks Mode0.
- Added a first-frame brightness guard in `ife980-ipe-hw.c`: when DYN_IQ is
  opt-in, one Mode0 reference frame is compared with the DYN_IQ frame; if mean
  luma drops >20%, dynamic IQ is disabled for that stream (Mode0 fallback) and
  logged as `dyn_iq brightness guard`.
- **Default is Mode0** (`Y900_IPE_DYN_IQ=0`, `Y900_IPE_TF241=0`); `--dyn-iq` /
  `Y900_IPE_DYN_IQ=1` opts in.  TF241 remains default off and auto-disables on
  current single-input HWLs; dual-input HWL generation is pending.
- Preserves 0.2.3 preview HWL, 0.2.4 nbuf=4/route/recovery, and 0.2.5
  active-width still crop.


## 0.3.2 (`enable-preview` default Mode0 drop-in fix)

- Fixed `y900-ipe enable-preview` with no flags: the drop-in writer's trailing
  `[ -n "$tf241" ] && printf ...` returned status 1 when TF241 was unset, so
  the script aborted with `cannot write broker drop-in`.  Both optional env
  lines now use `if [ -n ... ]; then printf ...; fi`, so the default command
  writes only `Y900_BROKER_HW_CMD` and the provider runs Mode0
  (`Y900_IPE_DYN_IQ` default 0, `Y900_IPE_TF241` default 0).

## 0.3.3 (default IPE preview backend + Mode1 default)

- `y900-ipe enable-preview` now defaults to the verified Mode1 chroma-only
  dynamic IQ (`Y900_IPE_DYN_IQ=1`) with `Y900_IPE_TF241=0`; `--no-dyn-iq`
  selects the frozen Mode0 baseline. `y900-ipe still` also defaults to
  `Y900_IPE_DYN_IQ=1` unless `--no-dyn-iq` is passed.
- Added `y900-ipe-3a.install`: fresh install/upgrade enables the IPE preview
  backend (`20-ipe.conf` + broker restart) only when the static camera DT
  (`/soc@0/qcom,camera`) exists and `y900-ipe load` succeeds; otherwise it
  keeps the `y900-fd-3a` IFE980-FD backend and prints a warning. On any
  `enable-preview` failure the drop-in is removed, systemd is reloaded and the
  broker is restarted into FD; the failure path never leaves an IPE drop-in.
  `disable-preview` restores FD and writes `/var/lib/y900-ipe/preview-disabled`
  so upgrades respect the explicit opt-out; `pre_remove` restores FD and clears
  the marker.
- The drop-in remains unowned by pacman so `disable-preview` does not cause
  `pacman -Qkk` altered-file reports.
- Still/preview HWL, 0.3.1 LTM203 fix, 0.3.2 drop-in writer fix, and
  `y900-fd-3a 0.1.10` fallback are unchanged.

## 0.3.7-6 (`ov13b10` 4-byte aligned preview width `1400x1040` + `vfe_ring_start` route order)

- Aligns `ov13b10` preview active width from `1402x1040` to **`1400x1040`**
  (`1400 % 8 == 0`, `ceil(1400/64)*64 == 1408 == hwl_ov13_1408` stride) so
  downstream NV21 consumers requiring 4-byte row alignment (notably stock
  Meishe `libNvEffectSdkCore.so`, which otherwise shears Y by `+2 px/row` and
  UV by `+1 px/row` on `1402x1040`) render cleanly with zero diagonal shear.
- Fixes `ife980-ipe-hw.c:vfe_ring_start()` ordering so `fd_route.sh up` runs
  before `fd_route.sh fmt <w> <h>`, preventing `fd_route.sh up ov13b10` from
  overwriting `msm_vfe0_pix:1` back to `1402x1040`.
- Updates `ipe_3a.c` and `y900-ipe` `ov13b10` defaults from `1402` to `1400`.

## 0.3.6-2 (board #147 A/B: revert `LINEAR_GAMMA152` default to 0, keep `BAYER_WB=1`)

- **`Y900_IPE_LINEAR_GAMMA152` default reverted from `1` to `0`**: board #147
  showed the frozen IPE680 HWL already de-gammas VFE sRGB and re-encodes sRGB in
  `Gamma152`, so `linear_gamma152=1` outputs raw linear light (`(ref/255)^2.2`).
  On `sc820acs` `ref=128.49` became `dyn=55.82` (43.4%, matching
  `(128.49/255)^2.2 * 255 = 56.35`); JPEG `meanY` dropped `136.83 -> 77.09` even
  with `y_target=3075.0`, while `ov13b10` (30.1%) and `ov02b10` (30.0%) tripped
  the `<35%` guard and fell back to Mode0. Default is now `0` (HWL `Gamma152`
  untouched, `y_target=2200.0`). Opt-in `Y900_IPE_LINEAR_GAMMA152=1` or
  `--linear-gamma` (with `Y900_IPE_DYN_IQ=1` and `calib_active=1`) still applies
  the Q10 1:1 LUT, selects `g_y_target=3075.0` (unless an explicit valid
  `--y-target`/`Y900_IPE_Y_TARGET` is given), and keeps
  `dyn_iq_brightness_guard_ok()` on the single-gamma rule. `DYN_IQ=0` or
  `calib_active=0` still forces `linearize_gamma152=0` even when env is `=1`.
- **`Y900_IPE_BAYER_WB=1` stays default (board-verified on #147)**: with
  `linear_gamma152=0` and `y_target=2200.0`, all three sensors passed cleanly
  with 0 Mode0 fallbacks and 0 AE<->AWB oscillation: `ov13b10` 99.6% OK
  (`22.17/20.94/21.78`), `sc820acs` 99.7% OK (`137.93/138.12/137.86`), `ov02b10`
  100.3% OK (`49.06/47.53/51.95`). Known trade-off: `sc820acs` ceiling-lamp
  highlight pixels `>=250` rose from `0.17%` to `4.23%` under `bayer_wb=1`
  (WB gain applied pre-demosaic in `WB141`); use `--no-bayer-wb` or
  `Y900_IPE_BAYER_WB=0` for instant A/B if highlight roll-off matters.

## 0.3.6 (P0-2: Bayer WB default, single-layer Gamma152 decoupling, calibrated `g_y_target`, brightness guard)

Note: `Y900_IPE_LINEAR_GAMMA152` defaulted to `1` in 0.3.6-1; 0.3.6-2 reverted it
to `0` after board #147 (see above). The `BAYER_WB=1` default and coupling/guard
code paths below are unchanged.

- **`Y900_IPE_BAYER_WB=1` by default**: WB gains now run through VFE `WB141`
  (`{G, B, R}` Q10) with unity-WB `CC131` (pure calibrated CCT CCM) in both
  `program_wb_and_ccm()` and the AWB loop. `Y900_IPE_BAYER_WB=0` restores unity
  `WB141` (`[1024, 1024, 1024]`) + WB folded into `CC131` for instant A/B.
  `Y900_IPE_BAYER_WB_POST` stays default `0` because CP595 proved `AE_BG` is
  `PRE_WB141` (`TAP_ORDER=PRE_WB141`, ratios ~1.00) on both `sc820acs` and
  `ov13b10` — AE/AWB stats do not see downstream `WB141` gains, so applying
  Bayer WB does not feed back into AWB. `a3_init()` and `a3_reapply()` write
  `WB141` + `CC131` synchronously right after `start_preview` before frame 1
  is processed, so frame 1 never runs with stale `WB141` + identity `CC131`.
- **`Y900_IPE_LINEAR_GAMMA152=1` (single-layer gamma decoupling, opt-in since 0.3.6-2)**:
  when `Y900_IPE_DYN_IQ=1`, `calib_active=1` and `Y900_IPE_LINEAR_GAMMA152=1`, IPE
  `Gamma152` is patched from the frozen HWL LUT to an exact Q10 1:1 linear LUT
  (`base[i]=4*i`, `delta[i]=4` for `i=0..255`; `base[0]=0`, `base[128]=512`,
  `base[255]=1020`, `base[i]+delta[i]==base[i+1]` for all `i=0..254` and last
  segment endpoint `1024` = Q10 unity). Default `Y900_IPE_LINEAR_GAMMA152=0`
  keeps HWL `Gamma152` untouched; `Y900_IPE_DYN_IQ=0` (Mode0) or `calib_active=0`
  always forces `linearize_gamma152=0`. `LTM203` `sel6/7` remain untouched
  (`ltm_scale = 0.0f` — packed 32-bit bitfields, never scaled as `uint16`).
- **Calibrated `g_y_target` = `3075.0` coupled to opt-in single-layer gamma**:
  `ipe_3a_select_y_target(dyn_iq, linear_gamma152, has_explicit, explicit_target)`
  selects `Y900_IPE_Y_TARGET` (or `--y-target`) if valid finite `[400.0, 8000.0]`,
  else `3075.0` when `dyn_iq && linear_gamma152`, else `2200.0` (Mode0, default
  `linear_gamma152=0`, and `--no-linear-gamma` all keep `2200.0`). The original
  `3075.0` calibration math assumed 1:1 `Gamma152` received linear input; on
  #147 it did not prevent raw-linear dark output (`meanY` 77.09), so `2200.0`
  is used unless linear gamma is explicitly opted in. Invalid/out-of-range or
  NaN overrides fall back to the coupled target.
- **Brightness guard redesign (`dyn_iq_brightness_guard_ok`)**: default HWL gamma
  (`linear_gamma152=0`) keeps `cur >= 0.80 * ref`; opt-in single-layer gamma
  (`linear_gamma152=1`) keeps the black-crush/corrupt-DMI rule
  (`ref >= 25.0 && (cur < 15.0 || cur < ref * 0.35)`), where dark scenes
  (`ref < 25`) never false-fallback. Logs emit
  `y_target=%.1f linear_gamma152=%d bayer_wb=%d` at init/startup/status and in
  the periodic 3A line (`bayer_wb=%d` also in broker startup), plus
  `linear_gamma152=%d` in `dyn_iq brightness guard`.
- **`y900-ipe` flags/env**: `enable-preview` writes `Y900_IPE_BAYER_WB` (default
  `1`), `Y900_IPE_LINEAR_GAMMA152` (default `0`) and `Y900_IPE_Y_TARGET` (only
  when explicitly set) into `20-ipe.conf`. Flags `--linear-gamma`,
  `--no-linear-gamma`, `--bayer-wb`, `--no-bayer-wb`, `--y-target V` and matching
  env overrides are supported alongside `--no-dyn-iq`/`--dyn-iq`, `--tf241`,
  `--tf241-force` and `--no-tf241`. `y900-ipe status` prints drop-in IQ env and
  coupled `y_target` (`2200.0` by default).
- **`y900-ipe still` / `CAL_BIN` (`/usr/bin/ife980-fd-3a`) exact behavior**:
  - `CAL_BIN` is `y900-fd-3a`'s `ife980-fd-3a` (`ife980_fd_3a.c`), which supports
    `--y-target` (`main()` arg parser). `y900-ipe` probes support without
    touching hardware via `"$CAL_BIN" --y-target 2200 --selftest` (`--selftest`
    runs pure math LUT/locus checks and exits before opening any device).
  - When supported (all packaged `y900-fd-3a`), `cal_args` appends
    `--y-target "$eff_y"` so calibration converges to `3075.0` only when
    `DYN_IQ=1` and `LINEAR_GAMMA152=1`, `2200.0` for Mode0/default, or the
    explicit `--y-target`/`Y900_IPE_Y_TARGET` override. If an older custom
    `CAL_BIN` fails the probe, `--y-target` is omitted and a warning is logged.
  - `--patch-hwl` on the staged HWL copy is invoked with explicit
    `Y900_IPE_DYN_IQ`, `Y900_IPE_LINEAR_GAMMA152`, `Y900_IPE_BAYER_WB` and
    `Y900_IPE_Y_TARGET` environment so staged `Gamma152` matches calibration.
  - Note: `CAL_BIN` (`y900-fd-3a`) itself always programs unity `WB141` and folds
    WB into `CC131` during its calibration loop; the captured still therefore
    uses calibrated WB exactly once (WB in `CC131`, unity `WB141`) while IPE
    `Gamma152` follows `LINEAR_GAMMA152`.
- **Instant board A/B rollback (no package reinstall)**:
  - Full Mode0 frozen baseline: `sudo y900-ipe enable-preview --no-dyn-iq`
    (or `Y900_IPE_DYN_IQ=0`).
  - Default 0.3.6-2 preview (HWL `Gamma152` + `WB141` Bayer WB): `sudo y900-ipe enable-preview`.
  - Previous 0.3.5 Mode1 WB placement (HWL `Gamma152` + WB in `CC131`):
    `sudo y900-ipe enable-preview --no-linear-gamma --no-bayer-wb`.
  - Opt-in raw-linear single-gamma A/B: `--linear-gamma` (auto `y_target=3075.0`;
    `--no-linear-gamma` returns to `y_target=2200.0`).

## 0.3.8 (Dynamic preview VBLANK, still long-exposure swap, high-ISO IQ, P2/EEPROM defaults, opt-in ANR142)

- **Dynamic preview `VBLANK` (`Y900_IPE_DYN_VBLANK=1`, `Y900_IPE_PREVIEW_MAX_EXP_MS=66.7`)**:
  expands/shrinks sensor `VBLANK` across 33.3 / 50.0 / 66.7 ms tiers with
  12-frame + 600 ms hysteresis cooldown in both builtin and `stock_3a` AE loops
  (expand: `VBLANK -> EXPOSURE+GAIN`; shrink: `EXPOSURE+GAIN -> VBLANK`).
- **Still equivalent long-exposure / lower-gain swap (`Y900_IPE_STILL_MAX_EXP_MS`)**:
  defaults to 125 ms (`ov13b10`) and 100 ms (`sc820acs`, `ov02b10`; `0` disables)
  with 10 ms anti-flicker half-cycle flooring (`50ms/15.5x -> 120ms/6.46x` on
  `ov13b10`). Restores preview `VBLANK`/exposure/gain unconditionally before
  preview restart.
- **High-ISO IQ tuning**: gain-aware `GLUT160` `lift` cap (down to `0.18` at
  high gain underexposure), scalar `ABF451` fallback ceiling raised `52 -> 78`,
  `ASF352` high-ISO taper (`min 0.30..0.38` instead of `0.90`), `HNR111` shadow
  floor (`hnr_floor`), and stronger `CE121` high-ISO chroma rolloff.
- **Defaults flipped ON from board A/B (`0.3.7-6`)**: `Y900_IPE_P2_TUNING=1`
  (stock `ABF451_LUT`/`PDPC`/`BLS`, `ov13b10` preview `sigma_MAD` `0.31 -> 0.22`)
  and `Y900_IPE_EEPROM=1`. `Y900_IPE_STOCK_3A=0` stays off (2.2x-3.1x
  overexposure). `Y900_IPE_TF241=0` stays off (needs CamX dual-input HWL).
  `Y900_IPE_LINEAR_GAMMA152=0` unchanged.
- **Opt-in stock Chromatix `ANR142` (`Y900_IPE_DYN_ANR142=0`)**: adds
  `anr142_patch.{h,c}` + `y900_anr142_tuning.h` for in-place per-sensor/per-gain
  tuning across `AnrFull`/`AnrDc4`/`AnrDc16` while preserving `0x04870`/`0x04900`
  bypass bits verbatim and keeping `AnrDc64` and `dmi.bin` untouched.

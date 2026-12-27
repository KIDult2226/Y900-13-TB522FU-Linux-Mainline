# y900-ipe-3a

> 公开源码/配方：本目录（`KIDult2226/y900-porting` `packages/y900-ipe-3a/`）；预编译 aarch64
> 包随公开 release `y900-device-support-20261226` 分发（`y900-ipe-3a-0.3.4-2-aarch64.pkg.tar.zst`）。
> 适用设备：**Lenovo Y900 13（TB522FU / SM8750）**；不含逐机序列号/校准/用户数据。

Qualcomm IPE still-capture frontend and persistent preview provider for Y900 / TB522FU. Loads the downstream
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
sudo y900-ipe enable-preview                   # Mode1 default: 20-ipe.conf + restart y900-camera-broker
sudo y900-ipe enable-preview --no-dyn-iq       # Mode0 baseline (frozen HWL)
sudo y900-ipe disable-preview                  # back to default y900-fd-3a 10-fd.conf (remembers opt-out)
```

`enable-preview` writes
`/etc/systemd/system/y900-camera-broker.service.d/20-ipe.conf` with
`Y900_BROKER_HW_CMD=/usr/lib/y900-ipe/bin/ife980-ipe-hw`,
`Y900_IPE_DYN_IQ=1` and `Y900_IPE_TF241=0` by default, runs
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
  and refuses mismatches. Static-DT kernel releases (`y900-loom10-20261226-ipe-phase1f`
  and later, including `y900-loom10-20261227-ipe-phase4`) ship `camera_qcs9100.ko`
  in `/lib/modules/$(uname -r)/extra`, which `y900-ipe` prefers and loads without
  the runtime overlay; the bundled trace33 module remains the fallback for older
  kernels.
- `fw/CAMERA_ICP.*` — stock vendor ICP firmware segments, vendored in
  `y900-ipe-assets.tar.zst` (public hardware asset; Y900/TB522FU only).
- `hwl/hwl_ov13_4224_jenc`, `hwl/hwl_sc820_3264_jenc`,
  `hwl/hwl_ov02_1600_jenc` — offline-generated tuned HWL packages (uv split
  into B_OUTUV for qcom-jenc), kept flat for `y900-ipe still` compatibility.
- `hwl/preview-hwl/hwl_ov13_1408`, `hwl/preview-hwl/hwl_sc820_1664`,
  `hwl/preview-hwl/hwl_ov02_832` — preview tuned HWL packages consumed by the
  persistent `ife980-ipe-hw` provider. The package width is the VFE 64-byte
  aligned stride/bpl (1408/1664/832); the provider keeps the active display
  width separate (1402/1632/800) and crops the padding during GPU render.
- `bin/ife980-ipe-hw` — persistent broker provider built from source during
  packaging; `bin/ipe-rotate-jpeg` — libjpeg-turbo rotation helper.
- `bin/camtest_vfe-*-jenc` — host cross-compiled aarch64 capture binaries
  (source `camtest_hwl.c` included for reference).
- `cam-ipe-pcoff.dtbo` — reference overlay (the runtime overlay is embedded in
  `cam_ovl.ko`).

Evidence: `CP536` (trace33 ov02), `CP535` (trace32 ov13 3A calibrated),
`CP534` (trace30 sc820 IPE→qcom-jenc), `CP533` (trace29 DMABUF jenc).

## Board verification status

- `0.2.5-1` (CP575): 三摄 IPE 预览 ~19.5–20.4 fps；三摄 IPE still `rc=0`
  （ov13b10 4204×3120、sc820acs 3260×2448、ov02b10 1596×1200 正立，无右缘绿边）；
  切摄、AF、still 后预览自动恢复通过；dmesg SMMU/Watchdog/SFR/CPAS_STOP/qstat/
  dma_buf_release/ENODEV 全 0；`disable-preview` 回退 FD 三摄 `rc=0`。
- `0.3.1-1` (CP577): Mode0 与 `--dyn-iq --no-tf241`（Mode1）均通过；Mode1 亮度护栏
  99.0–103.7% 未触发，sc820acs G/R 1.028→1.003、ov02b10 G/R 0.883→1.003 且预览/still
  噪声下降；TF241 单输入自动禁用（待双输入 HWL）。
- `0.3.2-1` (CP578): 无参数 `enable-preview` 修复；默认 Mode0，Mode0/Mode1 三摄预览+
  still 全 `rc=0`，护栏 98.4–104.3% OK，dmesg 0 fault，FD fallback 三摄 `rc=0`。
- `0.3.3-1` (CP579–CP581，配合 `y900-loom10-20261227-ipe-phase4` 内核): 安装/升级自动
  启用 IPE 预览（`20-ipe.conf` 含 `Y900_IPE_DYN_IQ=1`/`TF241=0`），三摄预览
  20.41/19.51/20.65 fps、三摄 still 全 `rc=0`（mean RGB 中性，G/R 0.985–1.048），
  亮度护栏 6 次 83.2–105.7% 未回退，dmesg 全 0；`disable-preview` 后 `pacman -U`
  重装保持 FD（opt-out marker 生效）；`enable-preview` 失败自动回 FD 路径由主机 mock
  覆盖。
- 内核前置：静态相机 DT 内核 `y900-loom10-20261226-ipe-phase1f`+（`qcom,camera` 静态
  节点、`camera_qcs9100` 自动加载、无需 `cam_ovl`）；`y900-loom10-20261227-ipe-phase4`
  额外提供 `71-y900-cam-icp-no-uaccess.rules`（subdev `0600 root:root` 无 ACL）、
  `cam-icp1`/`cam-ofe` 绑定与 CPAS NRT 修复（`CPAS_START qstat 0x0=0`）。
- 仍待办：TF241 双输入 HWL（当前默认关闭）、OFE runtime probe 固件错误
  （`OFE_DM: Request based flush unsupported` / `Error status 0x000a0001`，不在当前
  成像主路径，pending）、sc820acs 更高增益下的进一步色彩标定。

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
  `hwl_ov13_1408` (`1408x1040`, active `1402x1040`). Each HWL `plan.width`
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

## 0.3.4 / 0.3.4-2 (front still mirror fix, IQ sharpen, ov13b10 CDAF, sysfs jenc lookup)

- `0.3.4-1`: unified still NV12 crop / horizontal mirror / 180-degree rotation
  in `ipe_crop_transform_nv12()` (removes fork/exec of `ipe-rotate-jpeg` from
  `ife980-ipe-hw`; CLI binary retained), fixing sc820acs still left-right mirror
  vs preview (NCC normal 0.4408->0.9975). HNR111 Q7 LUT capped at `0x80` across
  all 33 entries (preserving word 8 bits [31:8]), softer ASF352 roll-off and ABF451
  cap 52 (LapVar +46%/+53%, LapCenter +80%/+83% on ov13b10/ov02b10). ov13b10
  auto initial CDAF at frame 12 (silent), orientation-mapped ROI sharpness,
  dynamic coarse step, `focus_max` cap 640, AE hold with cleanup/shoot release.
- `0.3.4-2`: `find_jpeg_dev()` uses sysfs `find_v4l("qcom-jpeg-enc", ...)`
  without `/dev/videoN` blind open-probing; early `camera.shoot` focus interrupt
  restores previous lens position when still in initial `focus_wait`; AE hold
  transitions logged (`ae_hold 0 -> 1` / `1 -> 0`).
- Board status (CP589): default IPE stills/preview/record/AF pass; package is
  stable `y900-local-2026-12-27.2` (`y900-local-pkgs` main `38786b65`), and this
  public source tree matches `packages/y900-ipe-3a` 0.3.4-2. Known limitation:
  FD fallback (`disable-preview`) stills can fall back to CPU when `qcom-jenc`
  stalls in `cam_cpas`-inactive conditions (not closed; see `y900-fd-3a` 0.1.11
  notes). TF241 dual-input HWL and OFE probe remain pending.

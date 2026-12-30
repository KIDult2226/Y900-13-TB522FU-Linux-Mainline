# Y900 / TB522FU 公开硬件、固件与服务资产

适用设备：**Lenovo Y900 13（TB522FU / SM8750）**。本 release 把此前只放在私有
`y900-local-pkgs` 的 Y900 硬件/服务预编译包、固件、NPU runtime、相机/音频/电源/
充电旁路组件公开；**其它 Y900 按公开教程安装时不再需要私有 `[y900-local]` 源，也不需要在平板上编译。**
源码/配方同步公开在 `KIDult2226/Y900-13-TB522FU-Linux-Mainline` 的 `packages/`、`audio/`、`firmware/`、`npu/`。
不含逐机序列号、校准、人脸模板或用户数据；原厂固件/库/算法版权归原权利人，按原厂许可使用，不提供担保。

## 资产清单

### 可直接安装的 pacman 预编译包（aarch64，除注明外）

- `y900-porting-services-1.0.0-24-aarch64.pkg.tar.zst` — 手写笔 UPower/udev、`pen-charge-status`、自适应 ZRAM、协议感知手动 `y900-charge`/`y900-bypass-bar` 旁路、键盘灯/侧键/SD 挂载等 units
- `y900-fd-3a-0.1.11-1-aarch64.pkg.tar.zst` — IFE980 FD 3A/标定 helper、`ife980-fd-hw` 相机 provider（VFE dma-buf→EGL 零拷贝预览、多 EGL context 修复、自动发现 `qcom-camss` media 设备以兼容静态相机 DT、`qcom-jpeg-enc` 改由 `/sys/class/video4linux` 名称查找消除盲扫 open/close 触发面）、FD 默认 modprobe/broker drop-in、三摄 smoke 脚本
- `y900-ipe-3a-0.3.7-6-aarch64.pkg.tar.zst` — Qualcomm IPE 常驻预览 provider 与全分辨率 still（3A→VFE 零拷贝→tuned HWL IPE→qcom-jenc；0.3.5 HAF10 CAF/LSC 插值/AWB 改进、0.3.6-2 默认 `DYN_IQ=1`/`LINEAR_GAMMA152=0`/`BAYER_WB=1`、0.3.7 opt-in Stock 3A Bionic worker/P2/EEPROM-OTP/CAF_SEQ、0.3.7-5 冷启动预热、0.3.7-6 `ov13b10` 预览宽 1400 + route 顺序修复 Meishe 斜切；安装后自动启用 IPE 预览 Mode1，`disable-preview` 一键回退 FD 并跨升级记住 opt-out；含预编译模块/overlay/固件/调优 HWL 资产；0.3.7-6 已板端验证）
- `dux-camera-0.1.0.r47.g8cf420e-1-aarch64.pkg.tar.zst` — Dux 原生相机/broker/Iris/qcom-jenc/FD provider hook；r47 Meishe NV21 4 字节宽度补齐/裁回防御（非 4 字节对齐预览宽如 1402x1040），避免 stock `libNvEffectSdkCore.so` 逐行斜切（r47 板端复验待做）
- `braun-2026.12.25.r26-1-aarch64.pkg.tar.zst` — TB522FU 相机服务（GPU demosaic/降噪/对焦/多帧）
- `power-profiles-daemon-0.30-10-aarch64.pkg.tar.zst` — Y900 SCMI cpufreq / Adreno / thermal 三档 PPD 补丁版
- `y900-dolby-dap-1.0.0-6-aarch64.pkg.tar.zst` — 原厂 Dolby DAP3 用户态桥接/配置（8 动态 profile + 3 legacy 共 11 文件、SIGHUP 热切 + 原子持久 symlink、PipeWire 扬声器 sink `channelVolumes`→Q4 dB pregain 同步、helper pidfile）
- `y900-audio-firmware-1.0.0-8-aarch64.pkg.tar.zst` — TB522FU 全 companion 音频拓扑（642c deep-buffer SKTune，28,280 B，SAL `0x4012`/SP_RX/SPLITTER `0x418e`/vol_ctrl `0x4057`，修复 SAL module id/字节序/端口与 SET_CFG padding）+ ACF（同内容也在 `y900-audio-firmware.tar.zst` 和 `audio/firmware/`）
- `v4l2loopback-y900-0.15.4-3-aarch64.pkg.tar.zst` — Y900 修补的 v4l2loopback 0.15.4（sysfs `capture_open`/`capture_streaming`/`reader_count`，WeMeet `memory=0`/nonblocking 兼容）；**预编译模块绑定 `7.4.0-rc7-tb522fu-loom10`（ABI `this_module=0x0004c0`）**，内核更新后须按同内核树重建
- `tb522fu-desktop-policy-20261225-1-aarch64.pkg.tar.zst` — 升级/ABI 策略与 `/etc/pacman.d/tb522fu.conf`
- `dux-lenovo-extras-0.2.2-1-any.pkg.tar.zst` — 键盘 RGB/灯环/手电筒/AON 注视/电源策略
- `tb522fu-camera-isp-0.7.2-8-aarch64.pkg.tar.zst` — Y900 libcamera 0.7.2 软 ISP（OV13B10/SC820ACS/OV02B10 helper；`gaze-y900` 直接依赖）
- `gaze-y900-0.6.2-6-aarch64.pkg.tar.zst` — Gaze 0.6.2 Y900（密码/HWKM、Dux 锁屏、通用 PAM session 模块、相机 drop-in）
- `gaze-y900-camera-gui-0.6.2-6-aarch64.pkg.tar.zst` — Y900 Gaze 相机选择器与前摄镜像修正
- `dux-greeter-2.2.1-1-aarch64.pkg.tar.zst` — Dux Shell 风格 greetd 登录页（上游 arm64 release；含 sysusers/tmpfiles 与补全；provides `dux-greeter-git`）

### 固件、runtime 与脚本

- `y900-cdsp-firmware.tar.zst` — 20 个 CDSP/NPU 固件（`cdsp.*`/`cdsp_dtb.*`），解包到 `/usr/lib/firmware/qcom/sm8750/lenovo/tb522fu/`
- `y900-npu-runtime.tar.zst` — NPU 用户态 helper/库/activation units；解包到 `/`
- `y900-audio-firmware.tar.zst` — `TB522FU-skt-tplg.bin`（28,280 B，sha256 `18a77d58…`）+ `aw88461_acf.bin`（解包到 `/`）
- `y900-audio-driver-inputs.tar.zst` — `sp-bank.bin` + `sp-re.bin`（内核源码/构建输入）
- `wowtype-0.7.18-npu-source.tar.zst`、`wowtype-npu-runtime.tar.zst` — WowType NPU 源码快照与预编译 userspace（模型权重不随包分发）
- `tb522fu-camera-loom10.service` — 修复后的相机开机服务单元（`ExecStartPre` 等 DSI 就绪，避免首启被 `ExecCondition` 跳过）
- `install-y900-public-support.sh` — 一键校验/安装 release 内 pacman 包、固件、NPU runtime、相机 unit（支持 `--dry-run`、`--enable-services`）
- `safe_pacman_install.py` — 迁移旧手工文件时安全处理 `exists in filesystem` 的工具
- `SHA256SUMS` — 全部资产校验和

Dux Gallery 的 TinyCLIP 模型归档（`dux-gallery-models.tar.zst`）属于 `KIDult2226/dux-gallery`
仓库自身的 release `dux-gallery-models-v1`，不在本设备支持 release 重复分发；
`dux-gallery` 的 pacman 包在 `dux-wayland-v0.1.2` release 发布（`y900-local` 0.1.2 构建为 pending-board）。

## 安装（其它 Y900 设备按公开教程）

```bash
# 1) 下载本 release 全部资产到同一目录（或按需下载上面列出的包/固件/脚本）
mkdir -p ~/y900-support && cd ~/y900-support
gh release download y900-device-support-20261226 -R KIDult2226/Y900-13-TB522FU-Linux-Mainline -D .
# 或从浏览器下载同名资产

# 2) 校验
sha256sum -c SHA256SUMS

# 3) 预编译包 + 固件/runtime + 相机 unit（无需私有源，无需编译）
chmod +x install-y900-public-support.sh
sudo ./install-y900-public-support.sh --assets-dir . --enable-services

# 4) 用户级自动亮度（图形桌面用户，不是 root；源码在 configs/y900/ambient/）
./configs/y900/ambient/install.sh --enable
systemctl --user daemon-reload
systemctl --user enable --now tb522fu-ambient.service

# 5) 验证
pacman -Q y900-porting-services y900-fd-3a y900-ipe-3a dux-camera braun power-profiles-daemon y900-dolby-dap y900-audio-firmware v4l2loopback-y900 gaze-y900 gaze-y900-camera-gui tb522fu-camera-isp dux-greeter
systemctl is-active y900-camera-broker tb522fu-camera-loom10 y900-bypass-bar.socket power-profiles-daemon
systemctl --failed --no-pager
powerprofilesctl list
pen-charge-status
```

手动等价 `pacman -U`（若脚本不适用）：

```bash
sudo pacman -U --noconfirm --needed \
  braun-2026.12.25.r26-1-aarch64.pkg.tar.zst \
  dux-camera-0.1.0.r47.g8cf420e-1-aarch64.pkg.tar.zst \
  y900-fd-3a-0.1.11-1-aarch64.pkg.tar.zst \
  y900-ipe-3a-0.3.7-6-aarch64.pkg.tar.zst \
  y900-porting-services-1.0.0-24-aarch64.pkg.tar.zst \
  power-profiles-daemon-0.30-10-aarch64.pkg.tar.zst \
  y900-dolby-dap-1.0.0-6-aarch64.pkg.tar.zst \
  y900-audio-firmware-1.0.0-8-aarch64.pkg.tar.zst \
  v4l2loopback-y900-0.15.4-3-aarch64.pkg.tar.zst \
  tb522fu-desktop-policy-20261225-1-aarch64.pkg.tar.zst \
  dux-lenovo-extras-0.2.2-1-any.pkg.tar.zst \
  tb522fu-camera-isp-0.7.2-8-aarch64.pkg.tar.zst \
  gaze-y900-0.6.2-6-aarch64.pkg.tar.zst \
  gaze-y900-camera-gui-0.6.2-6-aarch64.pkg.tar.zst \
  dux-greeter-2.2.1-1-aarch64.pkg.tar.zst
sudo tar --no-same-owner --no-overwrite-dir --zstd -xf y900-cdsp-firmware.tar.zst -C /
sudo tar --no-same-owner --no-overwrite-dir --zstd -xf y900-audio-firmware.tar.zst -C /
sudo tar --no-same-owner --no-overwrite-dir --zstd -xf y900-npu-runtime.tar.zst -C /
sudo install -Dm644 tb522fu-camera-loom10.service /etc/systemd/system/tb522fu-camera-loom10.service
sudo systemctl daemon-reload
sudo systemctl enable y900-camera-broker.service tb522fu-camera-loom10.service \
  y900-bypass-bar.socket zram-swap.service power-profiles-daemon.service
sudo systemctl enable --now y900-bypass-bar.socket
```

NPU 完整启用仍需要匹配的 `linux` 内核 release companion 与 `/etc/tb522fu/board == lenovo-tb522fu`；
安装后检查：

```bash
sudo /usr/local/libexec/y900-npu/activate.loom10 verify --no-install   # 版本后缀随 uname -r 变化
y900-npu status
```

## 已知边界

- **充电协议**：手动旁路与 PPS 重协商 reacquire 已在此包；ADSP 固件满电 PPS 重协商根因仍待完善（S7 部分），自动满电旁路按用户要求移除。
- **Gaze/HWKM**：`gaze-y900`、`gaze-y900-camera-gui`、`tb522fu-camera-isp` 的源码/补丁在 `packages/`，本 release 直接提供预编译 aarch64 包；未安装时仍可密码登录。Gaze 密码会话当前按本地用户 UID 1001 绑定。
- **Dux greeter**：`dux-greeter-2.2.1-1-aarch64.pkg.tar.zst` 打包上游 `duxlabs-dev/dux-greeter` v2.2.1 arm64 二进制与 sysusers/tmpfiles；`docs/REPRODUCE.md` 2.8.1 给出完整安装和启用步骤。
- **相机 FD / IPE**：release 提供 `y900-fd-3a 0.1.11`、`y900-ipe-3a 0.3.7`（pkgrel 6）与 `dux-camera 0.1.0.r47.g8cf420e` 预编译包；仓库 `packages/y900-fd-3a/`、`packages/y900-ipe-3a/`、`packages/dux-camera/` 同版本源码。FD 含 GPU still 后处理、VFE dma-buf→EGL 预览、多 context 修复、静态相机 DT 下的 `qcom-camss` media 设备自动发现及 `qcom-jpeg-enc` sysfs 查找。IPE 0.3.7-6 在安装/升级时自动启用 IPE 常驻预览（Mode1 `Y900_IPE_DYN_IQ=1`/`LINEAR_GAMMA152=0`/`BAYER_WB=1`/TF241 关；三摄 still/预览/冷启动/ov13b10 1400 宽防斜切已板端验证），`sudo y900-ipe disable-preview` 一键回退 FD 并跨升级记住 opt-out；需要静态相机 DT 内核 `y900-loom10-20261226-ipe-phase1f`+（推荐 `y900-loom10-20261227-ipe-p2-ofe-v2` 或更新，含 FD `qcom-jenc` NRT 修复）。FD 回退时 `qcom-jenc` 在 `cam_cpas` 非活跃场景的超时已由内核 `phase4e-jenc-nrt`（#147）修复并回归（27/27 硬编 8–46 ms，0 timeout/fallback）。仍属 pending/观察项：TF241 双输入 HWL（默认关闭）、sc820acs 高增益 AWB/噪声标定、`BAYER_WB=1` 下 sc820 顶灯高光比例（0.17%→4.23% 观察）、2–3px 边缘微绿边 cosmetic、`dux-camera r47` 板端复验、`dux-gallery 0.1.2` pending-board。
- **v4l2loopback-y900**：模块与 `7.4.0-rc7-tb522fu-loom10` 内核 ABI 绑定；更换内核后必须按同内核树重建/更新包，否则加载失败。
- **Y900 平板绝不编译**；仅在主机或 GitHub-hosted arm64 runner 构建。

---

# English summary (Y900/TB522FU only)

This release publishes installable aarch64 pacman packages and firmware/runtime tarballs
for the Y900/TB522FU hardware stack that were previously only available from the private
`y900-local-pkgs` source: camera (`braun`, `dux-camera`, `y900-fd-3a`, `y900-ipe-3a`),
`v4l2loopback-y900`, power profiles (`power-profiles-daemon`), porting/charge services
(`y900-porting-services`), Dolby DAP, audio/CDSP firmware, NPU runtime, and the fixed
camera service unit. Source recipes and tarballs are in `KIDult2226/Y900-13-TB522FU-Linux-Mainline` under
`packages/`, `audio/`, `firmware/`, and `npu/`. Verify `SHA256SUMS`; run
`sudo ./install-y900-public-support.sh --assets-dir . --enable-services` (or manual
`pacman -U` + `tar` commands above). Do not compile on the Y900 tablet. Device-series
scope only; no per-unit serials/calibration/credentials; vendor assets remain under their
original licenses. Charging firmware PPS full-charge root cause remains pending; Gaze
(`gaze-y900`, `gaze-y900-camera-gui`, `tb522fu-camera-isp`) and `dux-greeter` are now
included, with source/recipes in `packages/`.

Updated packages in this sync:
- `y900-audio-firmware 1.0.0-8`: full 642c companion topology (deep-buffer SKTune
  `642c01f2…`, SAL `0x4012`, SP_RX, SPLITTER `0x418e`, vol_ctrl `0x4057`, 28,280 B
  sha256 `18a77d58…`; SAL module id/endianness/port info/SET_CFG padding fixes) plus
  `y900-audio-firmware.tar.zst` refreshed to the same topology; board A/B verified.
- `y900-dolby-dap 1.0.0-6`: stock Dolby DAP3 processing with 8 dynamic profiles + 3
  legacy (11 files), SIGHUP live profile switch with atomic persistent symlink, PipeWire
  speaker-sink `channelVolumes` → Q4 dB pregain sync, helper pidfile; board verified.
- `y900-ipe-3a 0.3.7-6`: IPE persistent preview/still with 0.3.5 CAF/LSC/AWB work,
  0.3.6-2 defaults (`DYN_IQ=1`, `LINEAR_GAMMA152=0`, `BAYER_WB=1`), 0.3.7 opt-in
  Stock 3A worker/P2/EEPROM/CAF_SEQ, 0.3.7-5 cold-start warmup, and 0.3.7-6 ov13b10
  preview width 1400 + route-order fix (zero Meishe row shear); board verified (CP604).
- `dux-camera 0.1.0.r47.g8cf420e`: Meishe NV21 4-byte width pad/unpad defense for
  non-4-byte-aligned preview widths; board verification of r47 pending.
- `v4l2loopback-y900 0.15.4-3`: Y900 sysfs + WeMeet patches rebuilt for kernel
  `7.4.0-rc7-tb522fu-loom10` ABI `this_module=0x0004c0`; manual kernel-matched module.

Camera notes: `y900-fd-3a 0.1.11-1` discovers `qcom-jpeg-enc` via
`/sys/class/video4linux` instead of blind `/dev/videoN` probing; the former FD
`qcom-jenc` DMA stall in `cam_cpas`-inactive conditions is fixed by kernel
`phase4e-jenc-nrt` (#147) and later (27/27 hardware encodes 8–46 ms, 0 timeout/fallback).
IPE 0.3.7-6 enables IPE preview by default on install/upgrade (Mode1), with
`sudo y900-ipe disable-preview` restoring FD and remembering the opt-out across upgrades.
Still pending: TF241 dual-input HWL (off by default), sc820acs high-gain AWB/noise
calibration, sc820 ceiling-lamp highlight ratio observation under `BAYER_WB=1`, 2–3px
edge cosmetic green fringe, `dux-camera r47` board verification, and `dux-gallery 0.1.2`
pending-board. `dux-gallery` packages/models remain in their own `KIDult2226/dux-gallery`
releases (`dux-wayland-v0.1.2`, `dux-gallery-models-v1`).

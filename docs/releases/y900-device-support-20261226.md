# Y900 / TB522FU 公开硬件、固件与服务资产

适用设备：**Lenovo Y900 13（TB522FU / SM8750）**。本 release 把此前只放在私有
`y900-local-pkgs` 的 Y900 硬件/服务预编译包、固件、NPU runtime、相机/音频/电源/
充电旁路组件公开；**其它 Y900 按公开教程安装时不再需要私有 `[y900-local]` 源，也不需要在平板上编译。**
源码/配方同步公开在 `KIDult2226/y900-porting` 的 `packages/`、`audio/`、`firmware/`、`npu/`。
不含逐机序列号、校准、人脸模板或用户数据；原厂固件/库/算法版权归原权利人，按原厂许可使用，不提供担保。

## 资产清单

### 可直接安装的 pacman 预编译包（aarch64，除注明外）

- `y900-porting-services-1.0.0-15-aarch64.pkg.tar.zst` — 手写笔 UPower/udev、`pen-charge-status`、自适应 ZRAM、协议感知手动 `y900-charge`/`y900-bypass-bar` 旁路、键盘灯/侧键/SD 挂载等 units
- `y900-fd-3a-0.1.11-1-aarch64.pkg.tar.zst` — IFE980 FD 3A/标定 helper、`ife980-fd-hw` 相机 provider（VFE dma-buf→EGL 零拷贝预览、多 EGL context 修复、自动发现 `qcom-camss` media 设备以兼容静态相机 DT、`qcom-jpeg-enc` 改由 `/sys/class/video4linux` 名称查找消除盲扫 open/close 触发面）、FD 默认 modprobe/broker drop-in、三摄 smoke 脚本
- `y900-ipe-3a-0.3.4-2-aarch64.pkg.tar.zst` — Qualcomm IPE 常驻预览 provider 与全分辨率 still（3A→VFE 零拷贝→tuned HWL IPE→qcom-jenc；安装后自动启用 IPE 预览 Mode1，`disable-preview` 一键回退 FD 并跨升级记住 opt-out；前摄 sc820acs still 镜像修复、HNR/ASF/ABF 锐度提升、ov13b10 自动 CDAF/ROI/AE hold、sysfs 查找 `qcom-jpeg-enc`；含预编译模块/overlay/固件/调优 HWL 资产）
- `dux-camera-0.1.0.r46.gcd138e8-1-aarch64.pkg.tar.zst` — Dux 原生相机/broker/Iris/qcom-jenc/FD provider hook
- `braun-2026.12.25.r26-1-aarch64.pkg.tar.zst` — TB522FU 相机服务（GPU demosaic/降噪/对焦/多帧）
- `power-profiles-daemon-0.30-10-aarch64.pkg.tar.zst` — Y900 SCMI cpufreq / Adreno / thermal 三档 PPD 补丁版
- `y900-dolby-dap-1.0.0-4-aarch64.pkg.tar.zst` — 原厂 Dolby DAP2 用户态桥接/配置
- `y900-audio-firmware-1.0.0-1-aarch64.pkg.tar.zst` — TB522FU LL 音频拓扑/ACF（同内容也在 `y900-audio-firmware.tar.zst` 和 `audio/firmware/`）
- `tb522fu-desktop-policy-20261225-1-aarch64.pkg.tar.zst` — 升级/ABI 策略与 `/etc/pacman.d/tb522fu.conf`
- `dux-lenovo-extras-0.2.2-1-any.pkg.tar.zst` — 键盘 RGB/灯环/手电筒/AON 注视/电源策略

### 固件、runtime 与脚本

- `y900-cdsp-firmware.tar.zst` — 20 个 CDSP/NPU 固件（`cdsp.*`/`cdsp_dtb.*`），解包到 `/usr/lib/firmware/qcom/sm8750/lenovo/tb522fu/`
- `y900-npu-runtime.tar.zst` — NPU 用户态 helper/库/activation units；解包到 `/`
- `y900-audio-firmware.tar.zst` — `TB522FU-skt-tplg.bin` + `aw88461_acf.bin`
- `y900-audio-driver-inputs.tar.zst` — `sp-bank.bin` + `sp-re.bin`（内核源码/构建输入）
- `wowtype-0.7.18-npu-source.tar.zst`、`wowtype-npu-runtime.tar.zst` — WowType NPU 源码快照与预编译 userspace（模型权重不随包分发）
- `tb522fu-camera-loom10.service` — 修复后的相机开机服务单元（`ExecStartPre` 等 DSI 就绪，避免首启被 `ExecCondition` 跳过）
- `install-y900-public-support.sh` — 一键校验/安装 release 内 pacman 包、固件、NPU runtime、相机 unit（支持 `--dry-run`、`--enable-services`）
- `safe_pacman_install.py` — 迁移旧手工文件时安全处理 `exists in filesystem` 的工具
- `SHA256SUMS` — 全部资产校验和

Dux Gallery 的 TinyCLIP 模型归档（`dux-gallery-models.tar.zst`）属于 `KIDult2226/dux-gallery`
仓库自身的 release `dux-gallery-models-v1`，不在本设备支持 release 重复分发；
`dux-gallery` 的 pacman 包在 `dux-wayland-v0.1.2` release 发布。

## 安装（其它 Y900 设备按公开教程）

```bash
# 1) 下载本 release 全部资产到同一目录（或按需下载上面列出的包/固件/脚本）
mkdir -p ~/y900-support && cd ~/y900-support
gh release download y900-device-support-20261226 -R KIDult2226/y900-porting -D .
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
pacman -Q y900-porting-services y900-fd-3a dux-camera braun power-profiles-daemon y900-dolby-dap y900-audio-firmware
systemctl is-active y900-camera-broker tb522fu-camera-loom10 y900-bypass-bar.socket power-profiles-daemon
systemctl --failed --no-pager
powerprofilesctl list
pen-charge-status
```

手动等价 `pacman -U`（若脚本不适用）：

```bash
sudo pacman -U --noconfirm --needed \
  braun-2026.12.25.r26-1-aarch64.pkg.tar.zst \
  dux-camera-0.1.0.r46.gcd138e8-1-aarch64.pkg.tar.zst \
  y900-fd-3a-0.1.11-1-aarch64.pkg.tar.zst \
  y900-ipe-3a-0.3.4-2-aarch64.pkg.tar.zst \
  y900-porting-services-1.0.0-15-aarch64.pkg.tar.zst \
  power-profiles-daemon-0.30-10-aarch64.pkg.tar.zst \
  y900-dolby-dap-1.0.0-4-aarch64.pkg.tar.zst \
  y900-audio-firmware-1.0.0-1-aarch64.pkg.tar.zst \
  tb522fu-desktop-policy-20261225-1-aarch64.pkg.tar.zst \
  dux-lenovo-extras-0.2.2-1-any.pkg.tar.zst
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
- **Gaze/HWKM**：`packages/gaze-y900/` 公开了 PAM/HWKM 配方与源码；Gaze 上游基础包是第三方可选件，不随本 release 分发；不装 Gaze 时使用密码登录。
- **相机 FD / IPE**：release 提供 `y900-fd-3a 0.1.11` 与 `y900-ipe-3a 0.3.4`（pkgrel 2）预编译包；仓库 `packages/y900-fd-3a/`、`packages/y900-ipe-3a/` 同版本源码。FD 含 GPU still 后处理、VFE dma-buf→EGL 预览、多 context 修复、静态相机 DT 下的 `qcom-camss` media 设备自动发现及 `qcom-jpeg-enc` sysfs 查找（消除盲扫 `/dev/videoN` 触发 `cam_req_mgr_close` 的副作用）。IPE 0.3.4-2 在安装/升级时自动启用 IPE 常驻预览（Mode1 `Y900_IPE_DYN_IQ=1`/TF241 关；前摄 still 镜像修复、尺寸/方向正确、锐度与 ov13b10 CDAF/AE hold 提升），`sudo y900-ipe disable-preview` 一键回退 FD 并跨升级记住 opt-out；需要静态相机 DT 内核 `y900-loom10-20261226-ipe-phase1f`+（推荐 `y900-loom10-20261227-ipe-phase4c`，修复 VFE teardown SMMU fault 并改善 qcom-jenc 停流）。**已知限制（CP589，未闭环）**：FD 回退时 `qcom-jenc` 硬编在 `cam_cpas` 非活跃（如亮屏唤醒/Android `droidloom` 启动后）仍可能 `poll()` 超时并出现 `encoder HW stop timeout`，随后优雅回退 CPU libjpeg-turbo 编码（单张 ~5.2 s）；默认 IPE 成像主路径（VFE→IPE→`qcom-jenc` DMABUF）正常。TF241 降噪（待双输入 HWL）、OFE runtime probe 固件错误及 2–3px 边缘微绿边仍为 pending。
- **Y900 平板绝不编译**；仅在主机或 GitHub-hosted arm64 runner 构建。

---

# English summary (Y900/TB522FU only)

This release publishes installable aarch64 pacman packages and firmware/runtime tarballs
for the Y900/TB522FU hardware stack that were previously only available from the private
`y900-local-pkgs` source: camera (`braun`, `dux-camera`, `y900-fd-3a`, `y900-ipe-3a`), power profiles
(`power-profiles-daemon`), porting/charge services (`y900-porting-services`), Dolby DAP,
audio/CDSP firmware, NPU runtime, TinyCLIP models, and the fixed camera service unit.
Source recipes and tarballs are in `KIDult2226/y900-porting` under `packages/`, `audio/`,
`firmware/`, and `npu/`. Verify `SHA256SUMS`; run `sudo ./install-y900-public-support.sh
--assets-dir . --enable-services` (or manual `pacman -U` + `tar` commands above). Do not
compile on the Y900 tablet. Device-series scope only; no per-unit serials/calibration/
credentials; vendor assets remain under their original licenses. Charging firmware PPS
full-charge root cause and optional third-party Gaze/HWKM app remain pending.
Camera update: this release now ships `y900-fd-3a 0.1.11-1` and
`y900-ipe-3a 0.3.4-2` (prebuilt and in `packages/`, Chinese notes above).
0.3.4 fixes front-camera still mirroring, improves sharpness/IQ and ov13b10
CDAF, and both packages discover `qcom-jpeg-enc` via `/sys/class/video4linux`
instead of blindly opening/closing `/dev/videoN` (avoiding accidental
`cam_req_mgr_close` / `CAM_SD_SHUTDOWN`). Known limitation (CP589, not closed):
in FD fallback (`disable-preview`), `qcom-jenc` hardware encoding can still
stall when `cam_cpas` is inactive (observed after display wake and Android
`droidloom` container start, with `cam_req_mgr_close=0`), causing
`encoder HW stop timeout` and graceful CPU libjpeg-turbo fallback (~5.2 s per
still). Default IPE stills/preview are unaffected.

# Y900 / TB522FU 公开设备支持包（2026-12-30）

适用设备：**Lenovo Y900 13（TB522FU / SM8750）**。本 release 对齐 2026-12-30 冻结板端状态，一次收齐此前分散在 `y900-device-support-20261226` 与私有 `y900-local-pkgs` 里的全部 Y900 硬件、服务、桌面集成、开机主题、手写/输入法桥接和 DroidLoom 扩展包。**按公开教程安装不再依赖私有 `[y900-local]` 源，也不需要在平板上编译。**

所有源码与配方均在公开仓库 [`KIDult2226/Y900-13-TB522FU-Linux-Mainline`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline)（`packages/`、`audio/`、`firmware/`、`npu/`）及独立公开仓库 [`KIDult2226/dux-camera`](https://github.com/KIDult2226/dux-camera)、[`KIDult2226/dux-lenovo-extras`](https://github.com/KIDult2226/dux-lenovo-extras) 中。不含逐机序列号、校准、人脸模板、密钥或用户数据；原厂固件、库和算法归原权利人所有，按原厂许可使用，不提供担保。

## 资产清单

### 预编译 pacman 包（共 23 个）

- **音频与电源**：
  - `y900-audio-firmware-1.0.0-10-aarch64.pkg.tar.zst` — SKTune bc25 全 companion 拓扑（28,280 B，SHA-256 `8efa4d5add7b8e9f616320d116f0c7ffa68f3ed1ec786946736674d449541e08`）+ `aw88461_acf.bin`
  - `y900-dolby-dap-1.0.0-7-aarch64.pkg.tar.zst` — Dolby DAP3 用户态桥接（10 个动态 profile/方向文件 + 3 个 legacy alias 共 13 份、`loud` 后处理链、空闲 SIGHUP 热切、PipeWire `pregain` 同步）
  - `power-profiles-daemon-0.30-15-aarch64.pkg.tar.zst` — SCMI cpufreq、Adreno/thermal 与 IPA 三档调校（balanced 250 mW，16 个单核热区走 `power_allocator` 80/85°C、`CoreCapSustainablePowerUw=300000`）
  - `scx-scheds-y900-1.1.5-2-aarch64.pkg.tar.zst` — 重打包 `scx_lavd` 与 `y900-scx-lavd-manager`（可选启用，默认 EEVDF）
  - `y900-porting-services-1.0.0-26-aarch64.pkg.tar.zst` — 手写笔 UPower/udev、`pen-charge-status`、自适应 ZRAM、按实测 USB 供电/电池反馈判断的有线旁路（含 `usb_input_limit()`）、配合 Dux 充电上限（50–100%，默认 100%，5 点回差）、键盘灯/侧键/SD 挂载与调度 drop-in
- **相机与视频**：
  - `dux-camera-0.1.0.r47.g8cf420e-1-aarch64.pkg.tar.zst` — Dux 原生相机（已开源至 [`KIDult2226/dux-camera`](https://github.com/KIDult2226/dux-camera)；r47 增加 Meishe NV21 4 字节对齐防御）
  - `braun-2026.12.25.r26-1-aarch64.pkg.tar.zst` — TB522FU 相机管线服务
  - `y900-fd-3a-0.1.11-1-aarch64.pkg.tar.zst` — IFE980 FD 3A/标定 helper 与 `ife980-fd-hw` provider
  - `y900-ipe-3a-0.3.8-1-aarch64.pkg.tar.zst` — Qualcomm IPE 常驻预览与 still（动态预览 `VBLANK` 33.3/50.0/66.7 ms、拍照长曝光降增益 125/100 ms、高 ISO IQ、`P2_TUNING=1`/`EEPROM=1` 默认开启、opt-in `DYN_ANR142=0`；`disable-preview` 回退 FD）
  - `v4l2loopback-y900-0.15.4-4-aarch64.pkg.tar.zst` — Y900 sysfs/WeMeet 修补模块（`this_module=0x500`，匹配 `7.4.0-rc7-tb522fu-loom10` #190 / `y900-loom10-20261230-ipa4`）
  - `tb522fu-camera-isp-0.7.2-8-aarch64.pkg.tar.zst` — libcamera 0.7.2 软 ISP
- **桌面、登录、输入与策略**：
  - `dux-lenovo-extras-0.2.2-1-any.pkg.tar.zst` — 键盘 RGB、灯环、手电筒、AON 注视不息屏、电源策略
  - `dux-greeter-git-2.2.0.r19.gba31180c-1-aarch64.pkg.tar.zst` — Dux Shell 风格 greetd 登录页（上游 `master` `ba31180c`，`QTRUNTIME=0`，dlopen 系统 `libdux-qt-runtime.so.0`）
  - `y900-plymouth-theme-1.0.2-1-aarch64.pkg.tar.zst` — Connect-Arch Plymouth 开机主题（3840×2560 原生 1:1 帧，DeviceScale=1；1.0.1 修复无内核 splash 参数时的图形启动）
  - `tb522fu-desktop-policy-20261230-1-aarch64.pkg.tar.zst` — 升级/ABI 策略与 `/etc/pacman.d/tb522fu.conf`（移除 `mesa`/`vulkan-freedreno`/`vulkan-mesa-implicit-layers` 的 `IgnorePkg`，见 issue `#4`）
  - `gaze-y900-0.6.2-6-aarch64.pkg.tar.zst`、`gaze-y900-camera-gui-0.6.2-6-aarch64.pkg.tar.zst` — Gaze 0.6.2 Y900（源码编译 `pam_gaze_session.so`）与相机选择器
  - `dux-handwriting-0.1.1-1-aarch64.pkg.tar.zst` — Zinnia + Tegaki 简体中文手写识别 D-Bus 服务（`PKGBUILD` 已改用 `bsdtar` 解压并在 GitHub-hosted `ubuntu-24.04-arm` 原生构建）
- **DroidLoom 扩展包**：
  - `droidloom-gui-0.1.0-71-aarch64.pkg.tar.zst` — DroidLoom 管理窗口
  - `droidloom-superdrag-1.0.0-20-any.pkg.tar.zst` — 长按拖拽、剪贴板 UTF-8 与 `NeatTextView` exact 文本捕获
  - `droidloom-y900-icon-overlay-1.0.0-1-aarch64.pkg.tar.zst` — 圆形 `config_icon_mask` RRO 覆盖包
  - `droidloom-y900-inputflinger-1.0.0-1-aarch64.pkg.tar.zst` — 修复日志锁崩溃并保留微信分栏触摸补丁的 `libinputflinger.so`
  - `droidloom-y900-notification-sound-1.0.0-3-aarch64.pkg.tar.zst` — 复用宿主 DMS 通知音并带升级自动重挂 hook

### 固件、运行时与脚本

- `y900-audio-firmware.tar.zst` — 已重打为当前 SKTune bc25 `TB522FU-skt-tplg.bin`（`8efa4d5a…`）与 `aw88461_acf.bin`
- `y900-audio-driver-inputs.tar.zst` — `sp-bank.bin` 与 `sp-re.bin` 内核驱动输入
- `y900-cdsp-firmware.tar.zst` — 20 个 CDSP/NPU 固件
- `y900-npu-runtime.tar.zst` — NPU 用户态二进制运行时
- `wowtype-0.7.18-npu-source.tar.zst`、`wowtype-npu-runtime.tar.zst` — WowType NPU 源码快照与运行时树（`build: manual`，无 `.pkg.tar.zst`；模型权重不随包分发）
- `tb522fu-camera-loom10.service` — 修复后的相机开机服务单元
- `install-y900-public-support.sh`、`safe_pacman_install.py`、`SHA256SUMS`

## 安装与回退

```bash
mkdir -p ~/y900-support && cd ~/y900-support
gh release download y900-device-support-20261230 -R KIDult2226/Y900-13-TB522FU-Linux-Mainline -D . --clobber
sha256sum -c SHA256SUMS
chmod +x install-y900-public-support.sh
sudo ./install-y900-public-support.sh --assets-dir . --enable-services
```

- 升级旧手工文件遇 `exists in filesystem` 时，改用 `sudo python3 safe_pacman_install.py <包文件>`，不要用 `--overwrite '*'`。
- 安装或升级 `droidloom-*` 后执行 `droidloomctl restart` 或重启设备；换了内核后须同树重建 `v4l2loopback-y900`。
- 回退：用旧包 `pacman -U` 降级，或从 `y900-device-support-20261226` 取回对应旧资产；IPE 回退 FD 跑 `sudo y900-ipe disable-preview`。

## 已知边界与板端差异（如实记录）

- **板端验证与收口（2026-12-30）**：参考机已通过 `pacman -U` 安装并验证 `y900-ipe-3a 0.3.8-1`（`Qkk` 164/0，三摄实拍 `σ_mean(Y)` 降 28%–41%，`ov02b10-otp4` 32B 首次实机加载通过，零 fault；`DYN_ANR142=0`/`STOCK_3A=0`/`TF241=0` 保持默认关闭）、`dux-camera r47`（`ov13b10` 4204×3120 实拍通过）、`gaze-y900 0.6.2-6`（`Qkk` 45/0，`gazed` 正常运行，重启后等待下次密码登录解锁模板）、`y900-porting-services 1.0.0-25`（`Qkk` 113/0，`usb_input_limit()` 已实载，`y900-charge doctor` OK）、`dux-greeter-git 2.2.0.r19.gba31180c-1`（`Qkk` 24/0，`95-y900-handoff.hook` / `guard verify` 全过，未注销重启重测交互登录页）、`tb522fu-desktop-policy 20261230-1`（`Qkk` 3/0，配合 `extra/mesa`、`vulkan-freedreno`、`vulkan-mesa-implicit-layers 1:26.3.3-1` 通过 `eglinfo`/`vulkaninfo`/`vainfo`/`ife980-fd-hw --gpu-selftest`）；独立 `dux-imefocus` 已同步 `wayland_v2` 跳过补丁（`1.0.2-1`）并标 `manual` + `conflicts=('dux-plugin-virtualkeyboard')`，已移出默认公开 release（`desktop-env-forks` `9f47a6c` 已补齐反向 `provides`/`conflicts`，待下次 `build-all.yml` 入二进制）。
- **充电策略**：手动旁路可用，实验性满电自动旁路已移除，ADSP 固件满电 PPS 重协商根因（S7）仍待修。
- **Gaze**：密码会话当前按本地用户 UID 1001 绑定；未安装不影响密码登录。
- **WowType NPU**：因依赖原厂模型与 QNN 运行时树，按源码 + runtime tar 提供，不在平板编译。

---

# English release notes (Y900 / TB522FU only)

This release aligns the public device-support bundle with the updated 2026-12-30 Y900 board state and ships 23 prebuilt pacman packages, updated bc25 audio firmware (`y900-audio-firmware 1.0.0-10`, SHA-256 `8efa4d5add7b8e9f616320d116f0c7ffa68f3ed1ec786946736674d449541e08`), Dolby DAP3 1.0.0-7 (13 profiles + optional `loud` post chain + idle SIGHUP reload), PPD `0.30-15`, `y900-ipe-3a 0.3.8-1` (dynamic preview `VBLANK` 33.3/50.0/66.7 ms, still long-exposure swap 125/100 ms, high-ISO IQ, `P2_TUNING=1`/`EEPROM=1` defaults, opt-in `DYN_ANR142=0`), `v4l2loopback-y900 0.15.4-4` (`this_module=0x500` for kernel `7.4.0-rc7-tb522fu-loom10` #190), `y900-plymouth-theme 1.0.2`, `scx-scheds-y900`, `y900-porting-services 1.0.0-26` (includes `usb_input_limit()` for `PD_PPS`, supply/battery-feedback wired bypass, and Dux charge-limit service), the 5 `droidloom-*` extension packages, `dux-handwriting 0.1.1-1`, `gaze-y900*`, `tb522fu-camera-isp`, `dux-greeter-git 2.2.0.r19.gba31180c-1` (upstream `master` `ba31180c`, `QTRUNTIME=0`, system `libdux-qt-runtime.so.0`), `dux-camera r47` (now public at `KIDult2226/dux-camera`), `dux-lenovo-extras`, firmware/NPU/WowType runtime tarballs (`wowtype-npu` is `build: manual`, no `.pkg.tar.zst`), `tb522fu-camera-loom10.service`, `install-y900-public-support.sh`, `safe_pacman_install.py`, and `SHA256SUMS`. Standalone `dux-imefocus` (`1.0.2-1`, synced `wayland_v2` skip, `conflicts=('dux-plugin-virtualkeyboard')`) is removed from the default bundle because `dux-plugin-virtualkeyboard` already ships the newer `libduximefocus.so`.

Install:
```bash
mkdir -p ~/y900-support && cd ~/y900-support
gh release download y900-device-support-20261230 -R KIDult2226/Y900-13-TB522FU-Linux-Mainline -D . --clobber
sha256sum -c SHA256SUMS
chmod +x install-y900-public-support.sh
sudo ./install-y900-public-support.sh --assets-dir . --enable-services
```

2026-12-30 board follow-up: `y900-ipe-3a 0.3.8-1` (`Qkk` 164/0, three-camera still `σ_mean(Y)` down 28%–41%, first silicon `ov02b10-otp4` 32B load, zero faults; `DYN_ANR142=0`/`STOCK_3A=0`/`TF241=0` remain opt-in off), `dux-camera r47`, `gaze-y900 0.6.2-6`, `y900-porting-services 1.0.0-25` (`Qkk` 113/0, `usb_input_limit()` live, `y900-charge doctor` OK), `dux-greeter-git 2.2.0.r19.gba31180c-1` (`Qkk` 24/0, `y900-handoff/guard verify` passed; interactive logout/login screen not yet re-tested), and `tb522fu-desktop-policy 20261230-1` (`Qkk` 3/0, dropping `mesa`/`vulkan-freedreno`/`vulkan-mesa-implicit-layers` from `IgnorePkg`, verified with ALARM `1:26.3.3-1` via `eglinfo`/`vulkaninfo`/`vainfo`/`ife980-fd-hw --gpu-selftest`; running `niri`/`dms` switch on next logout/reboot) were installed via `pacman -U` and verified. Standalone `dux-imefocus` (`1.0.2-1`, `manual`, `conflicts=('dux-plugin-virtualkeyboard')`) was removed from the default release bundle; `desktop-env-forks` `9f47a6c` adds reverse `provides`/`conflicts` for the next `build-all.yml` build. Never compile on the Y900 tablet. Device-series scope only; no per-unit serials, calibration, face templates, credentials or personal data. Vendor binaries remain under their original licenses without warranty. Full-charge PPS renegotiation root cause (S7) remains pending. Rollback via `pacman -U` from `y900-device-support-20261226`, or `sudo y900-ipe disable-preview` for IPE→FD.


## 2026-12-31 追加更新

- `y900-porting-services 1.0.0-26`（SHA-256 `9cb8bb4e3b85d8f4c532801dbddf5ec6b45de9a6e798eae1f9dbd777a4bf6cbd`）：有线旁路改为按实测 USB 供电/电池反馈判断，并配合 Dux 电池页的充电上限（50–100%，默认 100%，5 个百分点回差，手动优先，PM5 验证后自动旁路）。
- `y900-plymouth-theme 1.0.2-1`（SHA-256 `aa703872451132618b1670c9466ee7a4c04b4342041e69c58fa895962e2bf015`）：按 3840×2560 实际物理分辨率原生 1:1 渲染（DeviceScale=1；1.0.1 修复无内核 splash 参数时的图形启动）；`1.0.2` 仍待板端目视复验。
- 其余包与 `SHA256SUMS` 保持同步；公开配方 `packages/y900-porting-services`、`packages/y900-plymouth-theme` 已更新。`desktop-2026.12.31.1` 桌面栈与私有累计版 `y900-local-2026-12-31.1` 同日发布。

2026-12-31 follow-up: refreshed the public bundle with `y900-porting-services 1.0.0-26` (supply/battery-feedback wired bypass + Dux applied charge-limit service) and `y900-plymouth-theme 1.0.2-1` (native 3840×2560 1:1 frames, DeviceScale=1, graphical-boot fix; visual board check pending), plus refreshed `SHA256SUMS`. `desktop-2026.12.31.1` and cumulative `y900-local-2026-12-31.1` were published the same day.

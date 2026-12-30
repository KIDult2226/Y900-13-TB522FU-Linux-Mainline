# 公开硬件与服务包源码（Y900 / TB522FU）

本目录收齐了 Y900 硬件、系统服务、桌面适配和 DroidLoom 扩展的 Arch 配方、补丁与源码（共 24 个包目录；`dux-lenovo-extras` 源码在独立公开仓库 [`KIDult2226/dux-lenovo-extras`](https://github.com/KIDult2226/dux-lenovo-extras)，`wowtype-npu` 在 [`npu/wowtype/`](../npu/wowtype/README.md)）。对应的 23 个预编译 `aarch64` / `any` pacman 包发布在公开 release [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230)（独立 `dux-imefocus` 已移出默认 bundle）。

仅适用于 **Lenovo Y900 13（TB522FU，SM8750）**，不含逐机序列号、校准、人脸模板或用户数据。原厂固件、库和算法归原权利人所有，按原厂许可使用，不提供担保。

| 包 / 目录 | 内容 | 公开 release 资产 |
|---|---|---|
| `y900-porting-services/` | 手写笔 UPower/udev 通知、`pen-charge-status`、自适应 ZRAM、协议感知手动 `y900-charge`/`y900-bypass-bar` 旁路（含 `usb_input_limit()`）、键盘灯/侧键/SD 挂载等 unit | `y900-porting-services-1.0.0-25-aarch64.pkg.tar.zst` |
| `y900-fd-3a/` | IFE980 FD 3A/标定 helper、`ife980-fd-hw` 相机 provider（`0.1.11` 改为按 `/sys/class/video4linux` 名称查 `qcom-jpeg-enc`）、FD 默认 modprobe/broker drop-in、三摄 smoke 脚本 | `y900-fd-3a-0.1.11-1-aarch64.pkg.tar.zst` |
| `y900-ipe-3a/` | Qualcomm IPE 常驻预览与全分辨率 still（源码已至 `0.3.8-1`：动态预览 `VBLANK`、拍照长曝光降增益、高 ISO IQ、`P2_TUNING=1`/`EEPROM=1` 默认开启、opt-in `DYN_ANR142=0`、`TF241=0`、`STOCK_3A=0`）；安装后启用 Mode1，`disable-preview` 回退 FD 并记住 opt-out | `y900-ipe-3a-0.3.7-6-aarch64.pkg.tar.zst`（源码已至 `0.3.8-1`，待下次 release 刷新） |
| `dux-camera/` | Dux 原生相机、异步 broker、Iris 录像、qcom-jenc 拍照；源码已公开于 [`KIDult2226/dux-camera`](https://github.com/KIDult2226/dux-camera)（`main` `8cf420e`）；r47 增加 Meishe NV21 4 字节对齐防御（参考机已装并实拍验证） | `dux-camera-0.1.0.r47.g8cf420e-1-aarch64.pkg.tar.zst` |
| `braun/` | TB522FU 相机管线服务（GPU demosaic/降噪/对焦/多帧；附 `tb522fu-braun-r26.tar.gz`） | `braun-2026.12.25.r26-1-aarch64.pkg.tar.zst` |
| `power-profiles-daemon/` | Y900 SCMI cpufreq、Adreno/thermal 与 IPA 三档调校（`0.30-15`：balanced 250 mW，16 个单核热区走 `power_allocator` 80/85°C、`CoreCapSustainablePowerUw=300000`） | `power-profiles-daemon-0.30-15-aarch64.pkg.tar.zst` |
| `y900-dolby-dap/` | 原厂 Dolby DAP3 用户态桥接（`1.0.0-7`：10 个动态 profile/方向文件 + 3 个 legacy alias 共 13 份、`loud` 后处理链、空闲 SIGHUP 热切、PipeWire `pregain` 同步；源码在 [`audio/dolby-dap/`](../audio/dolby-dap/README.md)） | `y900-dolby-dap-1.0.0-7-aarch64.pkg.tar.zst` |
| `y900-audio-firmware/` | SKTune bc25 全 companion 音频拓扑（28,280 B，`8efa4d5a…`）与 `aw88461_acf.bin`；源文件在 [`audio/firmware/`](../audio/firmware/README.md) | `y900-audio-firmware-1.0.0-10-aarch64.pkg.tar.zst` |
| `v4l2loopback-y900/` | Y900 sysfs/WeMeet 修补 `v4l2loopback 0.15.4`（`manual`，`this_module=0x500`，绑定 `7.4.0-rc7-tb522fu-loom10` #190 ABI；换内核须同树重建） | `v4l2loopback-y900-0.15.4-4-aarch64.pkg.tar.zst` |
| `tb522fu-desktop-policy/` | 升级/ABI 策略与 `/etc/pacman.d/tb522fu.conf`（`20261230-1` 已解除 Mesa 三包 `IgnorePkg`） | `tb522fu-desktop-policy-20261230-1-aarch64.pkg.tar.zst` |
| `scx-scheds-y900/` | 重打包 ALARM `scx-scheds` 的 `scx_lavd` + `y900-scx-lavd-manager`（可选启用，默认回退 EEVDF） | `scx-scheds-y900-1.1.5-2-aarch64.pkg.tar.zst` |
| `y900-plymouth-theme/` | Connect-Arch Plymouth 开机主题（3840×2560 `DeviceScale=2`，240 帧 + 原厂联想底标） | `y900-plymouth-theme-1.0.0-1-aarch64.pkg.tar.zst` |
| `gaze-y900/` | Gaze 0.6.2 Y900：完整源码快照、从源码编译的 `pam_gaze_hwkm.c` 及服务 drop-in | `gaze-y900-0.6.2-6-aarch64.pkg.tar.zst` |
| `gaze-y900-camera-gui/` | Y900 相机选择器与前摄镜像修正（`gui.patch` + 完整源码） | `gaze-y900-camera-gui-0.6.2-6-aarch64.pkg.tar.zst` |
| `tb522fu-camera-isp/` | libcamera 0.7.2 软 ISP（OV13B10/SC820ACS/OV02B10 helper，全部补丁公开） | `tb522fu-camera-isp-0.7.2-8-aarch64.pkg.tar.zst` |
| `dux-greeter-git/` | Dux Shell 风格 greetd 登录页（上游 `master` `ba31180c`，`QTRUNTIME=0`，dlopen 系统 `libdux-qt-runtime.so.0`） | `dux-greeter-git-2.2.0.r19.gba31180c-1-aarch64.pkg.tar.zst` |
| `dux-greeter/` | 上游 `v2.2.1` release 二进制参考配方（仅保留对照，公开 release 改发 `dux-greeter-git`） | （未纳入默认 release） |
| `dux-handwriting/` | Zinnia + Tegaki 简体中文手写识别 D-Bus 服务（`PKGBUILD` 已改用 `bsdtar` 解压） | `dux-handwriting-0.1.1-1-aarch64.pkg.tar.zst` |
| `dux-imefocus/` | 供 Dux 虚拟键盘使用的 Fcitx5 焦点与候选桥接插件（独立配方 `1.0.2-1`，已同步 `wayland_v2` 跳过补丁并声明 `conflicts=('dux-plugin-virtualkeyboard')`，标 `manual`） | （已移出默认 release；由 `dux-plugin-virtualkeyboard` 内置） |
| `droidloom-gui/` | 重打包上游 DroidLoom 管理窗口（启停、渲染器与游戏驱动设置） | `droidloom-gui-0.1.0-71-aarch64.pkg.tar.zst` |
| `droidloom-superdrag/` | DroidLoom 长按拖拽与剪贴板 UTF-8/NeatTextView exact 捕获覆盖包（`1.0.0-20`） | `droidloom-superdrag-1.0.0-20-any.pkg.tar.zst` |
| `droidloom-y900-icon-overlay/` | 圆形 `config_icon_mask` 静态 RRO 覆盖包 | `droidloom-y900-icon-overlay-1.0.0-1-aarch64.pkg.tar.zst` |
| `droidloom-y900-inputflinger/` | 修复 `DroidloomInput` 日志锁崩溃并保留微信分栏触摸补丁的 `libinputflinger.so` | `droidloom-y900-inputflinger-1.0.0-1-aarch64.pkg.tar.zst` |
| `droidloom-y900-notification-sound/` | 让 DroidLoom 复用宿主 DMS 通知音，并带升级后自动重挂 hook | `droidloom-y900-notification-sound-1.0.0-3-aarch64.pkg.tar.zst` |
| （独立仓库 `dux-lenovo-extras`） | 键盘 RGB、灯环、手电筒、AON 注视不息屏、电源策略 | `dux-lenovo-extras-0.2.2-1-any.pkg.tar.zst` |

## 安装与构建

- **直接安装（推荐）**：下载 [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) 全部资产并校验 `SHA256SUMS`，运行：
  ```bash
  sudo ./install-y900-public-support.sh --assets-dir . --enable-services
  ```
  完整步骤见 [`docs/REPRODUCE.md`](../docs/REPRODUCE.md) 2.9.0，发布规范见 [`docs/PUBLIC-RELEASE-POLICY.md`](../docs/PUBLIC-RELEASE-POLICY.md)。
- **从源码构建（仅工作站或 GitHub-hosted arm64）**：**Y900 平板绝不编译**。维护者在工作站或 GitHub-hosted `ubuntu-24.04-arm` 容器按各子目录 `PKGBUILD` 执行 `makepkg`，再上传到 release。`dux-camera`、`braun` 的源码包已在目录内提交；`wowtype-npu` 源码与运行时见 [`npu/wowtype/`](../npu/wowtype/README.md)。

# 公开硬件/服务包源码（Y900 / TB522FU）

本目录把此前只放在私有 `y900-local-pkgs` 的 Y900 硬件/服务包配方、补丁和源码
直接放进公开仓库；对应的**预编译 aarch64 pacman 包**发布在公开 release
[`y900-device-support-20261226`](https://github.com/KIDult2226/y900-porting/releases/tag/y900-device-support-20261226)
（以后每个 `y900-device-support-*` release 都会带可直接安装的二进制资产）。

**适用范围**：所有内容仅适用于 Lenovo Y900 13（TB522FU，SM8750）；不含逐机
序列号、校准、人脸模板或用户数据。原厂固件/库/算法版权归原权利人，按原厂许可
使用，不提供担保。

| 包/目录 | 内容 | 公开 release 资产 |
|---|---|---|
| `y900-porting-services/` | 手写笔 UPower/udev 通知、`pen-charge-status`、自适应 ZRAM、协议感知手动 `y900-charge`/`y900-bypass-bar` 旁路、键盘灯/侧键/SD 挂载等 systemd units | `y900-porting-services-1.0.0-24-aarch64.pkg.tar.zst` |
| `y900-fd-3a/` | IFE980 FD 3A/标定 helper、`ife980-fd-hw` 相机 provider（0.1.11：通过 `/sys/class/video4linux` 名称查找 `qcom-jpeg-enc`，不再盲扫 `open()/close()` `/dev/videoN`；保留 0.1.10 的 `qcom-camss` media 自动发现、VFE dma-buf→EGL 预览、多 context 修复；FD `qcom-jenc` 在 `cam_cpas` 非活跃时的 DMA 滞留已由内核 `phase4e-jenc-nrt` #147 修复）、FD 默认 modprobe/broker drop-in、镜头切换 smoke 脚本（源码与公开预编译均为 0.1.11） | `y900-fd-3a-0.1.11-1-aarch64.pkg.tar.zst` |
| `y900-ipe-3a/` | Qualcomm IPE 常驻预览 provider 与全分辨率 still（3A→VFE 零拷贝→tuned HWL IPE→qcom-jenc；0.3.7-6：0.3.5 CAF/LSC/AWB、0.3.6-2 默认 `DYN_IQ=1`/`LINEAR_GAMMA152=0`/`BAYER_WB=1`、0.3.7 opt-in Stock 3A/P2/EEPROM-OTP/CAF_SEQ、0.3.7-5 冷启动预热、0.3.7-6 `ov13b10` 1400 宽 + route 顺序防 Meishe 斜切；安装后默认启用 IPE 预览 Mode1，`disable-preview` 回退 FD 并跨升级记住 opt-out；含 `y900-ipe-assets.tar.zst` 与 clean-room Stock 3A worker 输入 `y900-stock-3a-bionic-0.3.7.4.tar.zst`） | `y900-ipe-3a-0.3.7-6-aarch64.pkg.tar.zst` |
| `dux-camera/` | Dux 原生相机、异步 broker、Iris 录像、qcom-jenc 拍照、FD/Braun provider hook（含 `dux-camera-src.tar.zst`；r47 增加 Meishe NV21 4 字节宽度补齐/裁回防御，板端复验 pending） | `dux-camera-0.1.0.r47.g8cf420e-1-aarch64.pkg.tar.zst` |
| `braun/` | 原厂相机管线服务、GPU demosaic/降噪、对焦与多帧拍照（含 `tb522fu-braun-r26.tar.gz`） | `braun-2026.12.25.r26-1-aarch64.pkg.tar.zst` |
| `power-profiles-daemon/` | Y900 SCMI cpufreq、Adreno/thermal、三档配置补丁与源码 tarball | `power-profiles-daemon-0.30-10-aarch64.pkg.tar.zst` |
| `y900-dolby-dap/` | 原厂 Dolby DAP3 用户态包配方（8 动态 profile + 3 legacy、SIGHUP 热切、PipeWire pregain 同步；源码/桥接见 `audio/dolby-dap/`） | `y900-dolby-dap-1.0.0-6-aarch64.pkg.tar.zst` |
| `y900-audio-firmware/` | 音频拓扑/ACF 固件配方（642c 全 companion 拓扑 28,280 B `18a77d58…`；源文件在 `audio/firmware/`） | `y900-audio-firmware-1.0.0-8-aarch64.pkg.tar.zst` |
| `v4l2loopback-y900/` | Y900 sysfs/wemeet 修补 v4l2loopback 0.15.4 预编译模块与配方（`manual`，绑定 `7.4.0-rc7-tb522fu-loom10` ABI，内核更新后同树重建） | `v4l2loopback-y900-0.15.4-3-aarch64.pkg.tar.zst` |
| `tb522fu-desktop-policy/` | 升级/ABI 策略与 `/etc/pacman.d/tb522fu.conf` | `tb522fu-desktop-policy-20261225-1-aarch64.pkg.tar.zst` |
| `scx-scheds-y900/` | 从 ALARM `scx-scheds` repack `scx_lavd` + Y900 PPD mode 管理器 `y900-scx-lavd-manager`（可选启用，默认 EEVDF fallback） | `scx-scheds-y900-1.1.5-2-aarch64.pkg.tar.zst`（按需构建） |
| `gaze-y900/` | Gaze 0.6.2 Y900 集成：完整源码快照、`pam_gaze_hwkm.c` 通用 PAM/HWKM 模块（从源码编译）、`gaze-hwkm.service`、`20-password-session.conf`、`30-hwkm.conf`、`80-tb522fu-camera.conf` 与 `gaze-y900` overlay 配方；不再依赖参考机私有 `.so` | `gaze-y900-0.6.2-6-aarch64.pkg.tar.zst` |
| `gaze-y900-camera-gui/` | Y900 相机选择器与前摄镜像修正源码补丁/配方（`gui.patch` + 完整 Gaze 源码） | `gaze-y900-camera-gui-0.6.2-6-aarch64.pkg.tar.zst` |
| `tb522fu-camera-isp/` | Gaze/WirePlumber 直接使用的 Y900 libcamera 0.7.2 软 ISP（OV13B10/SC820ACS/OV02B10 helper，全部补丁公开） | `tb522fu-camera-isp-0.7.2-8-aarch64.pkg.tar.zst` |
| `dux-greeter/` | Dux Shell 风格 greetd 登录页 `dms-greeter`（上游 v2.2.1 aarch64 二进制、sysusers/tmpfiles、补全；包名 `dux-greeter`，替代 `dux-greeter-git`） | `dux-greeter-2.2.1-1-aarch64.pkg.tar.zst` |

## 公开 release 资产

- 公共 release：<https://github.com/KIDult2226/y900-porting/releases>
  - 每个 `y900-device-support-*` release 同时提供中文/English notes、预编译
    `.pkg.tar.zst`、固件/runtime tar、安装脚本与 `SHA256SUMS`。
  - 平板/其它 Y900 设备只需下载 release 资产并校验 `SHA256SUMS`，不编译、不依赖
    私有 `y900-local-pkgs`；**Y900 平板绝不编译**（构建只在工作站或 GitHub-hosted
    Actions 完成）。
  - 安装：把 release 资产放同一目录后执行
    `sudo ./install-y900-public-support.sh --assets-dir . --enable-services`，
    或按 [docs/REPRODUCE.md](../docs/REPRODUCE.md) 2.9 节逐项 `pacman -U`/解包。
- 发布规则见 [docs/PUBLIC-RELEASE-POLICY.md](../docs/PUBLIC-RELEASE-POLICY.md)。

## 从源码构建（仅工作站/CI）

不要在本机 Y900 平板编译；在工作站或 GitHub-hosted arm64 runner 上按各子目录
`PKGBUILD` 构建（`makepkg`），产物放到 release 资产。`dux-camera`、`braun` 的源码
tarball 已随目录提交，无需私有 `build-inputs`。

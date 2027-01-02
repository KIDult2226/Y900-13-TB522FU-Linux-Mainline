# 更换其它发行版 / 自选 Rootfs 指南

[返回 Hub](../README.md) · [复现教程](REPRODUCE.md) · [通用软件线](UNIVERSAL.md) · [子仓库索引](REPOS.md)

## 支持边界（先读）

- **默认官方路线**：使用本项目提供的 Arch Linux ARM64 预置联网底包（由 [`.github/workflows/rootfs-base.yml`](../.github/workflows/rootfs-base.yml) 在 GitHub-hosted `ubuntu-24.04-arm` 上基于官方 GPG 验签底包构建，预装 `networkmanager`、`wpa_supplicant`、`iwd`、`wireless-regdb` 并启用 `NetworkManager.service`），配合 `flash/arch/make-rootfs.sh` 与本地 `make-firmware-overlay.sh`。这条路线自 `rootfs-base-20270102-pacman` 起已预置签名源 `[dux-aarch64]` + `[y900-device]`、公钥与首启 keyring 信任服务；也可以从公开 `y900-device-support-*` 或两个 pacman 签名仓库安装预编译包，无需自行编译。旧系统迁移见 [pacman/MIGRATION.md](pacman/MIGRATION.md)。
- **拉取其它发行版或自选 rootfs**：本项目**只提供 Arch Linux（`.pkg.tar.zst`）预编译包**，不提供 `.deb`、`.rpm`、`.apk`、Nix derivation 或其他发行版的二进制源。如果你改用 Debian、Ubuntu、Fedora、Alpine、NixOS 或自建 rootfs，**需要自己从本仓库及对应子仓库的源码解决依赖、编译并打包用户态组件**；本页只提供更换发行版必须对齐的底层接口与源码入口。
- **编译地点提醒**：无论目标发行版是什么，**不要在 Y900 平板上编译**，请在本机工作站或 GitHub-hosted runner 上交叉/原生编译后再推到平板。

## 更换发行版必须对齐的 6 个接口

### 1. 内核、`boot_b`、DTB 与模块

- 直接复用 [`KIDult2226/linux` Releases](https://github.com/KIDult2226/linux/releases) 的 portable `boot_b-*.img`、`sm8750-lenovo-y900-acm.dtb` 与配套 `modules.tar.gz`；
- 将 `modules.tar.gz` 解压到目标 rootfs 的 `/usr/lib/modules/`（并注意 `depmod` 版本匹配）；
- 不要让目标发行版自带的内核包（例如 `linux-image-arm64`、`linux-aarch64`）覆盖 `boot_b` 或替换 `/usr/lib/modules/<kver>`。

### 2. `userdata` 分区布局与启动标记

`boot_b` 内置 initramfs（`y900/check-root`）按以下条件发现并校验根分区，与发行版无关：

- 分区名：`PARTNAME=userdata`（动态发现，兼容 8+128 / 12+256 / 16+512，不要写死 `/dev/sda16` 或起止扇区）；
- 文件系统与卷标：`ext4`，`LABEL=arch`（如要改卷标，需要自行修改 initramfs 并重打 `boot_b`）；
- 根标记文件：`/etc/y900-arch-root` 至少包含以下两行：

```text
board=lenovo-tb522fu
root=arch
```

如果目标发行版自带 `fstab` 生成机制，确保 `/` 挂载项与 `LABEL=arch` 一致（参考 [`flash/arch/overlay/etc/fstab`](../flash/arch/overlay/etc/fstab)）。

### 3. 设备固件 Overlay

- 使用 [`flash/arch/make-firmware-overlay.sh`](../flash/arch/make-firmware-overlay.sh) 的 `bundled` 输入生成并校验 108 个目标固件文件，合并进目标 rootfs 的 `/usr/lib/firmware/`。同时用 [`flash/arch/make-device-runtime-overlay.sh`](../flash/arch/make-device-runtime-overlay.sh) 落地 SSC daemon/libraries、静态 sensors config、31 项工厂传感器校准与脱敏的三摄 EEPROM/OTP 功能校准快照。仅剔除已识别的 OV13B10 serial 字段；运行期学习 state/logs 不复制。相机硬件 NVMEM 仍由运行时驱动读取。原厂 vendor dump 参数仍可用于维护者验证来源/更新输入，但新用户不需要提供它。
- 注意确认目标发行版的固件查找路径（部分发行版 `/lib/firmware` 是指向 `/usr/lib/firmware` 的软链；非 usrmerge 布局需自行对齐）。

### 4. 首启串口、内核模块与音频 / 蓝牙配置

首启 USB gadget **只提供 ACM 串口（`1d6b:0104`，`/dev/ttyACM0` / `ttyGS0`），不提供 `usb0` 网卡**。切换发行版时需等价迁移 [`flash/arch/overlay/`](../flash/arch/overlay/) 中的配置：

| 原文件 | 作用 / 迁移要求 |
|---|---|
| `etc/systemd/system/getty.target.wants/serial-getty@ttyGS0.service` | 首启串口登录（非 systemd 发行版请在对应 init 中配置 `ttyGS0` `115200 8N1`） |
| `etc/modules-load.d/tb522fu.conf`、`tb522fu-sd.conf` | 按顺序加载 `i2c_qcom_geni`、`wcd939x_usbss`、`pmic_glink`、`qcom_battmgr` 等依赖，避免 `pmic_glink` 早于依赖加载（见 [KNOWN-ISSUES.md](KNOWN-ISSUES.md) `ISSUE-2`） |
| `etc/modprobe.d/tb522fu.conf`、`tb522fu-panel-retained.conf` | 面板 `keep_panel_on=1` 与驱动参数 |
| `usr/lib/firmware/qcom/sm8750/`、`usr/share/alsa/ucm2/` | SKTune bc25 音频拓扑与 TB522FU ALSA UCM2 配置 |
| 蓝牙地址（**必配**） | 公开 DTS 不写死 `local-bd-address`；需通过 `qca_bdaddr` 或等价服务设置本机独立地址（见 [REPRODUCE.md 2.9](REPRODUCE.md)） |

### 5. 首启联网组件

由于没有 `usb0` 网卡，建议在制作 rootfs 时直接预装并启用 `NetworkManager`、`wpa_supplicant`、`iwd`、`wireless-regdb`（或发行版等价工具如 `systemd-networkd` + `iwd`），避免首启后只能靠串口手动传包。

### 6. 用户态包源码入口（需自行编译）

| 类别 | 源码位置 | 说明 |
|---|---|---|
| Y900 硬件与服务包（线 A） | 本仓库 [`packages/`](../packages/README.md)、[`audio/`](../audio/)（固件说明见 [`audio/firmware/README.md`](../audio/firmware/README.md)）、[`npu/`](../npu/README.md)、[`configs/y900/`](../configs/y900/README.md)、[`scripts/`](../scripts/) | `PKGBUILD` 仅作依赖、补丁、安装路径与 systemd unit 的参考配方；非 Arch 需按目标发行版打包规范移植 |
| 通用触摸桌面栈（线 B） | [UNIVERSAL.md](UNIVERSAL.md) 与 `desktop-env-forks/stacks/desktop.json` | 依赖 Rust/Cargo、Qt 6.7+、Go、Wayland 协议、`libdisplay-info`、CMake/Ninja、Fcitx5；按 `smithay` → `niri` → `dux-qt-runtime` + `quickshell` → `DankMaterialShell` / `dux-files` / 插件顺序编译 |
| 跨仓库子项目 | [REPOS.md](REPOS.md) | 含 `dux-camera`、`dux-lenovo-extras`、`droidloom`、`mark-shot`、`PiliPlus`、`dux-gallery` 等 |
| NPU / 音频二进制运行时 | [DEVICE-SPECIFIC-ASSETS.md](DEVICE-SPECIFIC-ASSETS.md) | `htp-check`、`libcdsprpc.so*`、`libggml-htp-v79.so` 等按各自 libc/ABI 兼容性验证；Dolby runtime 涉及闭源/原厂依赖 |

## 社区同板其它发行版参考

以下仓库与本项目无二进制兼容保证，仅供自行构建其它发行版时参考：

- [yeyebbc/tb522fu-debian](https://github.com/yeyebbc/tb522fu-debian)
- [arkylin/y900-linux](https://github.com/arkylin/y900-linux)

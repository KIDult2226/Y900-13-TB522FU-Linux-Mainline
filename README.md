# Y900 / TB522FU Linux Porting Hub

> **自建仓库（无上游 fork）** — 维护者 [KIDult2226](https://github.com/KIDult2226)。
>
> **通用 / Universal**：双架构触摸桌面栈、打包发布流程、配置模板与自更新脚本。
>
> **Y900 / 8E（SM8750）专用**：TB522FU 内核、设备树、固件、硬件服务包与刷机复现教程。

联想 Y900 13" 平板（Lenovo TB522FU，Qualcomm SM8750 / Snapdragon 8 Elite，Adreno 830）的 Arch Linux ARM64 移植枢纽：刷机教程、硬件能力矩阵、配置模板、公开硬件/服务包源码与各子仓库索引。

## 快速开始（Release 优先，不编译）

- **完整 rootfs（2027-01-01 里程碑正式版）**：[`y900-rootfs-20270101`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-rootfs-20270101) 精确包含冻结平板的 1,062 个软件包、内核 7.4.0-rc7-tb522fu-loom10、完整模块/固件/校准与 DroidLoom。下载和校验说明见 [发布说明](docs/releases/y900-rootfs-20270101.md)，安装步骤见 [完整 rootfs 与受控安装](docs/FULL-ROOTFS.md)。该路线会覆盖 `userdata`。
- **先读入口 skill**：[`.agents/skills/y900-porting/SKILL.md`](.agents/skills/y900-porting/SKILL.md)（主机/板端边界、路线 A/B、校验、SKU 约束、验收与回退）。
- **已有 Arch 平板升级内核**：看 [REPRODUCE.md 2.10](docs/REPRODUCE.md#210-板端自更新release-直装与回退)。联网后跑 `flash/arch/board/self-update.sh --plan`，脚本会从 `KIDult2226/linux` 自动挑选最新完整 release（含 portable `boot_b`、userspace、companion 与 `SHA256SUMS`），支持 `RELEASE_TAG=<tag>` 固定。也可复制 [BOARD-SELF-UPDATE-REQUEST.md](docs/BOARD-SELF-UPDATE-REQUEST.md) 给板端会话。
- **安装或更新 Y900 硬件与服务包**：下载 [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230)，校验 `SHA256SUMS` 后跑 `sudo ./install-y900-public-support.sh --assets-dir . --enable-services`（见 [REPRODUCE.md 2.9.0](docs/REPRODUCE.md#290-公开-release-硬件服务包直装推荐无需私有-y900-local)）。**不需要私有 `[y900-local]` 源，Y900 平板绝不编译。**
- **全新安装**：按 [REPRODUCE.md](docs/REPRODUCE.md) 2.1–2.9。内核、`boot_b`、桌面栈与硬件包全走预编译 release；首启无 `usb0` 网卡（仅 ACM 串口 `1d6b:0104`），可用 [`.github/workflows/rootfs-base.yml`](.github/workflows/rootfs-base.yml)（GitHub-hosted `ubuntu-24.04-arm`）基于官方 GPG 验签底包构建预装 `NetworkManager` / `wpa_supplicant` / `iwd` / `wireless-regdb` 的 Arch 底包，再用仓库内固件、SSC runtime、工厂传感器校准和脱敏三摄 EEPROM/OTP 快照拼装完整 rootfs（不要求用户注入厂商数据）。只清除已识别的 OV13B10 serial 字段；运行期 state、密钥、人脸模板与用户数据不带入，camera runtime 仍读板上 NVMEM/OTP。若拉取其它发行版 rootfs，需自用本仓库源码编译打包，详见 [docs/OTHER-DISTROS.md](docs/OTHER-DISTROS.md)。
- **8+128 / 12+256 / 16+512 通用**：`y900/check-root` 动态发现 `PARTNAME=userdata`，不写死 `sda16`/起始扇区/PARTUUID；ZRAM、`vm.min_free_kbytes` 与 DroidLoom memory-pressure 阈值按 `MemTotal` 缩放。不同容量 SKU 必须用 `flash/arch/gpt-part-info.py` 解析自己的 GPT。

## 两条线

### 线 A · Y900 硬件与专用软件

绑定 TB522FU / SM8750 的内核、设备树、固件、板端服务与专用插件：

- [docs/Y900.md](docs/Y900.md) — 硬件模块与专用软件总览
- [docs/HARDWARE-MATRIX.md](docs/HARDWARE-MATRIX.md) — 逐项实测状态、边界与待办
- [docs/REPRODUCE.md](docs/REPRODUCE.md) — 从原厂 Android 2.5.10.076 刷入到日用的完整教程
- [docs/RESTORE-PITFALLS.md](docs/RESTORE-PITFALLS.md) — 还原踩坑记录（关机卡死、串口、UPower/`s2idle`/电源键、旁路、DAP、相机、输入法、主题、locale、faillock）
- [docs/KNOWN-ISSUES.md](docs/KNOWN-ISSUES.md) — 已知问题与规避（`ath12k` WoWLAN/s2idle 等）
- [docs/CAMERA-IFE980-FD.md](docs/CAMERA-IFE980-FD.md) — IFE980 FD、IPE 680 与三摄 3A
- [docs/CHARGING.md](docs/CHARGING.md) — 原厂 ADSP 充电策略、旁路供电与 Dux 充电上限
- [docs/DROIDLOOM-Y900.md](docs/DROIDLOOM-Y900.md) — DroidLoom 平板身份、微信分栏、superdrag 与 Monet
- [docs/DUX-LENOVO-EXTRAS.md](docs/DUX-LENOVO-EXTRAS.md) — 键盘 RGB、灯环、手电筒与 AON 注视不息屏
- [docs/ANDROID-HARDWARE-EVIDENCE.md](docs/ANDROID-HARDWARE-EVIDENCE.md) — 原厂 Android 硬件证据与实现跟进
- [docs/DEVICE-SPECIFIC-ASSETS.md](docs/DEVICE-SPECIFIC-ASSETS.md) — 音频/NPU 专用资产与哈希清单
- [packages/](packages/README.md) · [audio/firmware/](audio/firmware/README.md) · [firmware/npu/](firmware/npu/README.md) · [npu/](npu/README.md) · [configs/y900/](configs/y900/README.md)
- 仓库：[linux](https://github.com/KIDult2226/linux)（`y900/loom10`）、[dux-camera](https://github.com/KIDult2226/dux-camera)（`main`）、[dux-lenovo-extras](https://github.com/KIDult2226/dux-lenovo-extras)（`main`）、[droidloom](https://github.com/KIDult2226/droidloom)（`main`）

### 线 B · Universal 通用软件

不绑定具体设备，任何满足依赖的 Linux Wayland 桌面都能装：

- [docs/UNIVERSAL.md](docs/UNIVERSAL.md) — 通用线索引与跨发行版安装指南
- [`.agents/skills/universal-touch-desktop/SKILL.md`](.agents/skills/universal-touch-desktop/SKILL.md) — 非 Y900 触摸屏复现 skill
- [docs/REPOS.md](docs/REPOS.md) — 全部子仓库默认分支、HEAD 提交与 3 条外部引用保留分支
- [docs/RELEASES.md](docs/RELEASES.md) — 当前发布清单
- [docs/PACKAGING-MATRIX.md](docs/PACKAGING-MATRIX.md) · [docs/PACKAGING-STANDARD.md](docs/PACKAGING-STANDARD.md) · [docs/PACMAN-REPO-Y900.md](docs/PACMAN-REPO-Y900.md) · [docs/PUBLIC-RELEASE-POLICY.md](docs/PUBLIC-RELEASE-POLICY.md) · [docs/BUILD.md](docs/BUILD.md)
- 仓库：[desktop-env-forks](https://github.com/KIDult2226/desktop-env-forks)、[niri](https://github.com/KIDult2226/niri)、[smithay](https://github.com/KIDult2226/smithay)、[DankMaterialShell](https://github.com/KIDult2226/DankMaterialShell)、[dux-files](https://github.com/KIDult2226/dux-files)、[dux-qml-common](https://github.com/KIDult2226/dux-qml-common)、[dux-qt-runtime](https://github.com/KIDult2226/dux-qt-runtime)、[dux-zones](https://github.com/KIDult2226/dux-zones)、[dux-virtualkeyboard](https://github.com/KIDult2226/dux-virtualkeyboard)、[dux-transfer-shelf](https://github.com/KIDult2226/dux-transfer-shelf)、[dms-wifi-qr-scanner](https://github.com/KIDult2226/dms-wifi-qr-scanner)、[Network-Indicator](https://github.com/KIDult2226/Network-Indicator)、[mark-shot](https://github.com/KIDult2226/mark-shot)、[PiliPlus](https://github.com/KIDult2226/PiliPlus)、[media-kit](https://github.com/KIDult2226/media-kit)、[mpv-dux-y900](https://github.com/KIDult2226/mpv-dux-y900)、[kitty](https://github.com/KIDult2226/kitty)、[gnome-clocks](https://github.com/KIDult2226/gnome-clocks)、[xwayland-satellite](https://github.com/KIDult2226/xwayland-satellite)、[dux-gallery](https://github.com/KIDult2226/dux-gallery)（非 Dux 官方应用）

实机：Lenovo Y900 13"（TB522FU / SM8750）· Arch Linux ARM64 · `7.4.0-rc7-tb522fu-loom10 #190` · niri `92b29e3e` + Dux Shell `d20b9a06`（2.3-beta）· 3840×2560 @120Hz 3× HiDPI · Mesa 27.0.0 · Quickshell 0.3.2。

![Y900 系统摘要 — Dux Shell 系统监视器（系统页）](assets/system-summary.png)

## 当前状态（2026-12-31 发布更新）

| 项目 | 状态 |
|---|---|
| 启动 | 解锁 BL；原厂 `boot_a` 留 Android，`boot_b` 跑 Linux；整个 `userdata` ext4 首启扩满（portable root-id 兼容 8+128/12+256/16+512） |
| 内核 | `7.4.0-rc7-tb522fu-loom10 #190`（`y900/loom10` `917c0a45`，release `y900-loom10-20261230-ipa4`）：含 DSI AHB suspend 修复、GPU EM/cooling、16 个单核 80/85°C `power_allocator` trip、相机、ath12k WoWLAN/s2idle 修复、原生手写笔/CPS8601 充电 |
| NPU / 视频 | CDSP HTP 按需启停；IRIS H.264/HEVC/VP9/AV1 硬解；20 个 CDSP 固件在 `firmware/npu/`，运行时在 `npu/` 与 `y900-device-support-20261230` |
| 桌面栈（线 B） | [`desktop-2026.12.31.1`](https://github.com/KIDult2226/desktop-env-forks/releases/tag/desktop-2026.12.31.1)（`desktop-env-forks` `main` `2b84252`）；双架构包与 `y900.db`、`stack.json` |
| 硬件与服务包 | 23 个预编译包已收齐到 [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230)（含 `y900-porting-services 1.0.0-26`、`y900-plymouth-theme 1.0.2`、PPD `0.30-15`、`v4l2loopback-y900 0.15.4-4`、`dux-camera r47`、`y900-plymouth-theme`、`scx-scheds-y900`、5 个 `droidloom-*`、`dux-handwriting`、`gaze-*`、`dux-greeter-git 2.2.0.r19.gba31180c-1`；独立 `dux-imefocus` 已由 `dux-plugin-virtualkeyboard` 内置新版取代） |
| 音频 | 六路 AW88461 + SKTune bc25 拓扑（`y900-audio-firmware 1.0.0-10`，`8efa4d5a…`）；`y900-dolby-dap 1.0.0-7`（13 份 profile、`loud` 后处理链、空闲 SIGHUP 热切，板端默认 `loud-landscape` + `post=loud`）；StockDAX 保留回退 |
| Android 应用 | [DroidLoom](https://github.com/KIDult2226/droidloom) `main` `5e7ffa9`（Monet `.path`/`.service` 防限频修复；`v0.1.0-69` 构建提交 `8eb992e3`，Mesa 26.3.3 IR3 FP32 MAD 延迟修复）；5 个扩展包已公开并实装 |
| 锁屏与 AON | Gaze 前摄刷脸（仅 Dux 锁屏，UID 1001，HWKM 封存）；AON 注视用仓库提供的机型级 SSC runtime（逐机 state 不分发） |
| 已知差异 / 待办 | TPM（SEC1）、满电 PPS 重协商根因（S7）未闭合；参考机已升 `dux-camera r47`、`gaze-y900 0.6.2-6`、`y900-porting-services 1.0.0-26`（含 `usb_input_limit()`、供电稳定性旁路与 Dux 充电上限）、`dux-greeter-git 2.2.0.r19.gba31180c-1`（上游 `master`）并修复 `droidloom-monet-overlay.path`（`0 failed units`）；独立 `dux-imefocus` 已改为 `manual` + 冲突声明，见 [RELEASES.md](docs/RELEASES.md) |

## 仓库结构

```text
.
├── README.md                 本页
├── AGENTS.md                 Agent 入口与铁律摘要
├── .agents/skills/           y900-porting 与 universal-touch-desktop 两个 harness skill
├── docs/
│   ├── Y900.md               线 A：Y900 硬件与专用软件
│   ├── UNIVERSAL.md          线 B：通用软件线
│   ├── REPRODUCE.md          最短路径复现教程（2.1–2.11）
│   ├── HARDWARE-MATRIX.md    129 项硬件与跨组件能力矩阵
│   ├── REPOS.md              子仓库默认分支、提交与例外分支
│   ├── RELEASES.md           当前发布与分发清单
│   ├── BUILD.md              维护者内核/桌面构建契约
│   ├── OTHER-DISTROS.md      更换其它发行版 / 自选 rootfs 指南（需源码自编译）
│   ├── BOARD-SELF-UPDATE.md  板端自更新入口
│   ├── BOARD-SELF-UPDATE-REQUEST.md  给板端会话的自更新请求模板
│   ├── CAMERA-IFE980-FD.md   IFE980 FD、IPE 680 与三摄 3A
│   ├── CHARGING.md           原厂充电属性、供电检测与充电上限
│   ├── DEVICE-SPECIFIC-ASSETS.md     音频/NPU 专用资产清单
│   ├── DROIDLOOM-Y900.md     DroidLoom 修改与扩展包汇总
│   ├── DUX-LENOVO-EXTRAS.md  联想附加功能插件
│   ├── ANDROID-HARDWARE-EVIDENCE.md  原厂硬件证据与跟进
│   ├── KNOWN-ISSUES.md       已知问题与规避
│   ├── RESTORE-PITFALLS.md   还原踩坑对照
│   ├── PACMAN-REPO-Y900.md   [y900] 与可选 [y900-local] 源
│   ├── PACKAGING-STANDARD.md 打包标准与铁律
│   ├── PACKAGING-MATRIX.md   仓库/应用到包映射
│   ├── PUBLIC-RELEASE-POLICY.md      公开发布策略
│   └── releases/             各版公开 release 双语说明
├── packages/                 23 个公开 Y900/服务/DroidLoom 包配方与源码
├── configs/                  脱敏配置模板（niri / dms / easyeffects / ambient / system）
├── flash/arch/               刷机套件、GPT 解析与自更新脚本
├── audio/
│   ├── firmware/             SKTune bc25 拓扑、ACF 与驱动输入
│   ├── dolby-dap/            Dolby DAP3 LADSPA 桥接与 helper 源码
│   └── loom10-stock/         StockDAX 源码（回退用）
├── firmware/npu/             20 个 CDSP（NPU）固件文件
├── npu/                      NPU 用户态脚本与 wowtype-npu 源码/补丁
├── models/                   模型归属说明（TinyCLIP 等不随本仓库分发）
├── scripts/                  install-y900-public-support.sh 与 safe_pacman_install.py
└── assets/                   截图
```

## 上游与致谢

以下仅作来源说明，复现不需要克隆或编译它们：

- 内核：`torvalds/linux`（base `93204efc`）
- 同板参考：[yeyebbc/tb522fu-debian](https://github.com/yeyebbc/tb522fu-debian)、[oxygen-pure/TB522FU-UEFI](https://github.com/oxygen-pure/TB522FU-UEFI)、[arkylin/y900-linux](https://github.com/arkylin/y900-linux)
- 桌面上游：`niri-wm/niri`、`duxlabs-dev/dux-shell`、`duxlabs-dev/dux-files`、`duxlabs-dev/dux-qml-common`、`quickshell-mirror/quickshell`、`Smithay/smithay`、`gemb0-0/Network-Indicator`
- 应用上游：`bggRGjQaUbCoE/PiliPlus`、`media-kit/media-kit`、`jswysnemc/mark-shot`、`denialwm/droidloom`、`denialwm/phonewave`、`Gloridust/WowType`

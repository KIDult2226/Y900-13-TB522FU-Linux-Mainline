# Y900 / TB522FU Linux Porting Hub

> **自建仓库（无上游 fork）** — 维护者 [KIDult2226](https://github.com/KIDult2226)
>
> **通用 / Universal**：双架构触摸桌面栈（`aarch64` / `x86_64`）与签名 pacman 源 · **Y900 / 8E（SM8750）专用**：TB522FU 内核、固件、硬件服务与刷机套件

联想 Y900 13" 平板（Lenovo TB522FU，Qualcomm SM8750 / Snapdragon 8 Elite，Adreno 830）的 Arch Linux ARM64 移植枢纽。**Release 优先，Y900 平板绝不编译。**

## 先选你的场景

| 你的场景 | 推荐入口 | 说明 |
|---|---|---|
| **全新刷入 Y900（推荐）** | [docs/FULL-ROOTFS.md](docs/FULL-ROOTFS.md) | 下载最新完整 rootfs → EDL 刷入 → USB ACM 首启建号 → 联网 `pacman -Syu`（已内置签名双源与首启信任） |
| **旧 Y900 迁移到签名 pacman 源** | [docs/pacman/MIGRATION.md](docs/pacman/MIGRATION.md) | 中英双语指南：核对公钥指纹、`dux-repo-migrate.py plan/apply/verify`，替换旧 `[y900]` |
| **已有 Y900 日常更新** | [docs/UPDATE.md](docs/UPDATE.md) | 软件包走 `pacman -Syu`；内核与 companion 走 `self-update.sh`（附板端会话请求模板） |
| **普通 `x86_64` / `aarch64` 装 Dux 桌面** | [docs/UNIVERSAL.md](docs/UNIVERSAL.md) | 启用 `[dux-x86_64]` / `[dux-aarch64]` 签名源或从源码构建；不涉及 Y900 硬件 |
| **进阶手工拼装 / 换其它发行版** | [docs/REPRODUCE.md](docs/REPRODUCE.md) | 基于 `rootfs-base` 手动组装（2.1–2.9）及切换其它发行版的底层对齐说明（§3） |
| **遇到报错 / 查已知问题与踩坑** | [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md) | `ISSUE-*`、关机/串口、`ath12k`、充电旁路、音频、相机、输入法与蓝牙排查 |

> Agent 入口：[AGENTS.md](AGENTS.md) · Y900 harness skill：[`.agents/skills/y900-porting/SKILL.md`](.agents/skills/y900-porting/SKILL.md) · 通用桌面 skill：[`.agents/skills/universal-touch-desktop/SKILL.md`](.agents/skills/universal-touch-desktop/SKILL.md)

## 当前状态与动态发布入口

![Y900 系统摘要 — Dux Shell 系统监视器（系统页）](assets/system-summary.png)

| 项目 | 入口与说明 |
|---|---|
| 完整 rootfs | [最新完整 rootfs (`releases/latest`)](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/latest) — 32 GiB ext4、1,062 个精确包、完整内核/模块/固件/校准/DroidLoom/WowType；预置 `[dux-aarch64]` + `[y900-device]` 签名源与首启信任（旧无 pacman 仓库 rootfs 已移除） |
| 内核（`main`） | [`KIDult2226/linux` `releases/latest`](https://github.com/KIDult2226/linux/releases/latest) — `7.4.0-rc7-tb522fu-loom10`（portable `boot_b`，兼容 8+128 / 12+256 / 16+512 全 SKU） |
| 通用签名 pacman 源 | [`dux-kidult226-pacman` latest](https://github.com/KIDult2226/dux-kidult226-pacman/releases/latest) — `[dux-aarch64]` / `[dux-x86_64]`（8 个桌面/触控包 + 迁移工具 + 公钥 + `.sig`） |
| Y900 设备签名 pacman 源 | [`y900-pacman` latest](https://github.com/KIDult2226/y900-pacman/releases/latest) — `[y900-device]`（18 个设备驱动/服务/扩展包 + `.sig`） |
| 硬件基础支持包（单版） | [`y900-device-support-latest`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-latest) — 单一初始硬件基础 release：25 个公开 `.pkg.tar.zst`、固件/NPU/WowType、`install-y900-public-support.sh` 与预编译 `qdl-rs-patched-linux-x86_64.tar.gz` |
| DroidLoom | [`KIDult2226/droidloom` latest](https://github.com/KIDult2226/droidloom/releases/latest) — 平板身份、微信分栏、superdrag、microG、memory-limiter 与 Mesa 修复 |
| 硬件边界 / 未闭合项 | 见 [docs/hardware/MATRIX.md](docs/hardware/MATRIX.md)（TPM/SEC1、满电 PPS 根因、部分长稳与冷启动项仍待验收） |

## 文档导航（14 篇）

- **用户指南**
  - [docs/FULL-ROOTFS.md](docs/FULL-ROOTFS.md) — 完整镜像下载、镜像准备、EDL 刷入、首启与联网更新
  - [docs/UPDATE.md](docs/UPDATE.md) — 日常 `pacman -Syu`、内核 `self-update.sh` 与请求模板
  - [docs/UNIVERSAL.md](docs/UNIVERSAL.md) — 非 Y900 设备通用触摸桌面安装与源码构建
  - [docs/REPRODUCE.md](docs/REPRODUCE.md) — 进阶手工复现（2.1–2.9、2.11）与更换其它发行版（§3）
  - [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md) — 已知问题（`ISSUE-*`）与现场还原常见坑
- **pacman 软件源**
  - [docs/pacman/MIGRATION.md](docs/pacman/MIGRATION.md) — 中英双语迁移指南（对外发布契约）
  - [docs/pacman/SIGNING.md](docs/pacman/SIGNING.md) — 双仓库架构、公钥指纹、签名策略与验收清单
- **Y900 硬件专题**
  - [docs/hardware/OVERVIEW.md](docs/hardware/OVERVIEW.md) — 硬件启用总览、联想附加功能、资产清单与原厂证据
  - [docs/hardware/MATRIX.md](docs/hardware/MATRIX.md) — 逐项实测能力矩阵
  - [docs/hardware/CHARGING.md](docs/hardware/CHARGING.md) — 原厂 ADSP 充电策略、旁路供电与 Dux 上限
  - [docs/hardware/CAMERA-IFE980-FD.md](docs/hardware/CAMERA-IFE980-FD.md) — IFE980 FD、IPE 680 与三摄 3A
  - [docs/hardware/DROIDLOOM-Y900.md](docs/hardware/DROIDLOOM-Y900.md) — DroidLoom 修改、superdrag 与扩展包
- **维护者文档**
  - [docs/maintainer/BUILD-AND-RELEASE.md](docs/maintainer/BUILD-AND-RELEASE.md) — 构建/发布铁律、打包矩阵、子仓库索引与公开发布策略
  - [docs/maintainer/FULL-ROOTFS-BUILD.md](docs/maintainer/FULL-ROOTFS-BUILD.md) — 完整 rootfs 内部 staging、隐私门禁、config-delta 与清单工具

## 仓库目录

```text
.
├── docs/              用户指南 / pacman/ / hardware/ / maintainer/（共 14 篇 + 公钥）
├── packages/          公开 Y900 硬件、服务与 DroidLoom 包配方/源码
├── configs/           脱敏配置模板（niri / dms / easyeffects / ambient / system）
├── flash/arch/        刷机套件、GPT 解析、overlay 与 board/self-update.sh
├── audio/             SKTune 拓扑、Dolby DAP3 桥接与 StockDAX 回退源码
├── firmware/          CDSP（NPU）与 rootfs 机型级固件输入
├── npu/               NPU 用户态脚本与 wowtype-npu 源码/补丁
├── scripts/           支持包安装脚本、safe_pacman_install.py、迁移工具与 full/ 构建工具
├── tests/             迁移工具与 full-rootfs 离线测试
└── assets/            截图
```

## 上游与致谢

以下仅作来源说明，复现不需要克隆或编译它们：

- 内核与同板参考：`torvalds/linux`、[yeyebbc/tb522fu-debian](https://github.com/yeyebbc/tb522fu-debian)、[oxygen-pure/TB522FU-UEFI](https://github.com/oxygen-pure/TB522FU-UEFI)、[arkylin/y900-linux](https://github.com/arkylin/y900-linux)
- 桌面与应用上游：`niri-wm/niri`、`Smithay/smithay`、`duxlabs-dev/dux-shell`、`duxlabs-dev/dux-files`、`duxlabs-dev/dux-qml-common`、`quickshell-mirror/quickshell`、`gemb0-0/Network-Indicator`、`bggRGjQaUbCoE/PiliPlus`、`media-kit/media-kit`、`jswysnemc/mark-shot`、`denialwm/droidloom`、`denialwm/phonewave`、`Gloridust/WowType`

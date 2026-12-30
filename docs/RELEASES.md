# 当前发布与分发清单

所有 release 都链接回本 hub。复现步骤见 [REPRODUCE.md](REPRODUCE.md)，打包与更新路径见 [PACKAGING-MATRIX.md](PACKAGING-MATRIX.md)，发布规则见 [PUBLIC-RELEASE-POLICY.md](PUBLIC-RELEASE-POLICY.md)。

## 2026-12-30 冻结板端与公开基线

- **内核**：[`KIDult2226/linux`](https://github.com/KIDult2226/linux) 默认分支 `y900/loom10`（`917c0a45`），冻结板端运行 `7.4.0-rc7-tb522fu-loom10 #190` / release `y900-loom10-20261230-ipa4`（DSI AHB suspend 修复、GPU `opp-microwatt`/devfreq cooling EM、16 个单核 80/85°C `power_allocator` trip）。
- **Y900 公开设备支持包**：[`y900-device-support-20261230`](https://github.com/KIDult2226/y900-porting/releases/tag/y900-device-support-20261230)（本仓库），收齐 24 个预编译 pacman 包（含 PPD `0.30-15`、`v4l2loopback-y900 0.15.4-4`、`y900-audio-firmware 1.0.0-10` bc25、`y900-dolby-dap 1.0.0-7` 13 份 profile、`y900-plymouth-theme`、`scx-scheds-y900`、5 个 `droidloom-*` 包、`dux-handwriting`、`dux-imefocus`、`gaze-*`、`tb522fu-camera-isp`、`dux-greeter`、`dux-camera r47`、`dux-lenovo-extras`）、固件/NPU runtime、`wowtype-npu` 源码与运行时、`install-y900-public-support.sh`、`safe_pacman_install.py` 和 `SHA256SUMS`。
- **桌面栈 `[y900]`**：[`desktop-env-forks`](https://github.com/KIDult2226/desktop-env-forks) `main` `fbbc79b9` / release [`desktop-2026.12.30.1`](https://github.com/KIDult2226/desktop-env-forks/releases/tag/desktop-2026.12.30.1)（`releases/latest`，双架构包 + `y900.db` + `stack.json` + `SHA256SUMS`）。`fbbc79b9` 改用上游基线加 git 提交的版本号（源码 commit 不变）。
- **DroidLoom**：[`KIDult2226/droidloom`](https://github.com/KIDult2226/droidloom) `main` `8eb992e3` / release `v0.1.0-69`（Mesa 26.3.3 IR3 A8XX FP32 MAD→ALU delay +1；开放 issue `#220` / Mesa MR `!47871`）；兼容资产 release `y900-inputflinger-20261224`、`y900-icon-mask-20261224` 保留。
- **板端与 release 的已知差异**（如实记录，未改动板端）：`dux-camera` 板端 `r46` vs release `r47`；`gaze-y900` 板端 `0.6.2-5` vs release `0.6.2-6`；`dux-imefocus` 板端未安装；`y900-porting-services 1.0.0-24` 打包产物早于源码里的 `usb_input_limit()`；`wowtype-npu` 无 `.pkg.tar.zst`（以源码+运行时 tar 分发，`build: manual`）；`droidloom-monet-overlay.path` 在板端处于 `failed`。

## 核心分发源

| 源 | 仓库 / 分支 | 内容 | 更新方式 |
|---|---|---|---|
| `y900-device-support` | [`y900-porting`](https://github.com/KIDult2226/y900-porting) `main` | 24 个预编译 Y900 包、音频/CDSP 固件、NPU 与 WowType 运行时、安装脚本、`SHA256SUMS` | 下载校验后跑 `install-y900-public-support.sh` |
| `[y900]` | [`desktop-env-forks`](https://github.com/KIDult2226/desktop-env-forks) `main` | 双架构桌面栈 7 包 + `y900.db` + `stack.json` | 手动 `build-all.yml`；板端 `Server = .../releases/latest/download` |
| [`linux`](https://github.com/KIDult2226/linux) | `y900/loom10`（默认分支） | 内核、`modules.tar.gz`、DTB、portable `boot_b`、userspace tar、companion、`SHA256SUMS` | `loom10-build.yml`（或主机回退 `publish-host-kernel-release.sh`）；板端 `self-update.sh` |
| `[y900-local]`（可选 staging） | 私有 `y900-local-pkgs` `main` | 闭源第三方 repack（WPS/ToDesk 等）与开发 staging | `build-local.yml`（GitHub-hosted `ubuntu-24.04-arm`）→ `sync_release_repo.py` |

## 其它公开仓库 release

| 仓库 | Release | 资产 / 说明 |
|---|---|---|
| [dux-gallery](https://github.com/KIDult2226/dux-gallery/releases/tag/dux-wayland-v0.1.2) | `dux-wayland-v0.1.2` | `aarch64`/`x86_64` 包与源码包；模型在同仓库 `dux-gallery-models-v1`（`65243a95…`） |
| [PiliPlus](https://github.com/KIDult2226/PiliPlus/releases) | 最新 release（如 `v2.2.2+5826-arm64`） | Linux Wayland + 硬解，以 Releases 页面实际资产为准 |
| [mark-shot](https://github.com/KIDult2226/mark-shot/releases/tag/dux-v0.2.9-3) | `dux-v0.2.9-3` | `mark-shot-dux-0.2.9-linux-{aarch64,x86_64}.tar.gz`、`SHA256SUMS` |
| [mpv-dux-y900](https://github.com/KIDult2226/mpv-dux-y900/releases/tag/y900-20261218) | `y900-20261218` | Dux/Material 3 mpv 配置与面板 LUT/HDR |
| [kitty](https://github.com/KIDult2226/kitty/releases/tag/y900-20261223) | `y900-20261223` | Wayland CSD 标题栏触控标签页（`0.51.1-4`） |
| [Network-Indicator](https://github.com/KIDult2226/Network-Indicator/releases/tag/y900-20261218-r2) | `y900-20261218-r2` | DMS 网络插件包 |
| [dux-camera](https://github.com/KIDult2226/dux-camera) | `main` `8cf420e4`（已公开） | 预编译包在 `y900-device-support-20261230` |
| [dux-lenovo-extras](https://github.com/KIDult2226/dux-lenovo-extras) | `main` `7a976af9` | 预编译包在 `y900-device-support-20261230`；也可用 `install.sh --system` |
| [gnome-clocks](https://github.com/KIDult2226/gnome-clocks) | `master` `70d24ffa` | 源码构建（节假日跳过 + RTC 唤醒） |
| [xwayland-satellite](https://github.com/KIDult2226/xwayland-satellite) | `main` `aeaaeb13` | 源码构建（XDND 拖放桥） |
| [media-kit](https://github.com/KIDult2226/media-kit) | `main` `a1f45526` | 已被 PiliPlus `main` 引用 |
| [droidloom](https://github.com/KIDult2226/droidloom/releases/tag/v0.1.0-69) | `v0.1.0-69` | `base.json`、`droidloom-{image,runtime}-0.1.0-69-aarch64.pkg.tar.zst`、`SHA256SUMS` |

## 校验与发布约定

- 所有 release 资产先过 `sha256sum -c SHA256SUMS` 再安装；release notes 保持中英双语。
- `self-update.sh --plan` 自动挑选最新完整内核 release；若 GitHub-hosted 无法编译内核，工作站交叉编译校验后用 `flash/arch/board/publish-host-kernel-release.sh` 发布同契约完整 release。
- AUR 配方位于 [`desktop-env-forks/aur/`](https://github.com/KIDult2226/desktop-env-forks/tree/main/aur)，尚未推送 AUR。

# 当前发布与分发清单

所有 release 都链接回本 hub。复现步骤见 [REPRODUCE.md](REPRODUCE.md)，打包与更新路径见 [PACKAGING-MATRIX.md](PACKAGING-MATRIX.md)，发布规则见 [PUBLIC-RELEASE-POLICY.md](PUBLIC-RELEASE-POLICY.md)。

## 2027-01-01 里程碑与最新正式发布

所有下载入口指向各仓库的最新或按前缀筛选的 Releases 页面，不在文档中固化某个具体资产文件名。

- **完整 rootfs**：[完整 rootfs Releases](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases?q=rootfs)。以平板 2027-01-01 冻结状态为蓝本：32 GiB ext4、1,062 个精确软件包、内核 `7.4.0-rc7-tb522fu-loom10`、完整运行模块/固件/校准、DroidLoom v75 与 WowType 模型；首次启动通过 USB ACM 串口创建管理员。
- **内核**：[`KIDult2226/linux`](https://github.com/KIDult2226/linux) 的 [最新内核 release](https://github.com/KIDult2226/linux/releases/latest)（`main` `7ef46c23`，冻结版本 `7.4.0-rc7-tb522fu-loom10`）。
- **Y900 公开设备支持包**：[最新设备支持 release](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/latest)（本仓库），含精确版本的公开硬件、服务、桌面适配、DroidLoom 扩展和安装脚本；以 release 内 `SHA256SUMS` 为准。
- **桌面栈 `[y900]`**：[`desktop-env-forks`](https://github.com/KIDult2226/desktop-env-forks) 的 [最新桌面 release](https://github.com/KIDult2226/desktop-env-forks/releases/latest)，提供 `aarch64`/`x86_64` 包、`y900.db`、`stack.json` 与 `SHA256SUMS`。
- **DroidLoom**：[`KIDult2226/droidloom`](https://github.com/KIDult2226/droidloom) 的 [最新正式 release](https://github.com/KIDult2226/droidloom/releases/latest)（当前里程碑 `v0.1.0-75`）：base、runtime、image、GUI、microG 与 Y900 扩展包。
- **私有本地包仓库**：[`KIDult2226/y900-local-pkgs`](https://github.com/KIDult2226/y900-local-pkgs) 的 [最新里程碑 release](https://github.com/KIDult2226/y900-local-pkgs/releases/latest)（私有仓库），作为完整冻结包集合的归档与构建素材。

## 核心分发源

| 源 | 仓库 / 分支 | 内容 | 更新方式 |
|---|---|---|---|
| `y900-device-support` | [`y900-porting`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline) `main` | 公开 Y900 硬件/服务/扩展包、固件与运行时、安装脚本与 `SHA256SUMS` | [最新设备支持 release](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/latest)，下载校验后跑 `install-y900-public-support.sh` |
| `y900-local` 里程碑 | 私有 `y900-local-pkgs` `main` | [最新私有里程碑 release](https://github.com/KIDult2226/y900-local-pkgs/releases/latest)：冻结本地包、桌面包与仓库索引归档 | 仅维护者同步与发布，不配置为板端生产升级源 |
| `[y900]` | [`desktop-env-forks`](https://github.com/KIDult2226/desktop-env-forks) `main` | 双架构桌面栈 7 包 + `y900.db` + `stack.json` | 手动 `build-all.yml`；板端 `Server = .../releases/latest/download` |
| [`linux`](https://github.com/KIDult2226/linux) | `y900/loom10`（默认分支） | 内核、`modules.tar.gz`、DTB、portable `boot_b`、userspace tar、companion、`SHA256SUMS` | `loom10-build.yml`（或主机回退 `publish-host-kernel-release.sh`）；板端 `self-update.sh` |
| `[y900-local]`（可选 staging） | 私有 `y900-local-pkgs` `main` | 闭源第三方 repack（WPS/ToDesk 等）与开发 staging | `build-local.yml`（GitHub-hosted `ubuntu-24.04-arm`）→ `sync_release_repo.py` |

## 其它公开仓库 release

| 仓库 | Release | 资产 / 说明 |
|---|---|---|
| [dux-gallery](https://github.com/KIDult2226/dux-gallery/releases/latest) | `dux-wayland-v0.1.2` | `aarch64`/`x86_64` 包与源码包；模型在同仓库 `dux-gallery-models-v1`（`65243a95…`） |
| [PiliPlus](https://github.com/KIDult2226/PiliPlus/releases) | 最新 release（如 `v2.2.2+5826-arm64`） | Linux Wayland + 硬解，以 Releases 页面实际资产为准 |
| [mark-shot](https://github.com/KIDult2226/mark-shot/releases/latest) | `dux-v0.2.9-3` | `mark-shot-dux-0.2.9-linux-{aarch64,x86_64}.tar.gz`、`SHA256SUMS` |
| [mpv-dux-y900](https://github.com/KIDult2226/mpv-dux-y900/releases/latest) | `y900-20261218` | Dux/Material 3 mpv 配置与面板 LUT/HDR |
| [kitty](https://github.com/KIDult2226/kitty/releases/latest) | `y900-20261223` | Wayland CSD 标题栏触控标签页（`0.51.1-4`） |
| [Network-Indicator](https://github.com/KIDult2226/Network-Indicator/releases/latest) | `y900-20261218-r2` | DMS 网络插件包 |
| [dux-camera](https://github.com/KIDult2226/dux-camera) | `main` `8cf420e4`（已公开） | 预编译包在 `最新设备支持 release` |
| [dux-lenovo-extras](https://github.com/KIDult2226/dux-lenovo-extras) | `main` `7a976af9` | 预编译包在 `最新设备支持 release`；也可用 `install.sh --system` |
| [gnome-clocks](https://github.com/KIDult2226/gnome-clocks) | `master` `70d24ffa` | 源码构建（节假日跳过 + RTC 唤醒） |
| [xwayland-satellite](https://github.com/KIDult2226/xwayland-satellite) | `main` `aeaaeb13` | 源码构建（XDND 拖放桥） |
| [media-kit](https://github.com/KIDult2226/media-kit) | `main` `a1f45526` | 已被 PiliPlus `main` 引用 |
| [droidloom](https://github.com/KIDult2226/droidloom/releases/latest) | `v0.1.0-75` | `base.json`、DroidLoom 软件包与 `SHA256SUMS`（以最新 release 页面为准） |

## 校验与发布约定

- 所有 release 资产先过 `sha256sum -c SHA256SUMS` 再安装；release notes 保持中英双语。
- `self-update.sh --plan` 自动挑选最新完整内核 release；若 GitHub-hosted 无法编译内核，工作站交叉编译校验后用 `flash/arch/board/publish-host-kernel-release.sh` 发布同契约完整 release。
- AUR 配方位于 [`desktop-env-forks/aur/`](https://github.com/KIDult2226/desktop-env-forks/tree/main/aur)，尚未推送 AUR。

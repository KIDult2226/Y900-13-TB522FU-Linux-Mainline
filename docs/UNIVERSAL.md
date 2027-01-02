# Universal 线：通用软件（可装到任意机器）

[返回 Hub](../README.md) · [Y900 线](Y900.md) · [子仓库索引](REPOS.md) · [复现教程](REPRODUCE.md)

> **非 Y900 设备或其它 harness 接手？** 先读 [`.agents/skills/universal-touch-desktop/SKILL.md`](../.agents/skills/universal-touch-desktop/SKILL.md)：含 `aarch64` / `x86_64` 的 release 核对、Arch 安装、源码编译顺序、触控配置与回退，不涉及 Y900 内核、固件或刷机。

这条线只放不绑定 Y900 硬件的软件改动：niri / Smithay 触控与 HDR、Dux Shell / Files / 共享 QML / 运行时、Dux 插件及桌面应用。所有 fork 均已合入各自的默认分支（完整清单与例外分支见 [REPOS.md](REPOS.md)），桌面栈 pin 源在 [`desktop-env-forks/stacks/desktop.json`](https://github.com/KIDult2226/desktop-env-forks/blob/main/stacks/desktop.json)（`main` `2b84252`）。

## 仓库与改动（2026-12-31 更新）

| 仓库 | 默认分支 / 提交 | 通用改动 | 装到其它机器 |
|---|---|---|---|
| [niri](https://github.com/KIDult2226/niri) | `main` `92b29e3e` | 触摸手势与取消、OpenMorph/Genie、原生最小化、整屏与锁屏旋转、HDR/10-bit SDR、text-input-v3 重触、触摸 DnD、`touch-resize-handles`、`scroll-column-*`；DSI handoff 仅在 `lenovo,y900` 生效 | 装 `niri-dux-touch` 或 `cargo build --release`（依赖 Smithay fork） |
| [smithay](https://github.com/KIDult2226/smithay) | `main` `54dd5a29` | 嵌套输出触控坐标、截图旧帧防护、HDR 状态、text-input 几何、`libdisplay-info 0.4` | 作为 niri 依赖 pin |
| [DankMaterialShell](https://github.com/KIDult2226/DankMaterialShell) | `main` `d20b9a06` | Dux Shell 2.3-beta：Dock/托盘触控、启动动画、手势设置、锁屏（Gaze 可选、竖屏时钟）、ICC/色温/3D LUT、Fcitx5 候选、拼音排序、Wi-Fi QR capability、多显示器抽屉焦点修复 | 装 `dux-shell-touch` 或源码构建 |
| [dux-files](https://github.com/KIDult2226/dux-files) | `main` `305119aa` | 触摸/鼠标统一选择与滚动、双指菜单、触摸选择栏、中文、QML CI、中转站拖拽 | 装 `dux-files-touch` |
| [dux-qml-common](https://github.com/KIDult2226/dux-qml-common) | `main` `8ce0ac1`（栈 pin `8ce0ac1`） | 共享 QML 文件浏览器选择、StateLayer 拖拽、Flickable 接管、中文 | 子模块 pin |
| [dux-qt-runtime](https://github.com/KIDult2226/dux-qt-runtime) | `main` `ca06094`（栈 pin `2075c2b1`） | 内嵌 Qt/Quickshell 运行时（`libdux-qt-runtime`）、图标主题索引修复；`main` 已合入 HDR FP16 表面改动 | 装 `dux-qt-runtime-git` |
| [dux-zones](https://github.com/KIDult2226/dux-zones) | `main` `07d805e8`（栈 pin `8c16a423`） | niri 比例窗口分区、跨输出拖动预览、取消清理、指向门控 | 装 `dux-plugin-zones` 或复制到 `~/.config/dms/plugins/duxZones` |
| [dux-virtualkeyboard](https://github.com/KIDult2226/dux-virtualkeyboard) | `main` `b4a8e78b` | 停靠/悬浮键盘、分离数字行、拖拽缩放、5 页符号、Fcitx5 候选、实体键盘识别、空格滑移光标、隐藏后重开修复 | 装 `dux-plugin-virtualkeyboard` |
| [dux-transfer-shelf](https://github.com/KIDult2226/dux-transfer-shelf) | `main` `5765f4c` | 剪贴板浮动侧栏/中转站：置顶/搜索、拖出与接收 MIME、贴边 peek | `git clone` 到 `~/.config/dms/plugins/transferShelf` |
| [dms-wifi-qr-scanner](https://github.com/KIDult2226/dms-wifi-qr-scanner) | `main` `a554f997` | DMS 网络面板二维码扫描插件 | 复制到 `~/.config/dms/plugins/wifiQRScanner`（需 DMS capability patch） |
| [Network-Indicator](https://github.com/KIDult2226/Network-Indicator) | `main` `8b083d69` | 进程网速卡片、排序按钮、1.2 秒轮询、汉化、宽度模式 | 复制到 DMS plugins |
| [quickshell](https://github.com/KIDult2226/quickshell) | `main` `3ca5acc0` | 旧 ClavisShell 1.x 窗口预览缓存归档 | Dux 2.x 改用上游 `quickshell-mirror/quickshell` `9b0f339b`，不要用本旧 fork |
| [mark-shot](https://github.com/KIDult2226/mark-shot) | `main` `fed61889` | Wayland 全触摸截图/钉图/OCR、快速拖拽、matugen 主题 | release `dux-v0.2.9-3`（双架构）或源码构建 |
| [PiliPlus](https://github.com/KIDult2226/PiliPlus) | `main` `9e5241d9` | Linux x86_64/ARM64、纯 Wayland、硬解、触摸手势；已改指 `media-kit` `main` | 见 [Releases](https://github.com/KIDult2226/PiliPlus/releases) |
| [media-kit](https://github.com/KIDult2226/media-kit) | `main` `a1f45526` | 已合并原 `linux-egl-fix`（`media_kit_video` 1.2.5 树与隔离 EGL direct-context 渲染） | 由 PiliPlus 按 `main` 拉取 |
| [mpv-dux-y900](https://github.com/KIDult2226/mpv-dux-y900) | `main` `e8151f55` | Dux/Material 3 OSD、触控手势、歌词/音轨/字幕菜单 | release `y900-20261218` |
| [kitty](https://github.com/KIDult2226/kitty) | `master` `9c9d92e3` | Wayland CSD 标题栏触控标签页（已合入原 `y900/titlebar-tabs`） | release `y900-20261223` 或源码构建 |
| [gnome-clocks](https://github.com/KIDult2226/gnome-clocks) | `master` `70d24ffa` | 法定节假日跳过（2025–2027）；Y900 可选 `s2idle` RTC 唤醒 | 从 `master` 构建 |
| [xwayland-satellite](https://github.com/KIDult2226/xwayland-satellite) | `main` `aeaaeb13` | X11↔Wayland XDND 拖放桥、INCR 完成、取消清理、UTF-8 别名 | `cargo build --release --features systemd` |
| [dux-gallery](https://github.com/KIDult2226/dux-gallery) | `master`（以 release 为准） | 触控相册、NPU→GPU→CPU 识图设备选择、按需 HDR、中英文 UI；`.gitmodules` 已改指 `dux-qt-runtime` `main` | 最新正式 release（当前 `dux-wayland-v0.1.3`，双架构）；已进入签名 `[dux-aarch64]`/`[dux-x86_64]` |
| [canvas_danmaku](https://github.com/KIDult2226/canvas_danmaku) | `main` `33964f3d` | 60fps 弹幕渲染；保留 `y900-60fps`（开放 PR `#21`） | 作为 Flutter/Dart 依赖 |
| [video-touch-enhancer-dux](https://github.com/KIDult2226/video-touch-enhancer-dux) | `master` `bc1b6763` | 视频触控增强 | 按仓库 README 安装 |
| [packageinstaller](https://github.com/KIDult2226/packageinstaller) | `develop` `b8bb3a3a` | Package Installer ARM64/触控适配 | 源码构建 |
| [DroidLoom](https://github.com/KIDult2226/droidloom) | `main` `5e7ffa9`（release `v0.1.0-75` 构建提交 `8eb992e3`） | 通用部分：hwrng、返回键/标题栏 hit-box、触摸路由、10-bit 格式、HDR 能力上报 | 上游 `denialwm/droidloom`；Y900 扩展见 [DROIDLOOM-Y900.md](DROIDLOOM-Y900.md) |
| [desktop-env-forks](https://github.com/KIDult2226/desktop-env-forks) | `main` `2b84252` | 双架构 PKGBUILD、Actions 构建、AUR 配方 | 生产 Release 经 `dux-kidult226-pacman/snapshot-sources.json` 进入签名 `[dux-aarch64]`/`[dux-x86_64]`；也可从 release 下载或使用 `aur/` |
| [linux](https://github.com/KIDult2226/linux) | `y900/loom10` `917c0a45` | 可单独 cherry-pick 的通用改动：Linux 7.4、Rust binder PID-ns freezer、ZRAM/UCLAMP/MGLRU | 从对应 commit 提取补丁 |

## 在其它机器上安装

### 1. Arch Linux（`x86_64` 或 `aarch64`）

推荐使用签名通用源：x86_64 启用 `[dux-x86_64]`，aarch64 启用 `[dux-aarch64]`。新安装直接使用已预置源与首启公钥信任的新 rootfs；已有系统按 [pacman/MIGRATION.md](pacman/MIGRATION.md) 用 `dux-repo-migrate.py` 迁移（仅切源，不升级包）。配置与公钥指纹见 [PACMAN-REPO-Y900.md](PACMAN-REPO-Y900.md)。

```bash
sudo pacman -Sy
sudo pacman -S --needed niri-dux-touch dux-shell-touch dux-files-touch \
  dux-qt-runtime-git quickshell-git dux-plugin-zones \
  dux-plugin-virtualkeyboard dux-gallery
```

也可从生产仓 [`desktop-env-forks` Releases](https://github.com/KIDult2226/desktop-env-forks/releases) 与 [`dux-gallery` Releases](https://github.com/KIDult2226/dux-gallery/releases) 下载同架构整套包作回退；核对 `SHA256SUMS`/`stack.json`，不要混装不同 release 或不同架构。注意生产 Release 不会自动进入 pacman 源：维护者需固定 `snapshot-sources.json` 后手动触发 `publish-snapshot.yml`。

### 2. 其它发行版 / 从源码

若要在 Y900（TB522FU）上拉取并更换其它发行版 rootfs，本项目不提供非 Arch 二进制包，需用本仓库及子仓库源码自行编译打包；底层接口与对齐要求见 [OTHER-DISTROS.md](OTHER-DISTROS.md)。

依赖：Rust + Cargo、Qt 6.7+（Arch 实测 6.12）、Go、Wayland 协议开发包、`libdisplay-info`、CMake/Ninja、Fcitx5。按以下顺序构建 `stacks/desktop.json` 对应 commit：

1. [smithay](https://github.com/KIDult2226/smithay) `54dd5a29` → [niri](https://github.com/KIDult2226/niri) `92b29e3e`；
2. [dux-qt-runtime](https://github.com/KIDult2226/dux-qt-runtime) `2075c2b1`（或 `main` `ad111ecd`）与上游 [quickshell](https://github.com/quickshell-mirror/quickshell) `9b0f339b`；
3. [DankMaterialShell](https://github.com/KIDult2226/DankMaterialShell) `d20b9a06` 与 [dux-files](https://github.com/KIDult2226/dux-files) `305119aa`（搭配 [dux-qml-common](https://github.com/KIDult2226/dux-qml-common)）；
4. Dux 插件：`dux-zones`、`dux-virtualkeyboard`、`dux-transfer-shelf`（可选 `Network-Indicator`、`dms-wifi-qr-scanner`）；
5. 配置里开启 `layout { touch-resize-handles }` 和所需触控手势，不要照搬 Y900 的 `DSI-1` 输出、磁吸键盘和 `tb522fu-*` 绑定。

## 验证

- niri / smithay：跑 `cargo test` 和 `niri validate`。
- Dux 插件：跑各自的 `tests/*.test.mjs` 或 `tests/tst_*.qml`。
- 通用线通过不代表 Y900 外设在其他机器上可用，硬件边界见 [HARDWARE-MATRIX.md](HARDWARE-MATRIX.md)。

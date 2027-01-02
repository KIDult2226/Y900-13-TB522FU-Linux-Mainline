# Universal 线：通用软件（可装到任意机器）

[返回 Hub](../README.md) · [Y900 硬件总览](hardware/OVERVIEW.md) · [复现教程](REPRODUCE.md) · [子仓库与发布](maintainer/BUILD-AND-RELEASE.md)

> **非 Y900 设备或其它 harness 接手？** 先读 [`.agents/skills/universal-touch-desktop/SKILL.md`](../.agents/skills/universal-touch-desktop/SKILL.md)：含 `aarch64` / `x86_64` 的签名源安装、Release 核对、源码编译顺序、触控配置与回退，不涉及 Y900 内核、固件或刷机。

这条线只放不绑定 Y900 硬件的软件改动：niri / Smithay 触控与 HDR、Dux Shell / Files / 共享 QML / 运行时、Dux 插件及桌面应用。完整子仓库默认分支、HEAD 与发布映射见 [maintainer/BUILD-AND-RELEASE.md](maintainer/BUILD-AND-RELEASE.md)；桌面栈 pin 源在 [`desktop-env-forks/stacks/desktop.json`](https://github.com/KIDult2226/desktop-env-forks/blob/main/stacks/desktop.json)。

## 1. Arch Linux（`x86_64` 或 `aarch64`）签名源安装（推荐）

通用签名源由 [`KIDult2226/dux-kidult226-pacman`](https://github.com/KIDult2226/dux-kidult226-pacman) 发布（`latest` 快照同时承载双架构数据库与包）：`x86_64` 启用 `[dux-x86_64]`，`aarch64` 启用 `[dux-aarch64]`。

- 新安装直接使用已预置源与首启公钥信任的新 rootfs；
- 已有系统按中英双语 [pacman/MIGRATION.md](pacman/MIGRATION.md) 使用 `dux-repo-migrate.py` 迁移（仅切源，不升级包）；
- 公钥指纹、签名策略与验收记录见 [pacman/SIGNING.md](pacman/SIGNING.md)。

启用源后执行：

```bash
sudo pacman -Sy
sudo pacman -S --needed niri-dux-touch dux-shell-touch dux-files-touch \
  dux-qt-runtime-git quickshell-git dux-plugin-zones \
  dux-plugin-virtualkeyboard dux-gallery
```

> `dux-gallery` 的 AI 识图模型单独托管在 `dux-gallery-models-v1` Release，未随包内嵌。

### 1.1 装完包后怎么启动桌面（最小触控配置）

1. **不要**直接照搬 Y900 的 `configs/y900/niri/`（里面的 `DSI-1`、`tb522fu-*` 按键绑定只适用于 Y900）。在 `~/.config/niri/config.kdl` 中加入通用触控配置即可：

   ```kdl
   layout {
       touch-resize-handles   // 触屏可拖边角调整窗口大小
   }
   gestures {
       touchscreen-edge-zone-width 13
       touchscreen-swipe {
           fingers 3
           horizontal-swipe "resize-column"
       }
   }
   ```

2. 校验配置并启用 Dux Shell 服务（用普通桌面用户执行，不要用 root）：

   ```bash
   niri validate -c ~/.config/niri/config.kdl
   systemctl --user enable dms.service
   ```

3. 启动会话：先停用其它冲突的 bar/锁屏/shell，再从显示管理器选择 `niri` 会话，或在 TTY 执行 `niri-session`（建议首次先在现有桌面用嵌套窗口测试，保留原桌面作为回退）。更多触控手势与插件细节见 [`.agents/skills/universal-touch-desktop/SKILL.md`](../.agents/skills/universal-touch-desktop/SKILL.md)。

也可从生产仓 [`desktop-env-forks` Releases](https://github.com/KIDult2226/desktop-env-forks/releases) 与 [`dux-gallery` Releases](https://github.com/KIDult2226/dux-gallery/releases) 下载同架构整套包作回退；务必核对 `SHA256SUMS`/`stack.json`，不要混装不同 release 或不同架构。生产仓新构建不会自动回流到 pacman 源：维护者需更新 `snapshot-sources.json` 并手动触发 `publish-snapshot.yml`。

## 2. 主要组件速览

| 仓库 | 包名 / 用途 | 说明 |
|---|---|---|
| [niri](https://github.com/KIDult2226/niri) + [smithay](https://github.com/KIDult2226/smithay) | `niri-dux-touch` | 触摸手势与取消、OpenMorph/Genie、原生最小化、整屏与锁屏旋转、HDR/10-bit SDR、角抓柄（DSI handoff 仅在 `lenovo,y900` 生效） |
| [DankMaterialShell](https://github.com/KIDult2226/DankMaterialShell) | `dux-shell-touch` | Dux Shell 2.3-beta：Dock/托盘触控、启动动画、手势、锁屏、ICC/3D LUT、Fcitx5 候选、拼音排序、Wi-Fi QR capability |
| [dux-files](https://github.com/KIDult2226/dux-files) + [dux-qml-common](https://github.com/KIDult2226/dux-qml-common) | `dux-files-touch` | 触摸/鼠标统一选择与滚动、双指菜单、中转站拖拽、中文 |
| [dux-qt-runtime](https://github.com/KIDult2226/dux-qt-runtime) + 上游 `quickshell` | `dux-qt-runtime-git` / `quickshell-git` | 内嵌 Qt/Quickshell 运行时与图标主题修复（旧 `KIDult2226/quickshell` 仅留作 1.x 归档） |
| [dux-zones](https://github.com/KIDult2226/dux-zones) / [dux-virtualkeyboard](https://github.com/KIDult2226/dux-virtualkeyboard) | `dux-plugin-zones` / `dux-plugin-virtualkeyboard` | niri 比例窗口分区、停靠/悬浮软键盘与 Fcitx5 候选 |
| [dux-gallery](https://github.com/KIDult2226/dux-gallery) | `dux-gallery` | 触控相册、NPU→GPU→CPU 识图、按需 HDR、中英文 UI（非 Dux 官方应用） |
| [dux-transfer-shelf](https://github.com/KIDult2226/dux-transfer-shelf) / [dms-wifi-qr-scanner](https://github.com/KIDult2226/dms-wifi-qr-scanner) / [Network-Indicator](https://github.com/KIDult2226/Network-Indicator) | DMS 插件 | 中转站、Wi-Fi 二维码扫描、进程网速卡片 |
| [mark-shot](https://github.com/KIDult2226/mark-shot) / [PiliPlus](https://github.com/KIDult2226/PiliPlus) / [mpv-dux-y900](https://github.com/KIDult2226/mpv-dux-y900) / [kitty](https://github.com/KIDult2226/kitty) / [gnome-clocks](https://github.com/KIDult2226/gnome-clocks) / [xwayland-satellite](https://github.com/KIDult2226/xwayland-satellite) | 独立桌面应用 | 截图 OCR、硬解 B 站客户端、触控 mpv、CSD 标签页 kitty、节假日闹钟、XDND 拖放桥 |
| [DroidLoom](https://github.com/KIDult2226/droidloom) | 通用补丁 | hwrng、返回键/标题栏 hit-box、触摸路由、10-bit/HDR 上报（Y900 扩展见 [hardware/DROIDLOOM-Y900.md](hardware/DROIDLOOM-Y900.md)） |

## 3. 其它发行版 / 从源码构建

若要在 Y900 上换用其它发行版 rootfs，本项目不提供非 Arch 二进制包，底层接口对齐要求见 [REPRODUCE.md §3](REPRODUCE.md#3-更换其它发行版--自选-rootfs)。

依赖：Rust + Cargo、Qt 6.7+（Arch 实测 6.12）、Go、Wayland 协议开发包、`libdisplay-info`、CMake/Ninja、Fcitx5。按 `desktop-env-forks/stacks/desktop.json` 对应 commit 顺序构建：

1. `smithay` → `niri`；
2. `dux-qt-runtime` 与上游 `quickshell-mirror/quickshell`；
3. `DankMaterialShell` 与 `dux-files`（搭配 `dux-qml-common`）；
4. Dux 插件：`dux-zones`、`dux-virtualkeyboard`、`dux-transfer-shelf`（可选 `Network-Indicator`、`dms-wifi-qr-scanner`）；
5. 配置里开启 `layout { touch-resize-handles }` 和所需触控手势，不要照搬 Y900 的 `DSI-1` 输出、磁吸键盘和 `tb522fu-*` 绑定。

## 4. 验证

- niri / smithay：`cargo test` 与 `niri validate`；
- Dux 插件：各自仓库的 `tests/*.test.mjs` 或 `tests/tst_*.qml`；
- 通用线通过不代表 Y900 外设在其他机器上可用，硬件边界见 [hardware/MATRIX.md](hardware/MATRIX.md)。

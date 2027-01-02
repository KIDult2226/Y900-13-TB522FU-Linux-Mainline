# 子仓库与修改索引

账号：[`KIDult2226`](https://github.com/KIDult2226)。每个子仓库的 README 顶部都分列 **通用（Universal）** 与 **Y900 / 8E（SM8750）专用** 改动。

2026-12-30 已把涉及 Y900 冻结板端的所有改动合入各仓库默认分支并清理 60 条历史分支。当前默认分支绝大多数为 `main`，例外是 `linux`（`y900/loom10`）、`kitty` / `gnome-clocks` / `dux-gallery` / `video-touch-enhancer-dux`（`master`）以及 `packageinstaller`（`develop`）。

另外保留了 **3 条被外部开放 PR / issue 直接引用的分支**，不要静默删除：
- `KIDult2226/canvas_danmaku:y900-60fps`（开放 PR [`bggRGjQaUbCoE/canvas_danmaku#21`](https://github.com/bggRGjQaUbCoE/canvas_danmaku/pull/21) 的 head 分支）
- `KIDult2226/droidloom:y900/ir3-a8xx-mad-f32` 与 `dl8-assets`（开放 issue [`denialwm/droidloom#220`](https://github.com/denialwm/droidloom/issues/220) 直接引用）

桌面栈 pin 源在 [`desktop-env-forks/stacks/desktop.json`](https://github.com/KIDult2226/desktop-env-forks/blob/main/stacks/desktop.json)（`main` `2b84252`）；仓库与包名的对应关系见 [PACKAGING-MATRIX.md](PACKAGING-MATRIX.md)。

## 线 A · Y900 专用仓库

| 仓库 | 上游 / 类型 | 默认分支 / 提交 | 作用 |
|---|---|---|---|
| [linux](https://github.com/KIDult2226/linux) | fork `torvalds/linux` | `y900/loom10`（`917c0a45`） | Linux 7.4 + TB522FU DT/overlay、Adreno A8xx、NT36536 面板/触控、qcom_battmgr、音频 1023/aw88461-group、相机 OV13B10/GT9772B/SC820ACS、ath12k WoWLAN/s2idle 修复、手写笔/CPS8601 充电/UPower、DSI AHB suspend 修复、GPU EM/cooling 与单核 80/85°C `power_allocator`、IRIS/Gaze/AON/SD/QUP/NPU CDSP |
| [dux-lenovo-extras](https://github.com/KIDult2226/dux-lenovo-extras) | 自建 Dux 插件 | `main`（`7a976af9`） | 键盘 RGB/灯效/速度、AW22127 灯环、PM8550 五档手电筒、原厂 AON 注视不息屏、`power/` 电源策略 |
| [droidloom](https://github.com/KIDult2226/droidloom) | fork `denialwm/droidloom` | `main`（`8eb992e3`） | 通用：hwrng、返回键/标题栏 hit-box、触摸路由、10-bit 格式；Y900：tablet 身份/400 dpi/Activity Embedding、微信分栏、Monet、superdrag/UTF-8 剪贴板、自适应 PSI memory-pressure、Mesa 26.3.3 IR3 A8XX FP32 MAD 延迟修复（`v0.1.0-75`） |
| [dux-camera](https://github.com/KIDult2226/dux-camera) | 自建（已公开） | `main`（`8cf420e4`） | Dux 原生 Y900 相机：异步 broker、Iris 硬件录像、qcom-jenc、FD/IPE/Braun hook、Meishe NV21 4 字节宽度补齐防御（r47）；预编译包随 `最新设备支持 release` 发布 |
| [y900-porting](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline) | 自建 hub（本仓库） | `main` | 文档、硬件矩阵、`configs/y900/` 模板、`flash/arch/` 刷机与自更新套件、23 个公开硬件/服务包配方（`packages/`）、`audio/dolby-dap/`、`audio/firmware/`、`firmware/npu/`、`npu/` |
| `y900-local-pkgs`（私有） | 自建 staging | `main`（`05cdc021`） | `inventory.json`、闭源第三方 repack（WPS/ToDesk 等）、`build-local.yml`；公开安装不再依赖它 |
| [desktop-env-forks](https://github.com/KIDult2226/desktop-env-forks) | 自建构建/源仓库 | `main`（`2b84252`） | 桌面栈 `stacks/desktop.json`、双架构 PKGBUILD、`build-all.yml`、AUR 配方；Release 经 `dux-kidult226-pacman/snapshot-sources.json` 进入签名 `[dux-aarch64]`/`[dux-x86_64]` 快照 |

## 线 B · Universal 通用仓库

| 仓库 | 上游 / 类型 | 默认分支 / 提交 | 通用修改 |
|---|---|---|---|
| [niri](https://github.com/KIDult2226/niri) | fork `niri-wm/niri` | `main`（`92b29e3e`） | 触控手势/取消/DnD、OpenMorph/Genie、最小化、整屏与锁屏旋转、HDR/10-bit SDR、text-input-v3 重触、角抓柄、`scroll-column-*`；DSI handoff 仅在 `lenovo,y900` 生效 |
| [smithay](https://github.com/KIDult2226/smithay) | fork `Smithay/smithay` | `main`（`54dd5a29`） | 嵌套输出触控坐标、截图旧帧防护、HDR 状态、text-input 几何、`libdisplay-info 0.4` |
| [DankMaterialShell](https://github.com/KIDult2226/DankMaterialShell) | fork `duxlabs-dev/dux-shell` | `main`（`d20b9a06`） | Dux Shell 2.3-beta：Dock/托盘触控、启动动画、手势、锁屏（Gaze 可选、竖屏时钟）、ICC/色温/3D LUT、Fcitx5 候选、拼音排序、Wi-Fi QR capability、多显示器抽屉键盘焦点修复 |
| [dux-files](https://github.com/KIDult2226/dux-files) | fork `duxlabs-dev/dux-files` | `main`（`305119aa`） | 触摸/鼠标统一选择与滚动、双指菜单、触摸选择栏、中文、QML CI、拖拽/中转站 |
| [dux-qml-common](https://github.com/KIDult2226/dux-qml-common) | fork `duxlabs-dev/dux-qml-common` | `main`（`dbb2d971`） | 共享 QML 文件浏览器选择、StateLayer 拖拽、Flickable 接管、中文 |
| [dux-qt-runtime](https://github.com/KIDult2226/dux-qt-runtime) | fork `duxlabs-dev/dux-qt-runtime` | `main`（`ca06094`） | 内嵌 Quickshell 运行时、图标主题索引修复；`main` 已合入原 `dux-gallery-hdr` 的 HDR FP16 表面改动（`最新桌面 release` 仍 pin `2075c2b1`） |
| [dux-zones](https://github.com/KIDult2226/dux-zones) | 自建 Dux 插件 | `main`（`07d805e8`） | niri 比例窗口分区、跨输出拖动预览、取消清理、指向门控 |
| [dux-virtualkeyboard](https://github.com/KIDult2226/dux-virtualkeyboard) | 自建 Dux 插件 | `main`（`b4a8e78b`） | 停靠/悬浮键盘、分离数字行、拖拽缩放、5 页、Fcitx5 候选、实体键盘识别、空格滑移光标、隐藏后重开修复 |
| [dux-transfer-shelf](https://github.com/KIDult2226/dux-transfer-shelf) | 自建 Dux 插件 | `main`（`5765f4c`） | 剪贴板浮动侧栏/中转站：拖出与接收 MIME、贴边 peek、弹层/瓦片 |
| [dms-wifi-qr-scanner](https://github.com/KIDult2226/dms-wifi-qr-scanner) | 自建 Dux 插件 | `main`（`a554f997`） | DMS 网络面板 Wi-Fi 二维码扫描：共享内存 GPU 预览、Go 解码 |
| [Network-Indicator](https://github.com/KIDult2226/Network-Indicator) | fork `gemb0-0/Network-Indicator` | `main`（`8b083d69`） | 网速卡片、排序按钮、轮询、汉化、宽度模式 |
| [quickshell](https://github.com/KIDult2226/quickshell) | fork `StatIndet/quickshell` | `main`（`3ca5acc0`） | 旧 ClavisShell 1.x DMS 预览缓存归档（当前 Dux 2.x 改用上游 `quickshell-mirror/quickshell` `9b0f339b`） |
| [mark-shot](https://github.com/KIDult2226/mark-shot) | fork `jswysnemc/mark-shot` | `main`（`fed61889`） | Wayland 全触摸截图/钉图/OCR、快速拖拽、matugen 主题 |
| [PiliPlus](https://github.com/KIDult2226/PiliPlus) | fork `bggRGjQaUbCoE/PiliPlus` | `main`（`9e5241d9`） | Linux x86_64/ARM64 构建、纯 Wayland 默认、硬解、触摸手势；`pubspec.yaml` 已改指 `media-kit` 的 `main` |
| [media-kit](https://github.com/KIDult2226/media-kit) | fork `media-kit/media-kit` | `main`（`a1f45526`） | 已把原 `linux-egl-fix`（`media_kit_video` 1.2.5 树与隔离 EGL direct-context 渲染）合并进 `main` |
| [mpv-dux-y900](https://github.com/KIDult2226/mpv-dux-y900) | 自建 | `main`（`e8151f55`） | Dux/Material 3 OSD、触控手势、歌词/音轨/字幕菜单（面板 LUT 为 Y900 可选） |
| [kitty](https://github.com/KIDult2226/kitty) | fork `kovidgoyal/kitty` | `master`（`9c9d92e3`） | 已合并原 `y900/titlebar-tabs`（保留 `0.51.1-4` 冻结树）；Wayland CSD 标题栏触控标签页 |
| [gnome-clocks](https://github.com/KIDult2226/gnome-clocks) | fork `GNOME/gnome-clocks` | `master`（`70d24ffa`） | 已合并原 `y900` 分支：法定节假日跳过 + `s2idle` RTC 唤醒 |
| [xwayland-satellite](https://github.com/KIDult2226/xwayland-satellite) | fork `Supreeeme/xwayland-satellite` | `main`（`aeaaeb13`） | 已合并原 `dnd-bridge`：X11↔Wayland XDND 拖放桥、INCR 完成、取消清理、UTF-8 别名 |
| [dux-gallery](https://github.com/KIDult2226/dux-gallery) | 自建（非 Dux 官方应用） | `master`（`c034ce7b`） | 触控相册、NPU→GPU→CPU 识图设备选择、按需 HDR、中英文 UI；`.gitmodules` 已改指 `dux-qt-runtime` `main` |
| [canvas_danmaku](https://github.com/KIDult2226/canvas_danmaku) | fork `bggRGjQaUbCoE/canvas_danmaku` | `main`（`33964f3d`） | 60fps 弹幕渲染优化；另保留 `y900-60fps`（开放 PR `#21`） |
| [video-touch-enhancer-dux](https://github.com/KIDult2226/video-touch-enhancer-dux) | 自建 | `master`（`bc1b6763`） | 视频触控增强扩展 |
| [packageinstaller](https://github.com/KIDult2226/packageinstaller) | fork CachyOS Package Installer | `develop`（`b8bb3a3a`） | ARM64 / 触控桌面打包更新界面适配 |

另：`KIDult2226/mesa` 的 `ir3-a8xx-mad-f32-delay` 分支对应上游 MR `!47871`（DroidLoom DL8 阴影修复），不单列进本 hub 的日用构建栈。

## 分类口径与未纳入仓库

- **通用（Universal）**：不绑定具体设备，任何满足依赖的 Linux Wayland 桌面都能用。
- **Y900 / 8E 专用**：绑定 `lenovo,y900` / `tb522fu` 设备树、SM8750/Adreno 830、NT36536E、磁吸键盘、传感器/音频/相机/NPU 或实机时序调校。
- 原 `chromium` fork 已删除（日用浏览器为 Thorium）；账号下与 Y900 运行栈无关的学习或早期项目仓库不收录在此。

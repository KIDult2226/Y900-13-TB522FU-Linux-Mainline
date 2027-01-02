# DroidLoom Y900 / TB522FU 修改汇总

Fork: [`KIDult2226/droidloom`](https://github.com/KIDult2226/droidloom)（fork 自 `denialwm/droidloom`）。当前里程碑正式包见 [最新 DroidLoom release](https://github.com/KIDult2226/droidloom/releases/latest)（`v0.1.0-75`）：base/runtime/image/GUI `0.1.0-75`、microG `0.3.19.252432-75`、superdrag 与 Y900 扩展包；源码在分支 `y900/rebase-v75` / `release-prep-20270101`。

## 源码修改（已提交到 fork）

| 提交 | 文件 | 修改 |
|---|---|---|
| `626df09` | `runtime/droidloom-supervisor/src/development.rs` | cell `/dev` 中按 `/sys/class/misc/hw_random/dev` 创建 `/dev/hw_random`（c 10:183, 0400, uid/gid 1092），修复 Android `prng_seeder` 在主线 `/dev/hwrng` 下永远 hang；无 hw_random 时跳过。 |
| `626df09` | `runtime/droidloom-supervisor/src/identity.rs` | Y900 tablet identity：优先 `/etc/machine-info` 的 `HARDWARE_MODEL`；`chassis=tablet`+model TB522FU+device y900 时 product/device codename 用 `y900`、marketname `Lenovo Legion Y900 13`、`ro.build.characteristics=tablet`/`ro.product.characteristics=tablet`；补 `ro.sf.lcd_density=400`、`vendor.display.lcd_density=400`、`debug.mesa.vk.enable.submit.thread=false`、Activity Embedding `activity_embedding_guard_with_android_15=false`、`persist.settings.large_screen_opt.enabled=true`、`persist.sys.app.layout=tablet`。其他主机不变，附单元测试。 |
| `0073d39` | `graphics/droidloom-wayland/src/title_bar.rs` | 修复 `sctk-adwaita` focus 更新把按钮 hit-box 清零；加入 CSD 返回按钮（标题栏左侧 32×32，独立 shm subsurface，evdev `KEY_BACK=158`，仅 focused task 生效，press/release/drag/cancel/多指状态机）。 |
| `0073d39` | `graphics/droidloom-wayland/src/main.rs` | 返回按钮触摸路由：第二指被吞掉/取消；返回按钮 motion/cancel 消费。 |
| `0073d39` | `graphics/droidloom-wayland/src/main.rs` | 10-bit 窗口格式优先线性 `ABGR2101010`/`XRGB2101010`，8-bit 兜底；附单元测试。 |
| `0073d39` | `graphics/droidloom-wayland/src/colour.rs` | 增加 SDR dataspace 不得带 HDR transfer、仅 PQ/HLG 属于 HDR 的回归测试。 |
| `ee5bcc5` | `contrib/y900/` | 运行时配套：校验哈希 wrapper（`tb522fu-droidloomd`/`tb522fu-droidloom-window`）、Monet bridge、idle-stop、systemd drop-in、font config、网络 route/tun、audit/acceptance 工具及说明。 |
| `9678fad` | `contrib/y900/` | 持久 THP madvise 服务与 host 侧 PSI memory-pressure 策略脚本/unit。 |
| `dddf99d` | `graphics/droidloom-wayland/` | presenter 上报 host HDR/颜色能力；标题栏图标 R/B 修复（CP295）。 |
| `0b5a9d8` | `contrib/y900/monet/` | 扩展 Monet overlay 调色板与圆形启动器图标。 |
| `1dc817c` | `contrib/y900/memory-pressure/` | 内存压力阈值按 `MemTotal` 自动缩放（8+128/12+256 不再套 16GB 固定阈值）；`DROIDLOOM_MP_*` 可覆盖。 |
| `8eb6e0e03b` | `core/java/android/view/View.java`、`DroidloomSuperDrag.java`、SystemUI `drag/SuperDragService`/`SuperDragCallbackProvider`、clipboard `DragBridge`、presenter clipboard | framework View 触摸钩子与 SystemUI 回调：exact `TextView`/`ImageView` 内容捕获、截图兜底、v18 候选 View 选择与 presenter exact payload；SystemUI.apk 需 `resources.arsc` STORED+4 字节对齐。 |
| `d09b0c21be` | `ClipboardBridge.java`、`DragBridge.java`、`ClipboardProvider.java` | 剪贴板/拖拽文件路径 UTF-8：严格解码 `file://` URI、绝对路径与纯文件名；content URI path segment 保留非 ASCII 文件名原字符、仅转义不安全 ASCII，修复中文文件名粘贴乱码。 |
| `8eb992e`（已合入 `main`；历史分支 `y900/ir3-a8xx-mad-f32` 为开放 issue `#220` 引用保留） | `android/aosp-patches/0056-mesa-ir3-a8xx-mad-f32-delay.patch`（Mesa 26.3.3 `ir3_delay.c`、`ir3_legalize.c`） | A8XX fragment shader `MAD_F32`/`MAD_F32_MUL2`/`MAD_F32_DIV2` 到普通 ALU 消费者的 delay +1，修复 DL8 方块；release `v0.1.0-75`（base `0.1.0-49`），Mesa MR !47871 / 上游 issue #220。 |

主目录文档见 fork 的 `contrib/y900/README.md`；平行视界/分栏触摸补丁细节见 `contrib/y900/wechat-split/README.md`。

## 平行视界 / QQ·微信平板登录 / 截图

实机截图已随 fork 提交到 `contrib/y900/screenshots/`：

- **总览**：`overview.png` — DroidLoom Android Settings 与 PiliPlus 作为两个独立 Wayland 窗口并排（个人头像已模糊）。
- **平行视界**：`parallel-settings.png` — AOSP Settings 双栏（`SettingsHomepageActivity` + `Settings$NetworkDashboardActivity` 均 `isEmbedded=true`）；`parallel-wechat.png` — 微信平板界面 + 可拖动分栏。
  - supervisor `identity.rs` 已提交 `persist.wm.extensions.activity_embedding_guard_with_android_15=false`、`persist.settings.large_screen_opt.enabled=true`、`persist.sys.app.layout=tablet`。
  - 微信分栏左栏触摸修复：`/usr/lib/droidloom/runtime/lib64/libinputflinger.so` 文件偏移 `0x3cd670` 的 4 字节补丁 `c4 fa 04 94`（`bl injectInputEventToApplication@plt`）→ `11 af 01 94`（`bl injectInputEvent`），改走 display hit-testing；原/补丁 sha256 `c01c0ad9…`/`3b51b58b…`。
  - 可拖动 divider：`/etc/droidloom/cell.json` override `/system_ext/framework/androidx.window.extensions.jar` 到 `/usr/lib/droidloom/current/framework-ext/androidx.window.extensions.jar`；smali 补丁 jar v4 sha256 `312db5ea…`（draggable 默认、interactive divider flag 强制开、4dp 线内 handle、24dp 触控条、decor surface owner 改 secondary container）。
  - 边界：只对自带 ActivityEmbedding 规则的应用（Settings、微信等）生效；QQ 9.3.95 无规则，系统级 ZUI 式平行视窗未实现（需改 `services.jar`/oat）。
- **QQ / 微信平板登录**：`qq-tablet-login.png` — QQ 登录设备管理显示 `TB522FU` 本机、手机 `PLG110` 与 Linux `CachyOS-GPD` 当前在线（标识已打码）；微信平板界面见上方平行视界截图。Y900 tablet 身份属性见 `identity.rs` 提交 `626df09`；不保存二维码/账号/聊天内容。
- **Monet 取色**：root `cmd overlay fabricate` 覆盖 98 个 `system_<role>_light/dark`（49 角色×light/dark）与 `colors_dynamic.xml`；Android 17 镜像无 ThemeManagerService，故 overlay 路线为现用；15s timer 在 cell 重启后 15s 内重放。

## 长按拖拽与剪贴板（`droidloom-superdrag`）

DroidLoom 的 Android 应用长按拖拽与剪贴板桥接以本地覆盖包分发，不修改上游基础镜像。源码见
`KIDult2226/droidloom` `main` `8eb992e3`（release `v0.1.0-75`），配方见公开目录
[`packages/droidloom-superdrag/`](../../packages/droidloom-superdrag/README.md)，预编译包
`droidloom-superdrag-1.0.0-20-any.pkg.tar.zst` 随公开 release
[`y900-device-support-latest`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-latest) 分发。

- **安装与更新**：下载公开 release 后 `sudo pacman -U droidloom-superdrag-1.0.0-20-any.pkg.tar.zst`（或经 `install-y900-public-support.sh` 安装），随后执行 `droidloomctl restart` 或重启设备；包会写入 `/etc/droidloom/cell.json` 的 `android_file_overrides`，覆盖 `SystemUI.apk`、`framework.jar`、`services.jar`、arm64 boot/oat 与 presenter。升级 `droidloom-runtime` 或 `droidloom-image` 后要重新核对覆盖与版本。
- **交互**：触摸静止长按 1 秒、鼠标 0.5 秒触发 superdrag；在原应用窗口内松手直接取消、不重复发送；presenter 通过 `dms ipc call transferShelf dragBegin/dragEnd` 通知中转站边缘待命。
- **内容**：v18 起 framework `View` 与 SystemUI 回调优先取 `TextView` 文本或 `ImageView` 原图，失败再退回窗口截图或 OCR 裁剪；v19 严格解码剪贴板与拖拽中的 UTF-8 路径和 `file://` URI，content URI 路径段保留中文原字符，避免 `%E4…` 乱码；v20 识别 `NeatTextView`（微信 `MMNeat7extView`），长链接不再被折行插入空格或换行，`PARA2\nPARA3` 保留原有换行。
- **已验证（板端冻结状态）**：`1.0.0-20` 已实装在 Y900。v19 实测微信长按粘贴中文文件路径正常（仅按文本插入，无附件上传 UI）；v18 图片回归 `exact=image` 通过；v20 `MMNeat7extView` 实测 `exact=text` 通过，长 URL 保持完整 88 字节单行且显式换行保留。
- **打包注意**：`SystemUI.apk` 内 `resources.arsc` 必须 STORED 且 4 字节对齐，否则 targetSdk 37 的 PackageManager 启动扫描会拒收并清掉 SystemUI。

## 其余 DroidLoom 扩展包（已公开并实装）

以下配方已收进公开仓库 `packages/`，预编译包随 [`y900-device-support-latest`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-latest) 分发，冻结板端均已实装：

- `droidloom-gui 0.1.0-75`：由 `KIDult2226/droidloom` `y900/rebase-v75` 的 `gui/` 原生 ARM64 构建，包含可执行的 Vulkan ICD 检查。
- `droidloom-y900-icon-overlay 1.0.0-1`：`KIDult2226/droidloom` `y900-icon-mask-20261224` 的 `DroidloomFrameworkDisplayOverlay.apk`（sha256 `12bf21c5…`），经 pacman hook 往 `/etc/droidloom/cell.json` 注册圆形 `config_icon_mask` RRO。
- `droidloom-y900-inputflinger 1.0.0-1`：`y900-inputflinger-20261224` 的 `libinputflinger.so`（sha256 `90c827c5…`），修复 `DroidloomInput` stderr 锁碰撞并保留微信分栏触摸补丁。
- `droidloom-y900-notification-sound 1.0.0-3`：让 Android 复用宿主 DMS 通知音，并带升级后自动重挂的 pacman hook、`ExecStartPre` 和 root path 监听。

## 运行时配套（板端已装 / fork `contrib/y900/` 收录）

- **Monet 取色**：`droidloom-monet-overlay` root 服务从 `~/.local/state/dms/dms-colors.json` 生成 overlay XML，经 `cmd overlay fabricate --name DroidloomMonet` / `enable` 应用到 Android framework；`droidloom-matugen-theme` 用户脚本/单元用于 ThemeManager；`contrib/y900/monet/install-monet-bridge.sh` 安装。timer 15s，cell 完整重启后 15s 内重建。
- **wrapper**：`/usr/local/libexec/tb522fu-droidloomd` 校验 stock binary + patched supervisor + Vulkan layer 哈希后 exec 本地 supervisor；`tb522fu-droidloom-window` 同样校验 custom presenter；包升级时自动退回 stock。重编译 fork 后需同步更新 wrapper 内 SHA-256。
- **idle-stop**：无 Android 窗口 300s 后停止 cell，MPRIS 活跃时不停止；默认未启用。
- **网络**：`tb522fu-droidloom-route` + `droidloom-tun.json` 把 cell (`10.177.0.2`/`dlh1001`) 隔离到 `dlproxy0` TUN，经 `clashtui` socks 7892。
- **内存/THP**：`droidloom-memory-pressure.service`（host PSI，`am kill-all`，不设 cgroup memory.max/high）与 `tb522fu-thp-madvise.service`（THP madvise 持久化）；`am kill-all` 只杀 cached/background，前台保留。
- **UnifiedPush / phonewave（CP297）**：upstream [denialwm/phonewave](https://github.com/denialwm/phonewave)；
  DroidLoom release 67 镜像含 push socket/bridge。板端安装 `phonewave-pushd`（用户级 systemd + D-Bus service，
  backend `https://ntfy.sh`）；F-Droid `UP-Example` 端到端注册/休眠唤醒补收通过。pushdaemon 包与设备令牌不随仓库分发。
- **工具**：`audit.sh`、`acceptance.py`、`title-fonts.conf`、systemd drop-in `50-tb522fu-hwrng.conf`/`55-tb522fu-titlebar.conf`。

## 已知回归与边界

- **不要开启 `debug.renderengine.backend=skiavkthreaded`**：在 Turnip/msm 上 SurfaceFlinger `GaneshVkRenderEngine` 析构崩溃（约每 2 分钟），导致 framework 重启/App 冻结/合成颜色异常；默认 `Threaded RenderEngine with SkiaGL Backend (Ganesh)`。fork 不包含该行，`contrib/y900/README.md` 有记录。
- **App Freezer / LMKD**：`use_freezer=true`、`cached_apps_freezer=enabled`、按 RAM 自适应的 LZ4 ZRAM、MGLRU `0x0003`；DroidLoom 的 `droidloom-lmkd-compat` 是 non-killing LMKD stub，低内存由 host `droidloom-memory-pressure.service` 兜底。
- **验证摘要**：fork 源码 `cargo test -p droidloom-supervisor identity::tests` 6 passed；`cargo test -p droidloom-wayland --bin droidloom-wayland` 144 passed（3 个既有 D-Bus 本地环境测试因 dbus 配置路径失败，与修改无关）；移除 `skiavkthreaded` 后 RenderEngine crash 0，Monet/Settings 双栏正常。
- **HDR/颜色**：`dddf99d` 上报 host HDR/color 能力；DL7 Android 原生 HDR / 面板实测仍未完成（见硬件矩阵）。
- **Monet 监听修复（`KIDult2226/droidloom` `5e7ffa9`）**：旧版 `droidloom-monet-overlay.path` 同时挂了 `PathChanged=` 和 `PathModified=`，DMS 快速重启或连续写配置时会双倍触发并在 10s 内撞上 `.service` 默认 `StartLimitBurst=5`，导致 `.path` 进入 `failed (unit-start-limit-hit)`。现已改为仅用 `PathChanged=` 并在 `.service` 的 `[Unit]` 增加 `StartLimitIntervalSec=0`，参考机复测连发 7 次启动无异常，`0 failed units`。

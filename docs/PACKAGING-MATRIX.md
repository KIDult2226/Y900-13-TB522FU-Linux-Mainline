# Y900 / Universal 打包矩阵与更新路径

[返回 Hub](../README.md) · [打包标准](PACKAGING-STANDARD.md) · [复现教程](REPRODUCE.md) · [子仓库](REPOS.md)

这份矩阵把**每个仓库/应用**映射到实际分发路径，避免“源码在 repo、安装靠手工、更新靠记忆”的断层。
三个 pacman 源并存，职责不同（旧 `[y900]` 已退役）：

| 源 | 仓库 | 配置 | 内容 |
|---|---|---|---|
| `[dux-aarch64]` / `[dux-x86_64]` | [`dux-kidult226-pacman`](https://github.com/KIDult2226/dux-kidult226-pacman) 签名快照（`releases/latest/download`） | `SigLevel = PackageRequired DatabaseRequired TrustedOnly` | 8 个通用/桌面包：`niri-dux-touch`、`dux-shell-touch`、`dux-files-touch`、`dux-qt-runtime-git`、`quickshell-git`、`dux-plugin-zones`、`dux-plugin-virtualkeyboard`、`dux-gallery` |
| `[y900-device]` | [`y900-pacman`](https://github.com/KIDult2226/y900-pacman) 签名快照（`releases/latest/download`） | `SigLevel = PackageRequired DatabaseRequired TrustedOnly` | 18 个 Y900 设备包（`y900-porting-services`、`power-profiles-daemon`、`dux-camera`、音频/NPU/相机/策略等） |
| `[y900-local]` | 私有 [`y900-local-pkgs`](https://github.com/KIDult2226/y900-local-pkgs)（**开发/参考机 staging**；规则见 [PUBLIC-RELEASE-POLICY.md](PUBLIC-RELEASE-POLICY.md)） | 板端 `/srv/y900-local-repo`（可选），`sync_release_repo.py` 同步 + `y900-local-sync.path` 事件刷新 | 开发 staging；公开硬件/服务包源码在 `packages/`，预编译包由 `publish-snapshot.yml` 进入 `y900-device`（**Y900 绝不编译**） |

> `y900-porting` 负责文档、配置模板、刷机套件与内核/固件；内核与刷机镜像不进 pacman。新系统直接使用已预置签名源的新 rootfs，或按 [pacman/MIGRATION.md](pacman/MIGRATION.md) 迁移旧系统；公开硬件/服务包的源码在 `packages/`，公开 release `y900-device-support-*` 保留作直装与回退。`y900-local-pkgs` 的 `inventory.json` 仅作开发 staging 清单，不得作为公开教程的唯一来源。

## 1. 通用桌面栈（`[dux-aarch64]` / `[dux-x86_64]`，`desktop-env-forks` + `dux-gallery`）

`desktop-env-forks/stacks/desktop.json` 是桌面栈源码 pin 源，`dux-kidult226-pacman/snapshot-sources.json` 固定进入正式源的 Release tag；当前正式快照见 [通用仓库 latest](https://github.com/KIDult2226/dux-kidult226-pacman/releases/latest)（含双架构包、`dux-aarch64.db`/`dux-x86_64.db`、`SHA256SUMS`、迁移工具与公钥）。`niri-dux-touch` 与 `dux-shell-touch` 使用上游基线加 git 提交格式。

| 组件 | 源仓库 | 栈 pin（`stacks/desktop.json`） | 包名 | 更新方式 |
|---|---|---|---|---|
| niri | `KIDult2226/niri` | `92b29e3e` | `niri-dux-touch` | 改 pin 后手动 `build-all.yml`（`arch=both|arm64`，传 `release_tag`），再更新 `duc-kidult226-pacman/snapshot-sources.json` 并手动 `publish-snapshot.yml`；板端 `pacman -Syu` 从 `[dux-aarch64]`/`[dux-x86_64]` 更新 |
| Dux Shell | `KIDult2226/DankMaterialShell` | `d20b9a06` | `dux-shell-touch` | 同上（Dux Shell v2.3-beta 基线） |
| Dux Files | `KIDult2226/dux-files` | `305119aa` | `dux-files-touch` | 同上 |
| Dux qml-common | `KIDult2226/dux-qml-common` | `8ce0ac1`（repo `main` `8ce0ac1`） | 随 Dux Shell/Files 内嵌 | 同上 |
| Dux Qt Runtime | `KIDult2226/dux-qt-runtime` | `2075c2b1`（repo `main` `ca06094`，已合入 HDR FP16，栈保持已验证的 `2075c2b1`） | `dux-qt-runtime-git` | 同上 |
| Quickshell | `quickshell-mirror/quickshell` | `9b0f339b` | `quickshell-git` | 上游 pin；随桌面栈构建 |
| Dux Zones | `KIDult2226/dux-zones` | `8c16a423`（repo `main` `07d805e8`） | `dux-plugin-zones` | 同上 |
| Dux 虚拟键盘 | `KIDult2226/dux-virtualkeyboard` | `b4a8e78b` | `dux-plugin-virtualkeyboard` | 含隐藏后重开修复（首次打开才建 board）与空格滑移光标 |
| VAAPI 驱动 | `radxa-pkg/qcom-va-driver` | `1.2.0` | `qcom-va-driver` | 配方在 `desktop-env-forks/aur/qcom-va-driver`，不在签名 pacman 快照；`IgnorePkg` 保护本地 ABI |
| Greeter | `duxlabs-dev/dux-greeter` | 上游 `master` `ba31180c`（`QTRUNTIME=0`） | `dux-greeter-git`（provides/conflicts `dux-greeter`） | 配方在 `packages/dux-greeter-git/` 与 `y900-local-pkgs`，预编译包 `2.2.0.r19.gba31180c-1` 随公开 `最新设备支持 release` 分发 |

`desktop-env-forks/build-all.yml` 与 `dux-gallery/release.yml` 仍为手动 `workflow_dispatch`（遵循“不擅自触发公开 fork CI”）。生产 Release 生成后不会自动进入 pacman 源：需更新 `dux-kidult226-pacman/snapshot-sources.json` 固定 tag 并手动触发 `publish-snapshot.yml`，由现有签名子密钥生成并发布新的 `latest` 快照。

## 2. 本地包（`[y900-local]`，`y900-local-pkgs`）

类别、`build` 与 `recipe` 定义见私有仓库 `inventory.json` 与 `STANDARD.md`。自动更新在 `build-local.yml` 的每日 schedule 或手动 dispatch 前执行 `scripts/update_upstream.py`，失败保留旧配方与旧包。

### 2.1 自动跟踪（已接入 `update` 元数据）

| 包 | 源 | 更新机制 | 备注 |
|---|---|---|---|
| `kitty` | `KIDult2226/kitty` GitHub Release | `update.type=github-release`，匹配 `y900-*` tag 与 `kitty-<ver>-y900.<n>.tar.xz` 源码资产（忽略 `.pkg.tar.*`） | 改 `_release_tag`/`_release_asset`/sha256、自动 bump pkgrel；缓存 `~/.cache/y900-daily/apps/kitty` |
| `niri-screenshare` | `pantarune/niri-screenshare` GitHub tag archive | `update.type=github-tag-archive`，匹配 `vX.Y.Z` | 原生 aarch64 构建；上游 release 预编译仅 x86_64 |
| `wps-office-cn` | AUR `wps-office-365` + WPS CDN ARM64 deb | `update_wps` 查 AUR RPC；版本不变不 clone | 含 `wps-gpu` overlay（pkgrel≥2） |
| `todesk-bin` | AUR `todesk-bin` + ToDesk ARM64 deb | `update_todesk` 查 AUR 版本、下载并算 SHA-256 | AUR 无 aarch64 时由本仓库 repack |
| `dux-plugin-transfer-shelf` | `KIDult2226/dux-transfer-shelf` main | git source；动态 `pkgver()`，手动 dispatch 构建 | GitHub-hosted 构建或本机工作站拉取 GitHub main |

### 2.2 需刷新本地缓存/手工触发的配方

这些配方已登记在 `inventory.json`。源码/模型输入先在工作站打包上传到私有 prerelease `build-inputs`（不编译），更新 `pkgver`/`pkgrel`/`sha256sums`/`inventory.json`，然后触发 GitHub-hosted `build-local.yml`（传 `release_tag`/`changelog`）；Y900 只运行 `sync_release_repo.py` 同步预编译包。仅平板缓存有输入或私有硬件产物的标 `build: "manual"`，不在 Y900 重编：

| 包 | 来源/状态 | 更新触发 | 说明 |
|---|---|---|---|
| `gnome-clocks` | [`KIDult2226/gnome-clocks`](https://github.com/KIDult2226/gnome-clocks) fork（`master` `70d24ffa`，已合并原 `y900` 分支，源自 `GNOME/gnome-clocks` 51.0） | 刷新 `gnome-clocks-src.tar.zst` 缓存 | 法定节假日跳过 + RTC alarm 唤醒 |
| `dux-gallery` | [`KIDult2226/dux-gallery`](https://github.com/KIDult2226/dux-gallery/releases) 最新正式 release（当前 `dux-wayland-v0.1.3`；双架构 pacman 包 + 源码包）；模型在 `dux-gallery-models-v1`（SHA-256 `65243a95…`） | 生产 release 更新 `snapshot-sources.json` 后手动触发 `publish-snapshot.yml` | NPU→GPU→CPU 识图设备选择、按需 HDR、中英文 UI；已在 `[dux-aarch64]` / `[dux-x86_64]` 提供 |
| `dux-camera` | 公开仓库 [`KIDult2226/dux-camera`](https://github.com/KIDult2226/dux-camera)（`main` `8cf420e4`）与 `packages/dux-camera/` | 刷新源码包并 bump pkgver | 预编译包 `0.1.0.r47.g8cf420e-1` 已随 `最新设备支持 release` 发布并在参考机安装验证 |
| `mark-shot-dux` | `KIDult2226/mark-shot` fork `main` | 更新 `build-inputs` 源包后 GitHub-hosted 构建 | VAAPI H.264/GIF/尺寸回退修复（板端冻结装 `0.2.9.r433.g2763594c-2`） |
| `cmb-firmbank` | `build: "manual"`；app tar 只在平板缓存 | 平板已有包保留不重编 | 需内核 `CONFIG_HIDRAW=y`；无后台服务 |
| `dux-handwriting`、`dux-imefocus`、`y900-porting-services` | 公开目录 `packages/` 内 vendored 源码与脚本 | 改配方目录并 bump pkgrel；预编译包随 `最新设备支持 release` 发布 | `dux-handwriting` 已改 `bsdtar` 解压；`y900-porting-services 1.0.0-26` 已包含 `usb_input_limit()`、供电稳定性旁路与 Dux 充电上限；独立 `dux-imefocus 1.0.2-1` 已同步 `wayland_v2` 补丁并设为 `manual` + `conflicts=(dux-plugin-virtualkeyboard)`，不在默认公开 bundle |
| `v4l2loopback-y900` | 公开目录 `packages/v4l2loopback-y900/`（`0.15.4-4`，`this_module=0x500`） | 内核更新后同树重建并更新配方 | `build: manual`；预编译包已随 `最新设备支持 release` 发布 |
| `tb522fu-camera-isp`、`gaze-y900`、`gaze-y900-camera-gui` | 公开 `packages/` 与 `最新设备支持 release` | 改源码/patch 后工作站或 GitHub-hosted arm64 构建 | Gaze 密码会话与 Dux 锁屏（UID 1001）；PAM 模块从公开源码编译 |

### 2.3 上游 release / 外部源

| 项目 | 分发方式 | 更新方式 |
|---|---|---|
| DroidLoom（`droidloom-base/gapps/image/runtime`） | 上游 `denialwm/droidloom` release 仓库（外部源，`inventory` 标 `upstream-release`/`external`） | 按上游 install.sh/仓库更新；升级后恢复 Y900 `cell.json` 覆盖与自定义 IME/AndroidX jar |
| Dux 插件（`dms-wifi-qr-scanner`、`Network-Indicator` 等） | 复制到 `~/.config/dms/plugins/`（`dux-transfer-shelf` 已有本地包；`dux-lenovo-extras` 用 `install.sh --system`） | 仓库 main 更新后复制；后续新包按 `[y900-local]` 标准补配方 |
| `PiliPlus`、`mpv-dux-y900` | 各自 GitHub Release 资产（`pacman -U`/解包配置）；`media-kit` 按 git commit pin | 从 Release 下载最新资产；`media-kit` 由 PiliPlus 构建机拉取 pin commit |
| AUR / 外部包 | AUR 源码包**禁止在 Y900 上用 `yay`/`makepkg` 编译**；仅装工作站/GitHub-hosted 编好的预编译 `.pkg.tar.zst`（`pacman -U`），或上游 aarch64 预编译包 | 在工作站/GitHub-hosted 构建后上传 release 或 `pacman -U`；禁止 x86_64-only 配方冒充 aarch64 |
| 内核 `linux`（`y900/loom10`）+ `y900-porting` 刷机套件 | GitHub-hosted `loom10-build.yml` 发布的完整 `linux` Release + 仓库 `flash/arch/`；不是 pacman 包 | 见 [BUILD.md](BUILD.md) / [REPRODUCE.md](REPRODUCE.md)；Y900 只刷入/自更新预编译产物 |
| `xwayland-satellite` DnD fork | [`KIDult2226/xwayland-satellite`](https://github.com/KIDult2226/xwayland-satellite) `main` `aeaaeb13`（已合并原 `dnd-bridge`） | 需要时从 `main` 构建安装 |

## 3. 板端标准安装顺序（复现本机）

1. 按 [REPRODUCE.md](REPRODUCE.md) 刷入新的完整 rootfs 或 `rootfs-base-20270102-pacman` 基础 rootfs，扩盘、联网、建用户；新镜像已预置 `[dux-aarch64]` + `[y900-device]` 签名源与首启 keyring 信任。旧系统先按 [pacman/MIGRATION.md](pacman/MIGRATION.md) 迁移；
2. 公开设备只需两个签名源（`/etc/pacman.d/dux-aarch64.mirrors` 与 `/etc/pacman.d/y900-device.mirrors`）；只有开发/参考机已有 `/srv/y900-local-repo` 时才额外配置 `[y900-local]`（`file:///srv/y900-local-repo`）；
3. 用 `pacman -S` 安装 `[dux-aarch64]` / `[y900-device]` 包与官方仓库常用依赖（不跑 `yay`/`makepkg` 编译）；
4. 公开设备按需从签名源或公开设备支持 release 安装：
   ```bash
   sudo pacman -Sy
   sudo pacman -S --needed dux-gallery y900-porting-services dux-camera \
     y900-audio-firmware y900-dolby-dap y900-plymouth-theme
   # 开发/参考机已有 /srv/y900-local-repo 时再按需安装本地 staging 包
   ```
   `y900-porting-services` 在公开 `[y900-device]` 中维护，不要再从 `configs/.../porting-services` 手工 `makepkg`；
5. 启用板端服务与模板；开发/参考机额外验证 `y900-local-sync.path`、`pacman -Sl y900-local`；公开设备验证：
   ```bash
   pacman-conf --repo-list
   pacman -Sl dux-aarch64
   pacman -Sl y900-device
   pacman -Qu
   ```
6. 日常更新：维护者侧生产仓构建 → 更新 `snapshot-sources.json` → 手动触发 `publish-snapshot.yml` 发布签名快照；板端先看 `pacman -Qu` 再 `sudo pacman -Syu`。`[y900-local]` 只用于开发 staging：`sync_release_repo.py` 接收预编译包再由 `y900-local-sync.path` 刷新；不自动替用户升级，绝不在 Y900 编译。

## 4. 复核命令（维护者）

```bash
# 在维护者工作站检查（严禁在 Y900 上执行 build_local.py）
cd ~/Y900/repos/y900-local-pkgs
python3 scripts/validate_inventory.py
python3 -m py_compile scripts/build_local.py scripts/update_upstream.py scripts/sync_release_repo.py
# 正式构建走 GitHub-hosted Action（可在工作站用 --repo-dir /tmp/y900-repo 试编，build_local.py 在 Y900 上会直接拒绝）
gh workflow run build-local.yml -R KIDult2226/y900-local-pkgs -f package=kitty -f release_tag=""
# 板端 sync 日志与待更新
systemctl is-active y900-local-sync.path
pacman -Sl y900-local
pacman -Qu
```
更新脚本的离线验证用本地 mock HTTP 服务指向 `Y900_GITHUB_API=http://127.0.0.1:<port>`，调用 `update_github_recipes(inv)`；不要在真实 API 不可达时改配方。

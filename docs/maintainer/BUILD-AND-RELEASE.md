# 维护者手册：构建、打包、仓库索引与发布

[返回 Hub](../../README.md) · [pacman 设计与签名](../pacman/SIGNING.md) · [完整 rootfs 构建](FULL-ROOTFS-BUILD.md) · [用户更新指南](../UPDATE.md)

本页合并了仓库内的构建契约、打包标准、仓库/包映射矩阵、公开发布策略、子仓库索引与分发源清单，作为维护者唯一权威参考。

---

## 1. 铁律与公开发布策略

1. **Y900 平板绝不编译**：平板只接收预编译 release 包、运行测试和抓日志，禁用 `makepkg`、`yay` 源码构建、内核/CMake/Cargo/Meson 编译及 `self-hosted` / `y900` runner。允许编译的位置只有两处：
   - **首选**：GitHub-hosted Actions（`ubuntu-24.04` / `ubuntu-24.04-arm` / `ubuntu-latest`）。
   - **次选**：维护者工作站（小步测试包交叉编译；或 GitHub-hosted 不可用时交叉编译完整内核并经 `publish-host-kernel-release.sh` 直接发布完整 release）。
2. **发布必须带可安装二进制资产**：至少包含预编译 `.pkg.tar.zst`、固件/runtime tar、安装或自更新脚本及 `SHA256SUMS`；源码同步保留在公开仓库。
3. **Release notes 中英双语**：写明版本、资产清单、安装/回退命令、适用机型、许可/不担保声明与已知限制。
4. **硬件资源公开优先**：驱动、服务、固件、runtime、udev/systemd 与内核 companion 不得只留在私有 `y900-local-pkgs`；教程只依赖公开源。
5. **隐私与设备范围边界**：注明 `Lenovo Y900 13 / TB522FU / SM8750`；可包含经字节级审查的功能性工厂校准，严禁纳入序列号/MAC、运行期 state、人脸模板、密钥、令牌、聊天或位置数据。
6. **流程纪律**：主机已验代码/配方/文档直接合入 `main`，未上板项标 `pending-board`；多个 ready 包攒批触发一次累积 release；未经用户明确授权不 `force-push`、不发布、不触发 CI。旧 `y900-tablet` runner 残留用私有 `y900-local-pkgs` 中的 `scripts/remove-y900-runner.sh` 清理。
7. **未归属遗留文件迁移**：遇到旧手工文件报 `exists in filesystem` 时禁用 `--overwrite '*'`，改用 release 自带 `safe_pacman_install.py`（仅对 `pacman -Qqo` 确认为无归属的普通文件追加精确 `--overwrite`）。

---

## 2. 内核与模块构建、发布与 root-id 契约

内核源码位于 [`KIDult2226/linux`](https://github.com/KIDult2226/linux) 默认分支 `main`，入口 `y900/build-kernel.sh`；`loom10-build.yml` 仅支持 `workflow_dispatch`：

```bash
# 首选：GitHub-hosted Action 发布完整内核 release（默认 portable root-id，全 SKU 通用）
gh workflow run loom10-build.yml -R KIDult2226/linux --ref main \
  -f release_tag=y900-loom10-$(date +%Y%m%d)-universal \
  -f changelog="- 内核更新说明"

# 回退：GitHub-hosted 不可用时，工作站交叉编译后按同契约发布
OUT="$PWD/artifacts" bash y900/build-kernel.sh
bash flash/arch/board/publish-host-kernel-release.sh \
  --linux-repo "$PWD" --artifacts "$PWD/artifacts" \
  --release-tag "y900-loom10-$(date +%Y%m%d)-universal" \
  --changelog "- 内核更新说明"
```

- **必须同步构建**：`vmlinux` + modules + `sm8750-lenovo-y900-acm.dtb` + `extra/`（`tb522fu_sd.ko`、`tb522fu-cdsp-enable.ko`、`tb522fu-iris-enable.ko`、`tb522fu_gaze.ko`、`tb522fu_aon_cam.ko`、`gt9772b.ko`、`sc820acs.ko`、`tb522fu_rear_capture.ko`）+ 音频 `sp-bank.bin`/`sp-re.bin` + initramfs（提前加载 `gpucc_sm8750`）。
- **root-id**：默认 `portable`（动态按 `PARTNAME=userdata` 发现根卷，校验 `LABEL=arch`、`/etc/y900-arch-root` 与文件系统健康，通用 8+128 / 12+256 / 16+512）。严格绑定仅用于特殊部署：`./flash/arch/make-root-id.sh /tmp/arch.img "<PARTUUID>" > /tmp/y900-root-id` 后设 `Y900_PORTABLE_ROOT_ID=0 Y900_ROOT_ID_FILE=...`。
- **Release 资产契约**（`self-update.sh` 按此自动选择）：
  - Core：`Image`、`modules.tar.gz`、`sm8750-lenovo-y900-acm.dtb`、`boot_b-<tag>.img`（portable 96 MiB）、`y900-*userspace-*.tar.gz`（必须用 `flash/arch/board/make-userspace-release.sh` 生成：**仅普通文件、0:0 属主、无目录条目**）。
  - Companion：`activate`、`activate.template`、`install-npu-bundle.sh`、`cdsp-session.sh`、`fw.sha256`、`tb522fu-cdsp-enable.ko/.note`、`activate-iris.sh`、`tb522fu-{iris,camera}-loom10.service`、`tb522fu-aon-cam.service`、`70-tb522fu-aon-cam.rules`、`tb522fu-gaze-awake`、`y900-pm3-{read-pon,pon.service}`、`SHA256SUMS`。
- **模块激活路径**：NPU（`activate.<tag>` → `/var/lib/tb522fu/npu-<tag>/`）、IRIS（`tb522fu-iris-loom10.service`）、相机（`tb522fu-camera-loom10.service`）、AON（`tb522fu-aon-cam.service` + `tb522fu-gaze-awake`）、Gaze（`tb522fu_gaze.ko` HWKM）。
- 板端自更新与回退命令见 [../UPDATE.md](../UPDATE.md)。

---

## 3. 分发源与打包矩阵

三个 pacman 源职责分离（旧 `[y900]` / `Optional TrustAll` 已退役；签名与快照契约见 [../pacman/SIGNING.md](../pacman/SIGNING.md)）：

| 源 / 分发渠道 | 仓库 / 入口 | 内容与更新方式 |
|---|---|---|
| `[dux-aarch64]` / `[dux-x86_64]` | [`dux-kidult2226-pacman`](https://github.com/KIDult2226/dux-kidult226-pacman/releases/latest) | 双架构 8 个通用/桌面包 + 签名索引 + 双语迁移资产与公钥；生产仓 Release → 更新 `snapshot-sources.json` → 手动 `publish-snapshot.yml` |
| `[y900-device]` | [`y900-pacman`](https://github.com/KIDult2226/y900-pacman/releases/latest) | 18 个 Y900 设备包 + 签名索引；更新固定来源 tag → 手动 `publish-snapshot.yml` |
| `y900-device-support-latest` | [单版硬件基础 Release](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-latest) | 单一初始硬件基础 release：25 个公开 `.pkg.tar.zst`、固件/NPU/WowType、`install-y900-public-support.sh` 与预编译 `qdl-rs-patched-linux-x86_64.tar.gz`（日常包升级走 `[y900-device]`） |
| 完整 rootfs | [最新完整 rootfs (`releases/latest`)](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/latest) | 预置签名双源的 32 GiB ext4 首装镜像（私有 `y900-full-rootfs` 的 `rootfs-full.yml` 构建） |
| 内核 Release | [`KIDult2226/linux` `releases/latest`](https://github.com/KIDult2226/linux/releases/latest) | `Image`、`modules.tar.gz`、DTB、portable `boot_b`、userspace tar、companion；板端 `self-update.sh` |
| `[y900-local]`（可选 staging） | 私有 `y900-local-pkgs` | 闭源第三方 repack（WPS/ToDesk 等）与开发 staging；`build-local.yml`（`ubuntu-24.04-arm`）→ `sync_release_repo.py` → `/srv/y900-local-repo`（`y900-local-sync.path`）；不作公开前置 |

### 3.1 通用桌面栈映射（`desktop-env-forks` + `dux-gallery`）

`desktop-env-forks/stacks/desktop.json` 是桌面栈源码 pin 源，`build-all.yml` 手动触发双架构构建，再经 `dux-kidult226-pacman/snapshot-sources.json` 发布快照：

| 组件 | 源仓库 | 包名 | 备注 |
|---|---|---|---|
| niri + smithay | `KIDult2226/niri`、`smithay` | `niri-dux-touch` | 触控手势、HDR、OpenMorph、旋转、角抓柄 |
| Dux Shell | `KIDult2226/DankMaterialShell` | `dux-shell-touch` | v2.3-beta 基线（epoch `1:`） |
| Dux Files + qml-common | `KIDult2226/dux-files`、`dux-qml-common` | `dux-files-touch` | qml-common 随 Shell/Files 内嵌 |
| Dux Qt Runtime | `KIDult2226/dux-qt-runtime` | `dux-qt-runtime-git` | 内嵌 Quickshell 运行时 |
| Quickshell | `quickshell-mirror/quickshell` | `quickshell-git` | 上游 pin |
| Dux Zones / 虚拟键盘 | `KIDult2226/dux-zones`、`dux-virtualkeyboard` | `dux-plugin-zones`、`dux-plugin-virtualkeyboard` | 虚拟键盘内置新版输入法，与独立 `dux-imefocus` 冲突 |
| Dux Gallery | `KIDult2226/dux-gallery` | `dux-gallery` | 模型单独在 `dux-gallery-models-v1` |
| `qcom-va-driver` | `radxa-pkg/qcom-va-driver` | `qcom-va-driver` | 配方在 `desktop-env-forks/aur/`，`IgnorePkg` 保护 ABI |
| Greeter | `duxlabs-dev/dux-greeter` | `dux-greeter-git` | 配方在 `packages/`，随设备支持 release 分发 |

### 3.2 私有 staging（`y900-local-pkgs`）与外部源

- **自动跟踪（`update_upstream=true` 手动触发）**：`kitty`（`github-release`）、`niri-screenshare`（`github-tag-archive`）、`wps-office-cn`（AUR + ARM64 deb + `wps-gpu` overlay）、`todesk-bin`（AUR + ARM64 deb；大源可固定进私有 `build-inputs`）、`dux-plugin-transfer-shelf`（git main）。
- **需刷新输入/手工配方**：`gnome-clocks`、`mark-shot-dux`、`cmb-firmbank`（`manual`）、`v4l2loopback-y900`（`manual`，换内核同树重建）、`braun`、`wowtype-npu`、`dux-handwriting`、`dux-imefocus`（`manual`）。
- **上游/其它应用**：DroidLoom（[`KIDult2226/droidloom` Releases](https://github.com/KIDult2226/droidloom/releases/latest)）、`PiliPlus`、`mark-shot`、`mpv-dux-y900`、`Network-Indicator`、`dms-wifi-qr-scanner`、`xwayland-satellite`。禁止把 x86_64-only AUR 配方当作 Y900 `aarch64` 配方。
- **维护者校验命令**（仅工作站执行，严禁在 Y900 运行 `build_local.py`）：

```bash
cd ~/Y900/repos/y900-local-pkgs
python3 scripts/validate_inventory.py
python3 -m py_compile scripts/build_local.py scripts/update_upstream.py scripts/sync_release_repo.py
```

---

## 4. 全部子仓库索引

账号：[`KIDult2226`](https://github.com/KIDult2226)。默认分支绝大多数为 `main`，例外：`kitty`/`gnome-clocks`/`dux-gallery`/`video-touch-enhancer-dux`（`master`）、`packageinstaller`（`develop`）。具体 HEAD 随提交滚动，发布前用 `gh` 实查。

**保留的 3 条外部 PR / Issue 引用分支（切勿静默删除）**：
- `KIDult2226/canvas_danmaku:y900-60fps`（PR `bggRGjQaUbCoE/canvas_danmaku#21`）
- `KIDult2226/droidloom:y900/ir3-a8xx-mad-f32` 与 `dl8-assets`（issue `denialwm/droidloom#220`）

| 分类 | 仓库 | 作用 |
|---|---|---|
| **线 A · Y900** | [linux](https://github.com/KIDult2226/linux) (`main`) | TB522FU 内核、DT/overlay、A8xx、NT36536、音频/相机/Wi-Fi/手写笔/NPU/IRIS/Gaze/AON |
| 线 A | [dux-lenovo-extras](https://github.com/KIDult2226/dux-lenovo-extras) | 键盘 RGB、灯环、手电筒、AON 注视、`power/` 策略 |
| 线 A | [droidloom](https://github.com/KIDult2226/droidloom) | Android 容器通用补丁 + Y900 平板身份/分栏/superdrag/Monet/PSI/Mesa 修复 |
| 线 A | [dux-camera](https://github.com/KIDult2226/dux-camera) | Dux 原生 Y900 相机与异步 broker |
| 线 A | [y900-porting](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline)（本仓库） | 文档、配置模板、刷机/自更新套件、23 个公开包配方、音频/NPU 资产 |
| 线 A | `y900-local-pkgs`（私有） | 本地 staging 配方与 `build-local.yml` |
| **线 B · Universal** | [desktop-env-forks](https://github.com/KIDult2226/desktop-env-forks) | 桌面栈 `stacks/desktop.json`、双架构 PKGBUILD、`build-all.yml`、`aur/` |
| 线 B | [niri](https://github.com/KIDult2226/niri) / [smithay](https://github.com/KIDult2226/smithay) | Wayland 合成器触控、HDR、旋转、动画、嵌套触控坐标 |
| 线 B | [DankMaterialShell](https://github.com/KIDult2226/DankMaterialShell) / [dux-files](https://github.com/KIDult2226/dux-files) / [dux-qml-common](https://github.com/KIDult2226/dux-qml-common) / [dux-qt-runtime](https://github.com/KIDult2226/dux-qt-runtime) | Dux Shell/Files 触控桌面、共享 QML、内嵌 Qt 运行时 |
| 线 B | [dux-zones](https://github.com/KIDult2226/dux-zones) / [dux-virtualkeyboard](https://github.com/KIDult2226/dux-virtualkeyboard) / [dux-transfer-shelf](https://github.com/KIDult2226/dux-transfer-shelf) / [dms-wifi-qr-scanner](https://github.com/KIDult2226/dms-wifi-qr-scanner) / [Network-Indicator](https://github.com/KIDult2226/Network-Indicator) | Dux 插件集合 |
| 线 B | [dux-gallery](https://github.com/KIDult2226/dux-gallery) / [mark-shot](https://github.com/KIDult2226/mark-shot) / [PiliPlus](https://github.com/KIDult2226/PiliPlus) / [media-kit](https://github.com/KIDult2226/media-kit) / [mpv-dux-y900](https://github.com/KIDult2226/mpv-dux-y900) / [kitty](https://github.com/KIDult2226/kitty) / [gnome-clocks](https://github.com/KIDult2226/gnome-clocks) / [xwayland-satellite](https://github.com/KIDult2226/xwayland-satellite) / [canvas_danmaku](https://github.com/KIDult2226/canvas_danmaku) / [video-touch-enhancer-dux](https://github.com/KIDult2226/video-touch-enhancer-dux) / [packageinstaller](https://github.com/KIDult2226/packageinstaller) | 通用桌面应用与扩展（`KIDult2226/quickshell` 仅留作 1.x 归档） |
| **pacman 专仓** | [dux-kidult226-pacman](https://github.com/KIDult2226/dux-kidult226-pacman) / [y900-pacman](https://github.com/KIDult2226/y900-pacman) | 双架构通用源与 Y900 设备源签名快照发布 |

另：`KIDult2226/mesa` 的 `ir3-a8xx-mad-f32-delay` 分支对应上游 MR `!47871`（DL8 阴影排查）。发版说明统一写在各仓库 **GitHub Release Notes**，不在本仓库再堆叠日期版 `docs/releases/*.md`。

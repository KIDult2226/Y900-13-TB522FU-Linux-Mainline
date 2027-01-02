# Y900 pacman 分发与更新渠道

> **双仓库已上线并启用强制签名**：通用软件与桌面包位于 `KIDult2226/dux-kidult226-pacman`（`dux-aarch64` / `dux-x86_64`），Y900 专用软件位于 `KIDult2226/y900-pacman`（`y900-device`）。新完整 rootfs / 基础 rootfs 已预置这两个签名源并在首启建立公钥信任；已安装系统按**中英双语**指南 [pacman/MIGRATION.md](pacman/MIGRATION.md) 使用 `dux-repo-migrate.py` 迁移。设计与包候选表见 [pacman/README.md](pacman/README.md)，签名与密钥见 [pacman/SIGNING.md](pacman/SIGNING.md)。

[返回 Hub](../README.md) · [完整 rootfs](FULL-ROOTFS.md) · [打包标准](PACKAGING-STANDARD.md) · [打包矩阵](PACKAGING-MATRIX.md)

> **Y900 绝不编译**：平板只安装二进制 pacman 源包或预编译 `.pkg.tar.*`，不跑 `makepkg`、`yay` 源码构建或内核编译。编译首选 GitHub-hosted Actions，次选维护者工作站。

## 新安装与旧系统

- **新安装**：直接使用 [完整 rootfs](FULL-ROOTFS.md)（`y900-rootfs-20270102` 起）或重建后的基础 rootfs（`rootfs-base-20270102-pacman`）。首次启动会初始化每机 keyring、导入并本地签名两把仓库公钥；联网后直接执行 `sudo pacman -Sy` / `sudo pacman -Syu`，无需再迁移旧源。
- **已安装系统**：按 [pacman/MIGRATION.md](pacman/MIGRATION.md) 下载 `dux-repo-migrate.py`、核对公钥指纹、执行 `plan` → `apply` → `verify`，再单独执行 `pacman -Syu`。迁移只切源，不自动升级软件包。
- 旧 `[y900]`（`Optional TrustAll`）已被签名双源替代；旧的无 pacman 仓库 rootfs Release 在新 rootfs 验证通过后会移除。

## 源与包

| 源 | 仓库 / 构建方式 | 内容 | 配置 |
|---|---|---|---|
| `[dux-aarch64]` / `[dux-x86_64]` | [`dux-kidult226-pacman`](https://github.com/KIDult2226/dux-kidult226-pacman) `publish-snapshot.yml` 签名快照 | 双架构 8 个通用包：`dux-files-touch`、`dux-gallery`、`dux-plugin-virtualkeyboard`、`dux-plugin-zones`、`dux-qt-runtime-git`、`dux-shell-touch`、`niri-dux-touch`、`quickshell-git` | `SigLevel = PackageRequired DatabaseRequired TrustedOnly`，`releases/latest/download` |
| `[y900-device]` | [`y900-pacman`](https://github.com/KIDult2226/y900-pacman) 签名快照 | 18 个 Y900 设备包：`braun`、`denial-app-camera`、`dux-camera`、`dux-lenovo-extras`、`gaze-y900`、`gaze-y900-camera-gui`、`power-profiles-daemon`、`scx-scheds-y900`、`tb522fu-camera-isp`、`tb522fu-desktop-policy`、`v4l2loopback-y900`、`wowtype-npu`、`y900-audio-firmware`、`y900-dolby-dap`、`y900-fd-3a`、`y900-ipe-3a`、`y900-plymouth-theme`、`y900-porting-services` | `SigLevel = PackageRequired DatabaseRequired TrustedOnly`，`releases/latest/download` |
| `[y900-local]`（可选 staging） | 私有 [`y900-local-pkgs`](https://github.com/KIDult2226/y900-local-pkgs) `build-local.yml` 预编译 release | 开发/参考机 staging；公开机器不需要 | `Server = file:///srv/y900-local-repo`，`Optional TrustAll` 仅限本地私有 staging |

## 板端 `/etc/pacman.conf`

新 rootfs 由构建流程写入下面管理块，放在官方仓库之前（设备包优先）：

```ini
# BEGIN dux-repo-migrate
[dux-aarch64]
SigLevel = PackageRequired DatabaseRequired TrustedOnly
Include = /etc/pacman.d/dux-aarch64.mirrors

[y900-device]
SigLevel = PackageRequired DatabaseRequired TrustedOnly
Include = /etc/pacman.d/y900-device.mirrors
# END dux-repo-migrate
```

镜像文件由构建/迁移工具写入：

```ini
# /etc/pacman.d/dux-aarch64.mirrors
# Managed by dux-repo-migrate
Server = https://github.com/KIDult2226/dux-kidult226-pacman/releases/latest/download
```

```ini
# /etc/pacman.d/y900-device.mirrors
# Managed by dux-repo-migrate
Server = https://github.com/KIDult2226/y900-pacman/releases/latest/download
```

板端 `[y900-local]` 仅在已有 `/srv/y900-local-repo` 的开发/参考机上可选保留：

```ini
[y900-local]
SigLevel = Optional TrustAll
Server = file:///srv/y900-local-repo
```

## 公钥与首次信任

两把公钥已随通用仓库最新快照发布，并在主仓库 [`docs/pacman/keys/`](pacman/keys/) 保存副本：

| 仓库 | 公钥文件 | 主密钥指纹（手动核对） |
|---|---|---|
| `dux-kidult226-pacman` | `dux-kidult226-pacman.asc` | `9EF89E1A74CF61579F5C2D1A8A1D43BE97D62A27` |
| `y900-pacman` | `y900-pacman.asc` | `FA4AD3B58D3840EC887B830A17631ED838728863` |

新 rootfs 在首启自动执行 `pacman-key --add` 与 `pacman-key --lsign-key`；旧系统按 [MIGRATION.md](pacman/MIGRATION.md) 核对指纹后手动信任。禁止用 `SigLevel = Never` 或 `Optional TrustAll` 作为新仓库的绕过方案。

## 安装与更新（只装预编译包）

```bash
sudo pacman -Sy
# 桌面栈 / 通用包
sudo pacman -S --needed niri-dux-touch dux-shell-touch dux-files-touch \
  dux-qt-runtime-git quickshell-git dux-plugin-zones dux-plugin-virtualkeyboard dux-gallery
# Y900 设备包（按需）
sudo pacman -S --needed y900-porting-services y900-audio-firmware y900-dolby-dap \
  dux-camera y900-plymouth-theme
pacman -Qu                    # 查看待更新
sudo pacman -Syu              # 确认事务后完整升级
```

- 官方 ALARM 仓库包可用 `sudo pacman -S <pkg>`。
- AUR 源码包**不要在 Y900 上用 `yay`/`makepkg` 编译**；在 GitHub-hosted Action 或工作站编成 `.pkg.tar.zst` 后传到平板 `sudo pacman -U`，或经公开设备支持 release 分发。
- 当前旧系统仍可直接安装历史 `y900-device-support-*` release 中的预编译包作为回退；推荐先迁移到 `[y900-device]` 后由 pacman 管理。

## `[y900-local]` 与维护者发布

`[y900-local]` 仅作开发/参考机 staging：`y900-local-pkgs` 的 `build-local.yml` 在 GitHub-hosted 原生 arm64 构建，`sync_release_repo.py` 校验 `SHA256SUMS` 后同步到 `/srv/y900-local-repo` 并 `repo-add` 建索引（只建库不编译）。公开设备不需要它；公开桌面/设备包由 `publish-snapshot.yml` 聚合生产仓 Release 并签名发布到两个正式 pacman 仓库。快照流程固定 `snapshot-sources.json` 的来源 tag，生产仓构建不会自动进入 `latest`，必须更新清单并手动触发 `publish-snapshot.yml`。

## 板端残留 runner 清理

GitHub 上 Y900 的 self-hosted runner 注册已全部删除。平板联网后执行一次（从 `build-inputs` release 或仓库 checkout 获取 `remove-y900-runner.sh`）：

```sh
sudo bash remove-y900-runner.sh
```

## English summary

- **Two signed repositories are live**: `KIDult2226/dux-kidult226-pacman` (`dux-aarch64`, `dux-x86_64`) for the eight universal/Dux packages and `KIDult2226/y900-pacman` (`y900-device`) for 18 Y900 device packages. Both use `SigLevel = PackageRequired DatabaseRequired TrustedOnly`; legacy `[y900]` (`Optional TrustAll`) is retired.
- **Fresh installs** use the new full rootfs (`y900-rootfs-20270102` and later) or rebuilt base rootfs (`rootfs-base-20270102-pacman`), which preconfigure both repositories and trust their public keys on first boot. Run `sudo pacman -Sy` / `sudo pacman -Syu` after network setup.
- **Existing systems** migrate with the bilingual guide [pacman/MIGRATION.md](pacman/MIGRATION.md) and `dux-repo-migrate.py` (`plan` → trust keys → `apply` → `verify` → `pacman -Syu`). Obsolete rootfs Releases without pacman repositories are removed once the replacements are verified.
- Never compile on the Y900 tablet; install prebuilt packages only. Keep `[y900-local]` for private developer staging only; public machines do not configure it.
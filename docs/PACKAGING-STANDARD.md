# Y900 打包与构建标准

适用于 Y900 / TB522FU 的应用落地、本地打包、ARM64 `.deb`/AUR 重打包、源码/fork 包、硬件 overlay 与后续更新。仓库/应用到包的映射见 [PACKAGING-MATRIX.md](PACKAGING-MATRIX.md)；私有 staging 操作细节见 `KIDult2226/y900-local-pkgs` 的 `STANDARD.md`。

> **公开分发优先**：Y900 硬件相关源码和配方进入公开 `packages/`（或独立公开仓库），预编译包进入签名 `[y900-device]` 源（由公开 `y900-device-support-*` release 聚合），notes 保持中英双语。私有 `y900-local-pkgs` 只是开发 staging，公开教程不依赖它。详见 [PUBLIC-RELEASE-POLICY.md](PUBLIC-RELEASE-POLICY.md) 与 [pacman/MIGRATION.md](pacman/MIGRATION.md)。

## 编译铁律：Y900 平板绝不编译

- 平板只接收 release 包、安装预编译 `.pkg.tar.*`、运行测试和抓日志，不跑 `makepkg`、内核/模块编译、CMake/Cargo/Meson 构建，也不运行 `yay` 的 AUR 源码构建。
- 允许编译的位置只有两处：
  1. **首选**：GitHub-hosted Actions（`ubuntu-24.04`、`ubuntu-24.04-arm`、`ubuntu-latest`；禁用 `self-hosted` 和 `y900` runner 标签）。
  2. **次选**：维护者工作站。小改动可交叉/容器编译出测试包推板验证；若内核修复需要新内核而 GitHub-hosted 无法构建，工作站交叉编译并校验后用 `flash/arch/board/publish-host-kernel-release.sh` 发布完整 release（契约同 `loom10-build.yml`），板端仍只走 `self-update.sh`。
- GitHub 上的旧 `y900-tablet` / `y900-tablet-2` self-hosted runner 注册已删除；板端若还有残留服务，执行一次 `remove-y900-runner.sh`。

## 开发 → 测试 → 发布流程

1. 主机侧能完成的代码、配方、文档、静态检查和构建直接落到 `main`，不因单项待板端复验而阻塞；未上板项在 CP/矩阵/文档标 `pending-board`。
2. 本机小步编出测试包，通过 `pacman -U` 装到 Y900 验证并抓日志；互不干扰的子系统（音频、相机、充电遥测、桌面 UI）合并安装后可并行验收，只对独占资源（pacman、重启、media link、输入注入）串行。
3. 攒够多个 ready 包后，带上 `changelog` 统一触发一次 GitHub-hosted release Action（`build-local.yml`、`build-all.yml`、`loom10-build.yml`），产出累积式 release。

## 源与边界

- **私有 staging 仓库**：`KIDult2226/y900-local-pkgs`（`main`），包含 `inventory.json`、`packages/`、`scripts/`、`.github/workflows/build-local.yml`（GitHub-hosted `ubuntu-24.04-arm` 原生 ALARM aarch64 容器，无 QEMU，无定时 cron）。闭源/第三方重打包与尚未公开的输入 tar 放在其 prerelease `build-inputs`（保证 `releases/latest` 只指向二进制包 release）。
- **板端本地缓存源**：`/srv/y900-local-repo`（`[y900-local]`，`file:///srv/y900-local-repo`），只存预编译包；`scripts/sync_release_repo.py` 下载并校验 `SHA256SUMS` 后，`y900-local-sync.path` 事件触发 `pacman -Sy`。
- **公共签名源 `[dux-aarch64]` / `[dux-x86_64]`**：由 `desktop-env-forks` 与 `dux-gallery` 的生产 release 经 `snapshot-sources.json` 固定后，手动触发 `dux-kidult226-pacman` 的 `publish-snapshot.yml` 发布。
- **Y900 设备签名源 `[y900-device]`**：由 `Y900-13-TB522FU-Linux-Mainline` 的 `y900-device-support-*` release 经 `y900-pacman` 快照流程发布；新安装使用内置签名源的新 rootfs 或迁移后的旧系统，旧 `[y900]`/`Optional TrustAll` 已退役。
- 禁止把 x86_64-only 的 AUR 配方当成 Y900 aarch64 更新配方；要先重打包或改配方。

## 上游元数据与验收

- 不设默认定时重建；需刷新 AUR/GitHub release 元数据时，手动触发 `build-local.yml` 并设 `update_upstream=true`（或在工作站跑 `scripts/update_upstream.py` 后提交）。`inventory.json` 的 `update` 字段格式见 `kitty`、`niri-screenshare`。
- 只有平板本地缓存有输入或绑定当前内核 ABI 的包标 `build: "manual"`（例如 `cmb-firmbank`、`v4l2loopback-y900`、`braun`、`wowtype-npu`），板端已有包保留不重编。
- 验收要求：workflow 全在 GitHub-hosted 上跑；公开快照带全部 `.pkg.tar.*`/索引/`.sig`、`SHA256SUMS`、`snapshot-manifest.json`、双语指南和迁移资产；开发 staging 的 `y900-local-sync.path`/`pacman -Sl y900-local`/`pacman -Qu` 正常；不泄露凭据、不 force-push、未经授权不触发无关 CI。

## 遗留未归属文件迁移

从旧的手工部署升级时，若新包接管 `/etc` 或 `/usr/local` 下不属于任何包的文件，`pacman` 会报 `exists in filesystem`。不要用 `--overwrite '*'`，改用 release 自带的 `safe_pacman_install.py`（先正常调用 pacman，只对 `pacman -Qqo` 确认无归属且非目录的冲突路径追加精确 `--overwrite`；若文件归属其他包则中止）：

```bash
sudo python3 safe_pacman_install.py y900-local/y900-porting-services
```

# pacman 双仓库设计、签名与上线验收

> **对外用户迁移指南**见独立中英双语文件 [MIGRATION.md](MIGRATION.md)（随 `dux-kidult226-pacman` 快照发布）。日常软件/内核更新命令见 [../UPDATE.md](../UPDATE.md)。

2027-01-02｜两个 GitHub 源仓库均已上线强制签名 `latest` 快照：`KIDult2226/dux-kidult226-pacman`（`dux-snapshot-2027.01.07`，aarch64 + x86_64 各 8 包）与 `KIDult2226/y900-pacman`（`y900-device-2027.01.02`，18 个设备包）。配套逐包清单：[packages.tsv](packages.tsv)。

---

## 1. 双仓库架构与包映射

### 1.1 按设备选源

| 设备 / 架构 | 启用的项目源 | 默认内容 |
|---|---|---|
| Y900 TB522FU (`aarch64`) | `[dux-aarch64]` + `[y900-device]` | 通用桌面/应用（8 包）+ Y900 设备驱动/策略/服务（18 包） |
| 其它 Arch `aarch64` | `[dux-aarch64]` | 通过非 Y900 验证的通用软件；**绝不启用设备库** |
| Arch `x86_64` | `[dux-x86_64]` | 同一 `dux-kidult226-pacman` Release 中的另一架构数据库；原生构建验证后开放 |
| 开发者/参考机（可选） | `[y900-local]` | 私有 `y900-local-pkgs` 预编译 staging（`file:///srv/y900-local-repo`）；公开设备不需要 |

- **同一个 `dux-kidult226-pacman` Release 同时承载 `aarch64` 与 `x86_64`**：GitHub Release 资产平铺（不使用 `$arch/` 子目录），客户端按源节名选择独立数据库 `dux-aarch64.db` 或 `dux-x86_64.db`；架构专用包不可混库，原生 `any` 包只构一次、两库共享同文件名同摘要。
- 若本期只有 `aarch64` 产物，必须保留上一份可用 `x86_64` 索引，不得用 `arm64` 包替代或发布空库。
- 官方 Arch/ALARM 源照常保留；新 rootfs 将管理块置于官方源之前以确保设备包优先，迁移脚本在 Y900 上同样保持 `[dux-aarch64]` + `[y900-device]` 位于 `[y900-local]` 与官方源之前。

### 1.2 目标态配置样例（新 rootfs 已预置；旧系统请用 `dux-repo-migrate.py` 迁移）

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

镜像文件（`x86_64` 使用独立节名 `[dux-x86_64]` 与 `/etc/pacman.d/dux-x86_64.mirrors`，同一 URL）：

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

境内镜像上线时只更新 `.mirrors` 列表，原样复制签名、索引与包（禁止重跑 `repo-add`；包先行、索引最后）。通用源与设备源不得互填为备用。

### 1.3 当前正式快照包含的包

- **`[dux-aarch64]` / `[dux-x86_64]`（8 包）**：`dux-files-touch`、`dux-gallery`、`dux-plugin-virtualkeyboard`、`dux-plugin-zones`、`dux-qt-runtime-git`、`dux-shell-touch`、`niri-dux-touch`、`quickshell-git`。
- **`[y900-device]`（18 包）**：`braun`、`denial-app-camera`、`dux-camera`、`dux-lenovo-extras`、`gaze-y900`、`gaze-y900-camera-gui`、`power-profiles-daemon`、`scx-scheds-y900`、`tb522fu-camera-isp`、`tb522fu-desktop-policy`、`v4l2loopback-y900`、`wowtype-npu`、`y900-audio-firmware`、`y900-dolby-dap`、`y900-fd-3a`、`y900-ipe-3a`、`y900-plymouth-theme`、`y900-porting-services`。

> 历史冻结盘点（`packages.tsv` 中 28 通用 / 29 设备候选）含暂缓项与未审权项，不代表已全部纳入当前 `latest`。具体来源映射与系统级软件边界如下：

| 维护入口 | 分发决策 |
|---|---|
| `desktop-env-forks` | 桌面栈 7 包同批双架构构建与验证（`qcom-va-driver` 归设备）；去除板级硬编码路径后再向通用设备开放 |
| Y900 主仓库 | 设备策略、PPD、调度器、Plymouth、相机、Gaze、音频、WowType NPU、Lenovo 插件与服务归设备 |
| `linux` | 内核 Release 保留给恢复与 `self-update.sh`，禁止向通用设备推送板级固件 |
| `droidloom` | 当前带板级补丁的包均归设备库；保留 `base→image→runtime` 依赖与用户容器数据 |
| `PiliPlus` / `mark-shot` / `kitty` / `dux-gallery` | 经审计配方各架构一份；`dux-gallery` 模型单独托管，不混入通用库 |
| `Network-Indicator` / `mpv-dux-y900` | 仅提供系统默认值，不写用户家目录；面板 LUT/HDR 与通用 UI 拆分 |
| 私有 `y900-local-pkgs` | 仅作开发 staging，公开教程不依赖它；无再分发权的闭源包不镜像 |
| 完整 / 基础 rootfs | 新镜像已预置双签名源、公钥与首启信任服务；旧镜像按 [MIGRATION.md](MIGRATION.md) 迁移 |

### 1.4 系统级软件边界、版本与冲突

- **内核与固件**：一期沿用 `self-update.sh`；模块/外置 ko/NPU/IRIS/ICP/AON/PM3 配套件按同一 build ID 绑定，禁止仅比 `uname -r` 或添加自动刷写 `boot_b` hook。逐机校准、身份、密钥、人脸模板与运行状态不纳入升级覆盖。
- **DroidLoom**：保留 `cell.json`、Android 数据、用户映射；不在 pacman hook 中重建容器或删镜像数据。
- **版本与重名冲突**：延续包名、epoch（如 `dux-shell-touch` 的 `1:`）、`pkgver`/`pkgrel` 与显式安装原因；同版不得换内容，变更必提 `pkgrel`。与官方同名的 fork（`power-profiles-daemon`、`kitty`、`gnome-clocks`）后续建议独立包名 + 版本化 `provides`/`conflicts`，禁用无条件 `replaces`。
- **可选元包**：`dux-desktop`、`y900-base`、`y900-camera`、`y900-android` 仅用于主动选择或新装，迁移不强装全家桶。

---

## 2. 仓库密钥与签名方案

两个仓库各自使用独立的 OpenPGP 密钥（UID：`KIDult226 <kidult226@gmail.com>`，Ed25519，10 年有效期至 2036-12-29 UTC）。主密钥仅具备 **Certify** 能力（离线保管），签名子密钥仅具备 **Sign** 能力（存于 GitHub Actions Secrets）。

| 仓库 | 主密钥指纹（用户核对） | 签名子密钥指纹 | GitHub Actions Secrets |
|---|---|---|---|
| `dux-kidult226-pacman` | `9EF89E1A74CF61579F5C2D1A8A1D43BE97D62A27` | `D029A9F414DD1AEB120653E511A610F9D228AC2D` | `DUX_PACMAN_SIGNING_KEY`、`DUX_PACMAN_SIGNING_PASSPHRASE` |
| `y900-pacman` | `FA4AD3B58D3840EC887B830A17631ED838728863` | `90BECBA4E924D053C21C0F274C88154EE170427E` | `Y900_PACMAN_SIGNING_KEY`、`Y900_PACMAN_SIGNING_PASSPHRASE` |

- 公钥副本位于主仓库 `docs/pacman/keys/` 及各源仓库 `keys/`（仅含公钥，不含私钥）。主私钥、恢复备份、撤销证书与口令保存在维护者离线 NAS（0700/0600，不入 Git）；Actions Secret 中仅存无主私钥的签名子密钥（`sec#`）。
- **签哪些文件**：每个 `.pkg.tar.zst`/`.xz`、两架构的 `.db` 与 `.files`、`SHA256SUMS`、`snapshot-manifest.json` / `candidate-manifest.json` / `stack.json` 均生成分离签名 `.sig` 与 `signature-manifest.json`。
- **客户端强制策略**：`SigLevel = PackageRequired DatabaseRequired TrustedOnly`；禁止 `Optional TrustAll` 与 `Never`。首次信任由用户核对完整主密钥指纹后导入并本地签名（新 rootfs 在首启自动执行相同导入与 `--lsign-key`）：

```bash
gpg --show-keys --with-fingerprint <repo>.asc
sudo pacman-key --add <repo>.asc
sudo pacman-key --lsign-key <完整主密钥指纹>
```

### 发布契约（两段式，非自动回流）

1. **生产仓构建**：`desktop-env-forks/build-all.yml`、`dux-gallery/release.yml`、`y900-device-support-*` 在 GitHub-hosted runner 干净构建，私钥绝不进入生产构建仓库。
2. **更新清单 + 手动快照**：在目标 pacman 仓库更新 `snapshot-sources.json` 固定的来源 tag 与包名，再手动触发 `publish-snapshot.yml`（`release_tag` 使用新 tag，绝不覆盖旧 Release）。
3. **签名与验收**：工作流校验源摘要与 `.PKGINFO`、按架构 `repo-add`、签名全部资产、先在 draft 上传并核对远端 digest 后才发布 `latest`。发布后匿名下载并用主仓库公钥在独立 `GNUPGHOME` 验签。
4. 早期候选 `candidate-2027.01.01.4`（`sign-release.yml`）仅保留作历史验证记录。

---

## 3. 迁移工具契约与上线验收清单

迁移工具 `dux-repo-migrate.py` 随 `dux-kidult226-pacman` 最新快照与双语 [MIGRATION.md](MIGRATION.md)、两把公钥及 `.sig` 一同发布：

| 子命令 | 当前契约 |
|---|---|
| `dux-repo-migrate.py plan` | 无需 root；只读检测平台/密钥/配置，生成脱敏计划 JSON 与摘要（不泄露原始 `pacman.conf`） |
| `apply --plan <摘要>` | 提权复核输入，先 0700 备份配置，再仅切源并跑 `pacman -Sy`（失败自动回滚配置）；不升级/删除/降级任何包 |
| `verify` | 复核配置、密钥信任与同步索引/签名 |
| `rollback --id <编号>` | 恢复换源前配置与镜像文件，检测后续编辑；不删已信任公钥、不降级包 |
| `upgrade-plan` / `upgrade` | 暂不纳入脚本；首次 `-Syu` 由用户按 [MIGRATION.md](MIGRATION.md) 单独确认执行 |

### 已完成的验证（2027-01-02）

- **隔离索引与签名测试**：临时 DBPath + 独立 GPG 密钥环验证签名拒绝与 `pacman -Sl/-Si/-Fl` 元数据。
- **正式快照验收**：匿名下载 `dux-snapshot-2027.01.07` 与 `y900-device-2027.01.02`，核对 GitHub digest、`SHA256SUMS` 与主仓库公钥验签。
- **Y900 真机迁移与 `-Syu`**：备份旧配置与 keyring → 信任公钥 → `plan/apply/verify` 替换旧 `[y900]` 并保留 `[y900-local]` → 单独执行 `pacman -Syu` 升级 26 包（含 `dux-gallery 0.1.1-1 → 0.1.3-1`），`pacman -Qk` 0 缺失、`systemctl --failed` 为 0。
- **本机 x86_64 迁移验收（CachyOS）**：启用 `[dux-x86_64]` 并安装/升级全部 8 个 x86_64 包，无移除/替换，`pacman -Qk` 0 缺失，`niri validate`/`dms doctor`/`niri --version`/`qs --version` 正常，运行中 `niri.service`/`dms.service` 保持 active。
- **新 rootfs 链路**：`y900-rootfs-20270102` 与 `rootfs-base-20270102-pacman` 已预置签名源管理块、公钥与首启信任服务；旧无 pacman 仓库 rootfs Release 已移除。

### 分阶段开放与待完成项

| 阶段 | 放行条件 | 当前状态 |
|---|---|---|
| 0 盘点 | 对照 `packages.tsv`、官方仓库、许可与隐私边界；修正旧下载入口 | 已完成 |
| 1 GitHub 候选 | 双架构 `.db` 分别校验、摘要与 `.sig` 全通过、匿名 GET 回验 | 已上线 `latest` |
| 2 离线演练 | 冻结镜像、基础系统、手装机、普通 ARM64、x86_64 演练与幂等/回滚 | 主机与 x86_64 已验证 |
| 3 小范围实机 | 独立测试机验证换源、升级、恢复、重启与各硬件子系统 | Y900 迁移/`-Syu` 已验；完整回退与重启后回归按需续验 |
| 4 正式上线 | 工具、公钥指纹、双语指南上线；新镜像默认签名源 | 已上线；建议旧渠道至少保留 90 天窗口 |
| 5 境内镜像 | 境内实测匿名下载、Range、签名一致性，只改 `.mirrors` | 待开展 |

故障注入必测覆盖：签名缺失/错误、旧快照重放、两库不同步、缺失 `x86_64`、磁盘满、重复节、锁占用、epoch、未归属文件、用户定制 `IgnorePkg`、旧 PPD 被官方包替换、分阶段中断与升级后恢复。

## English summary

- `KIDult2226/dux-kidult226-pacman` serves both `[dux-aarch64]` and `[dux-x86_64]` (8 universal/Dux packages) from a single release; `KIDult2226/y900-pacman` serves `[y900-device]` (18 Y900 packages). Both enforce `SigLevel = PackageRequired DatabaseRequired TrustedOnly` using dedicated Ed25519 keys (offline Certify master keys, Actions-only Sign subkeys).
- Fingerprints: `dux-kidult226-pacman` primary `9EF89E1A74CF61579F5C2D1A8A1D43BE97D62A27` (subkey `D029A9F414DD1AEB120653E511A610F9D228AC2D`); `y900-pacman` primary `FA4AD3B58D3840EC887B830A17631ED838728863` (subkey `90BECBA4E924D053C21C0F274C88154EE170427E`).
- Existing-system migration steps and bilingual CLI guide live in [MIGRATION.md](MIGRATION.md). Publishing uses a two-stage flow: production release → pin tag in `snapshot-sources.json` → manual `publish-snapshot.yml`.

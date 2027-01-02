# pacman 仓库签名方案（已确认并启用密钥）

2027-01-02。配套 [双仓库设计](README.md) · [中英双语迁移指南](MIGRATION.md) · [上线验收](ROLLOUT.md)。正式签名快照 `dux-snapshot-2027.01.02` 与 `y900-device-2027.01.02` 已发布为 `latest`；迁移工具与双语指南随 `dux-snapshot-2027.01.03` 起随附。`candidate-2027.01.01.4` 仅保留为历史预发布验证。

## 已生成的仓库密钥

两个仓库各自使用独立的 OpenPGP 密钥（UID 均为 `KIDult226 <kidult226@gmail.com>`，Ed25519，创建时设 10 年有效期，至 2036-12-29 UTC）。主密钥只具备 Certify 能力，签名子密钥只具备 Sign 能力；签名子密钥的有效期同为 10 年。

| 仓库 | 主密钥指纹（用户需核对的指纹） | 签名子密钥指纹 |
|---|---|---|
| `dux-kidult226-pacman` | `9EF89E1A74CF61579F5C2D1A8A1D43BE97D62A27` | `D029A9F414DD1AEB120653E511A610F9D228AC2D` |
| `y900-pacman` | `FA4AD3B58D3840EC887B830A17631ED838728863` | `90BECBA4E924D053C21C0F274C88154EE170427E` |

公钥文件同时存放在以下位置，均只包含公钥：

- 主仓库 `docs/pacman/keys/y900-pacman.asc`
- 各源仓库 `keys/y900-pacman.asc` 与 README

主密钥私钥、完整恢复备份、撤销证书和口令保存在维护者的 NAS 离线目录中（权限 0700/0600，不进入 Git，不在本文公开）。GitHub Actions 只保存对应的签名子密钥与口令，不能导出主密钥。密钥由本机隔离 GNUPGHOME 生成；导出签名子密钥后已在干净密钥环中验证：`sec#`（无主私钥）且签名/验签成功。

GitHub Actions Secret 名称：

- `dux-kidult226-pacman`：`DUX_PACMAN_SIGNING_KEY`、`DUX_PACMAN_SIGNING_PASSPHRASE`
- `y900-pacman`：`Y900_PACMAN_SIGNING_KEY`、`Y900_PACMAN_SIGNING_PASSPHRASE`

## 签哪些文件与客户端策略

正式 Release 的每份资产都要有对应分离签名 `.sig`：

- 每个 `.pkg.tar.zst` / `.pkg.tar.xz` 包；
- `dux-aarch64.db`、`dux-x86_64.db`、`y900-device.db` 及对应 `.files`；
- `SHA256SUMS`、`candidate-manifest.json` / `stack.json` 和发布清单。

正式客户端配置：

```ini
[dux-aarch64]
SigLevel = PackageRequired DatabaseRequired TrustedOnly
Include = /etc/pacman.d/dux-aarch64.mirrors

[y900-device]
SigLevel = PackageRequired DatabaseRequired TrustedOnly
Include = /etc/pacman.d/y900-device.mirrors
```

x86_64 只启用 `[dux-x86_64]`。禁止使用 `Optional TrustAll`、`Never`。首次信任必须由用户核对完整主密钥指纹后导入公钥：

```bash
gpg --show-keys --with-fingerprint y900-pacman.asc
sudo pacman-key --add y900-pacman.asc
sudo pacman-key --lsign-key <完整主密钥指纹>
```

## 签名发布链路

1. 源码/构建仓库只产出未签名包和构建证据；签名私钥不进入 `desktop-env-forks`、`Y900-13-...` 等构建仓库。
2. 分发仓库提供 `.github/workflows/sign-release.yml`（手动触发，输入已有候选 Release tag）：下载资产、校验 `SHA256SUMS`、核对签名子密钥指纹、为包/索引/清单生成 `.sig`、回验并上传 `.sig` 与 `signature-manifest.json`。
3. 正式发布时，候选 Release 必须在签名并通过独立 pacman 回验后才转为正式版；已发布正式资产禁止覆盖，轮换时发新版本。
4. 主密钥和撤销证书继续离线保管；签名子密钥到期或泄露时发布新公钥/新索引并通知用户更新 keyring。当前签名子密钥有效期较长，建议提前规划轮换。
5. 公钥指纹同时在主仓库文档、两个源仓库 README 和后续迁移工具发布说明中公布，避免只信任下载页上的同源新钥。

## 已完成的签名工作流验证

`dux-kidult226-pacman` 的候选 `candidate-2027.01.01.4` 已通过 GitHub Actions `sign-release.yml`（运行成功）签名：20 个资产（14 个包、2 份 `.db`、2 份 `.files`、`SHA256SUMS`、`candidate-manifest.json`）的分离签名与 `signature-manifest.json` 已上传，并在独立 GNUPGHOME 中用主仓库公钥全部验签通过。该候选仍保持 prerelease，`/releases/latest` 不指向它；正式发布需迁移工具与独立验收完成后再从签名候选提升。

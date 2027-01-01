# pacman 仓库签名方案（提议，待确认）

2027-01-01。配套 [双仓库设计](README.md) · [迁移指南](MIGRATION.md) · [上线验收](ROLLOUT.md)。当前 `dux-kidult226-pacman` 的 `candidate-2027.01.01.4` 是未签名预发布候选，禁止用作正式源。

## 推荐方案：每个仓库独立密钥 + CI 只持有签名子密钥

推荐为两个分发仓库分别建立独立的 OpenPGP 密钥，避免一个仓库的 CI 凭据泄露后能替另一个仓库签名：

| 用途 | 密钥 | 谁接触私钥 |
|---|---|---|
| `dux-kidult226-pacman`（通用 aarch64 + x86_64） | Dux 通用仓库主密钥 + 签名子密钥 | 主密钥离线保存；仅签名子密钥及口令进入 `dux-kidult226-pacman` GitHub Actions Secret |
| `y900-pacman`（Y900 设备源） | Y900 仓库主密钥 + 签名子密钥 | 主密钥离线保存；仅签名子密钥及口令进入 `y900-pacman` GitHub Actions Secret |

默认参数建议：Ed25519（若需最保守的老工具兼容可用 RSA 4096 4096 位）；主密钥只做 Certify，有效期 3–5 年；仓库签名子密钥有效期 1 年，按年轮换。主私钥、撤销证书和离线备份不进 GitHub、不进构建机常驻目录。UID 可使用项目身份，最终由维护者确认；公钥指纹通过主仓库文档、两个仓库 README 和迁移工具公告多渠道核对。

不推荐把两仓库合并为一套密钥：GnuPG 的同一主密钥下多个子密钥都被 pacman 信任，通用仓库 CI 被攻破即可签发 Y900 设备包。也不推荐把主密钥直接放进 GitHub Secret 或把未加密私钥提交到仓库。

## 签哪些文件与客户端策略

每个正式 Release 的每份资产都要有对应分离签名 `.sig`：

- 每个 `.pkg.tar.zst` / `.pkg.tar.xz` 包；
- `dux-aarch64.db`、`dux-x86_64.db`、`y900-device.db` 及对应 `.files`（pacman 必验 db，工具也应可验证 `.files`）；
- `SHA256SUMS`、`candidate-manifest.json` / 发布清单等人工核对文件。

客户端正式配置：

```ini
[dux-aarch64]
SigLevel = PackageRequired DatabaseRequired TrustedOnly
Include = /etc/pacman.d/dux-aarch64.mirrors

[y900-device]
SigLevel = PackageRequired DatabaseRequired TrustedOnly
Include = /etc/pacman.d/y900-device.mirrors
```

x86_64 只启用 `[dux-x86_64]`。禁止使用 `Optional TrustAll`、`Never` 或下载页同源公钥作为信任起点。首次信任必须由用户用独立渠道核对完整指纹后，通过 `pacman-key --add` + `pacman-key --lsign-key` 导入；迁移工具的引导包本身也必须可通过该指纹核验。公钥更新/轮换需同时保留旧公钥直到所有支持版本完成更新，并提供撤销证书处理流程。

## 签名发布链路

1. 源码/构建仓库只产出 unsigned 包和构建证据；签名私钥不进入 `desktop-env-forks`、`Y900-13-...` 等构建仓库。
2. 聚合工作流在对应分发仓库受保护环境运行：下载固定 source Release、核对 SHA256/包名/版本/架构，重跑 `repo-add` 生成各架构数据库。
3. 在临时 `GNUPGHOME` 导入签名子密钥（secret 只以受限文件传入，`--pinentry-mode loopback`，脚本不得 `set -x`/打印），分别签名包、`.db`、`.files` 和清单；`repo-add --sign` 或签名后再校验。
4. 删除临时密钥环（`gpgconf --kill gpg-agent`、清理临时目录）；回下载验证所有 `.sig` 有效后才把候选转为正式 Release / 更新 `latest`。正式 Release 已发布资产禁止覆盖，轮换时发新版本并保留旧版验证路径。
5. 建议给仓库配置受保护的 GitHub Environment 和分支保护，签名工作流只在受审分支/标签手动触发；轮换时撤销旧子密钥、发布新公钥和新索引，再通知用户更新 keyring。

## 如何最终确定参数

需要维护者拍板的事项只有几项：

1. 是否采用“每个仓库独立密钥”（推荐）还是暂用一套密钥；
2. 密钥生成位置：建议在离线/可信主机生成主密钥并保存撤销证书，只导出签名子密钥给 GitHub Secret；是否由本机生成、生成后的离线保管位置；
3. 维护者 UID/联系邮箱、密钥有效期、是否设置口令（建议设置，口令保存在密码管理器）；
4. 公钥指纹的“独立可信渠道”具体是哪些（主仓库 README + 两个源仓库 + 迁移工具发布说明/签名）。

确认上述四项后，先生成密钥与 `docs/pacman/SIGNING.md` 中的发布脚本，再实现分发仓库签名工作流；在此之前候选索引保持未签名预发布状态。
# 板端自更新（入口页）

完整命令、手动等价步骤、验收与回退已合并到 **[REPRODUCE.md 2.10](REPRODUCE.md#210-板端自更新release-直装与回退)**；执行脚本见 [`flash/arch/board/self-update.sh`](../flash/arch/board/self-update.sh)。

脚本默认从 [`KIDult2226/linux` Releases](https://github.com/KIDult2226/linux/releases) 自动挑出最新且资产完整的非草稿 release（须同时带 portable `boot_b`、`Image`、`modules.tar.gz`、DTB、userspace tar、NPU/IRIS/相机/AON/PM3 companion 与 `SHA256SUMS`），不写死日期 tag；全量更新会一并安装 companion 和对应内核的 NPU bundle：

```bash
sudo bash flash/arch/board/self-update.sh --plan
```

需要固定版本时传 `RELEASE_TAG=<tag>`；`REPO=<owner/repo>` 可覆盖仓库。运行内核已匹配、只想补 companion 时用 `--companions-only`。

# 给板端会话的自更新请求

完整步骤见 [REPRODUCE.md 2.10](REPRODUCE.md#210-板端自更新release-直装与回退)。直接复制以下内容发给联网、运行 Arch 的 Y900 会话：

```text
请读取 y900-porting 仓库 docs/REPRODUCE.md 的 2.10 节，在本机（Y900 平板，联网）执行板端自更新。
默认从 KIDult2226/linux 的最新完整 release 安装（脚本按资产自动筛选同时含 portable boot_b、Image、
modules、DTB、userspace、companion 服务/脚本与 SHA256SUMS 的非草稿 release；不要写死日期 tag；
固定版本用 RELEASE_TAG=<tag>，覆盖仓库用 REPO=<owner/repo>）。

1) 克隆 y900-porting 到 /tmp/y900-porting，先以 root 运行
   `bash flash/arch/board/self-update.sh --plan` 核对选中的 release 和资产名；
   确认无误再以 root 运行 `bash flash/arch/board/self-update.sh`。
   脚本会下载并校验 SHA256SUMS，备份当前 boot_b/Image/DTB/旧模块/userspace/companion，
   安装新文件并生成 NPU bundle、IRIS/相机/AON/PM3 helper 与服务，最后回读核验 boot_b。
   看到 SELF-UPDATE STAGED AND VERIFIED 后再重启；失败不要反复覆盖 boot_b。
   内核已匹配、只缺 companion 时改用 `bash flash/arch/board/self-update.sh --companions-only`。
2) 重启后检查：uname -a、modinfo tb522fu_pen_charger、模块参数、
   /sys/class/power_supply/tb522fu_stylus 与 UPower、pen-charge-status、
   NVTCapacitivePen 分辨率（ABS_X/Y≈140，TILT=57）、三路 GPIO IRQ、
   camera/IRIS/AON 服务、NPU activate verify、zramctl/free/sysctl vm.min_free_kbytes、
   内存压力服务、systemctl --failed 和 dmesg；并确认 rootfs 已扩满实际 userdata 容量。
3) 回报结果、boot ID、实际 release tag/资产名和异常；失败按 REPRODUCE 2.10 用
   /var/lib/tb522fu/self-update-<tag>/boot_b.old.img 回退。
```

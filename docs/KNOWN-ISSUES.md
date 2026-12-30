# 已知问题与规避（Y900 / TB522FU）

[返回 Hub](../README.md) · [硬件矩阵](HARDWARE-MATRIX.md) · [复现教程](REPRODUCE.md) · [还原常见坑](RESTORE-PITFALLS.md)

## ISSUE-1：`ath12k` / WCN7850 长时 `s2idle` 唤醒后 Wi-Fi 失联，后续唤醒卡约 20 秒

- **报告**：[`KIDult2226/y900-porting#1`](https://github.com/KIDult2226/y900-porting/issues/1)
- **首发环境**：`7.4.0-rc7-tb522fu-loom10 #86`（2026-12-24），boot `db757025-af17-4c40-984d-bacf4f3e3a79`。
- **现象**：`wlp1s0`（`ath12k` / WCN7850 PEACH）在 2 小时 22 分钟 `s2idle` 唤醒后报 `mhi0 ... SYS ERROR` / `RAMDUMP`、`failed to set mhi state: RESUME(7)`、`failed to wakeup from wow: -108`，NetworkManager 重试后放弃，只能重启。之后每次挂起恢复还会多等约 20 秒（`ATH12K_RESET_TIMEOUT_HZ`）。
- **根因**：休眠时若 `wiphy.wowlan_config` 非空，`ath12k` 走 `ath12k_wow_op_suspend` 保留 WoW；该卡在 SM8750 上无法靠 WoWLAN 魔术包唤醒，长时间休眠后固件 RAMDUMP。恢复失败时 `ath12k_core_restart()` 没调 `complete(&ab->restart_completed)`，下一次 `resume` 在 `ath12k_hif_power_up()` 失败后仍会等满 20 秒。
- **修复与规避**：
  - 内核 `KIDult2226/linux` `y900/loom10` 提交 `ffd85b64a`：新增 `ath12k.wowlan_enable` 参数（设为 `0` 时拒绝 WoWLAN 并回退普通挂起），并在 power-up/recovery 失败时立即 complete `restart_completed`。
  - `y900-porting-services`（公开 release 现为 `1.0.0-25`）和内核 release 的 userspace tar 都包含 `/etc/modprobe.d/90-y900-ath12k.conf`（`options ath12k wowlan_enable=0`）与 `/usr/lib/systemd/system-sleep/00-y900-ath12k-wowlan-disable`（挂起前清空运行时 WoWLAN 配置的兜底钩子）。
  - 日常保持 WoWLAN 关闭；如需临时试验，可写 `/sys/module/ath12k/parameters/wowlan_enable=1` 并重载模块。
- **验收命令**：

  ```bash
  cat /sys/module/ath12k/parameters/wowlan_enable          # 期望 N
  iw phy phy0 wowlan show 2>&1 | head -3                  # 应不支持或被拒绝
  # 设好 RTC 兜底后 suspend，唤醒后核对：
  journalctl -b -k --no-pager | grep -Ei 'ath12k|mhi|PM: suspend|reconfigure' | tail -40
  nmcli -f DEVICE,STATE,CONNECTION device status
  ```

- **状态**：内核补丁 `ffd85b64a` 已并入 `y900/loom10` 并进入后续内核 release（最新可用版本见 [`linux` Releases](https://github.com/KIDult2226/linux/releases)），配套用户态配置已随 `y900-device-support-20261230` 分发；真实长时 `s2idle` 复验仍以实机结果为准。

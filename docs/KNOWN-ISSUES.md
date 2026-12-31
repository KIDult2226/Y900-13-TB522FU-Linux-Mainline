# 已知问题与规避（Y900 / TB522FU）

[返回 Hub](../README.md) · [硬件矩阵](HARDWARE-MATRIX.md) · [复现教程](REPRODUCE.md) · [还原常见坑](RESTORE-PITFALLS.md)

## ISSUE-1：`ath12k` / WCN7850 长时 `s2idle` 唤醒后 Wi-Fi 失联，后续唤醒卡约 20 秒

- **报告**：[`KIDult2226/Y900-13-TB522FU-Linux-Mainline#1`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/issues/1)
- **首发环境**：`7.4.0-rc7-tb522fu-loom10 #86`（2026-12-24），boot `db757025-af17-4c40-984d-bacf4f3e3a79`。
- **现象**：`wlp1s0`（`ath12k` / WCN7850 PEACH）在 2 小时 22 分钟 `s2idle` 唤醒后报 `mhi0 ... SYS ERROR` / `RAMDUMP`、`failed to set mhi state: RESUME(7)`、`failed to wakeup from wow: -108`，NetworkManager 重试后放弃，只能重启。之后每次挂起恢复还会多等约 20 秒（`ATH12K_RESET_TIMEOUT_HZ`）。
- **根因**：休眠时若 `wiphy.wowlan_config` 非空，`ath12k` 走 `ath12k_wow_op_suspend` 保留 WoW；该卡在 SM8750 上无法靠 WoWLAN 魔术包唤醒，长时间休眠后固件 RAMDUMP。恢复失败时 `ath12k_core_restart()` 没调 `complete(&ab->restart_completed)`，下一次 `resume` 在 `ath12k_hif_power_up()` 失败后仍会等满 20 秒。
- **修复与规避**：
  - 内核 `KIDult2226/linux` `y900/loom10` 提交 `ffd85b64a`：新增 `ath12k.wowlan_enable` 参数（设为 `0` 时拒绝 WoWLAN 并回退普通挂起），并在 power-up/recovery 失败时立即 complete `restart_completed`。
  - `y900-porting-services`（公开 release 现为 `1.0.0-26`）和内核 release 的 userspace tar 都包含 `/etc/modprobe.d/90-y900-ath12k.conf`（`options ath12k wowlan_enable=0`）与 `/usr/lib/systemd/system-sleep/00-y900-ath12k-wowlan-disable`（挂起前清空运行时 WoWLAN 配置的兜底钩子）。
  - 日常保持 WoWLAN 关闭；如需临时试验，可写 `/sys/module/ath12k/parameters/wowlan_enable=1` 并重载模块。
- **验收命令**：

  ```bash
  cat /sys/module/ath12k/parameters/wowlan_enable          # 期望 N
  iw phy phy0 wowlan show 2>&1 | head -3                  # 应不支持或被拒绝
  # 设好 RTC 兜底后 suspend，唤醒后核对：
  journalctl -b -k --no-pager | grep -Ei 'ath12k|mhi|PM: suspend|reconfigure' | tail -40
  nmcli -f DEVICE,STATE,CONNECTION device status
  ```

- **状态**：内核补丁 `ffd85b64a` 已并入 `y900/loom10` 并进入后续内核 release（最新可用版本见 [`linux` Releases](https://github.com/KIDult2226/linux/releases)），配套用户态配置已随 `y900-device-support-20261230` 分发（参考机实查 `wowlan_enable=N`、`iw phy phy0 wowlan show` 返回 `-95`）；真实长时 `s2idle` 复验仍以实机结果为准。

## ISSUE-2：开机偶发 `pmic_glink` 绑定晚于 ADSP `charger_pd`，导致 `-110` 超时并触发 `hung_task_panic`

- **报告**：[`KIDult2226/Y900-13-TB522FU-Linux-Mainline#2`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/issues/2)
- **现象与根因**：
  - `flash/arch/overlay/etc/modules-load.d/tb522fu.conf` 原先将 `qcom_q6v5_pas` 排在 `qcom_battmgr` 前，且未列出 `i2c_qcom_geni`、`wcd939x_usbss`、`pmic_glink`、`pmic_glink_altmode`、`ucsi_glink`；
  - `/pmic-glink/connector@0` 与 `typec-mux@e`（`wcd939x_usbss`）存在 DT 循环依赖，可能引发 `-EPROBE_DEFER`；
  - `drivers/power/supply/qcom_battmgr.c` 在 `qcom_battmgr_bat_sm8350_update()` 使用不可中断 `mutex_lock(&battmgr->lock)`，在 `hung_task_panic=1` 下堆积可触发重启。
  - 注：参考机本次启动（`#190`）`charger_pd` 通知同样早于 `pmic_glink` 绑定日志 24 s，但电量与充放电正常，说明实际卡死窗口比“晚绑定即必崩”更窄。
- **已落地缓解**：已调整 `flash/arch/overlay/etc/modules-load.d/tb522fu.conf`，将 `i2c_qcom_geni`、`wcd939x_usbss`、`pmic_glink`、`pmic_glink_altmode`、`ucsi_glink`、`qcom_battmgr` 置于 `qcom_q6v5_pas` 之前。已有系统需同步更新 `/etc/modules-load.d/tb522fu.conf`。
- **待跟进**：内核侧 `charger_pd` 先上线时的重握手/`mutex_lock_interruptible()` 短路保护仍待排查，issue 暂保持 open。

## ISSUE-4：Mesa `freedreno` 在 Adreno 830（A8xx）上存在 autotune fence 堆内存泄漏，且旧 `IgnorePkg` 阻断升级

- **报告**：[`KIDult2226/Y900-13-TB522FU-Linux-Mainline#4`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/issues/4)
- **根因**：Mesa `fd6_fence_write()` 在 A7xx/A8xx 上误用 `FD_CACHE_CLEAN` 导致 `at->results->fence` 停在 `0`，每个 OpenGL batch 泄漏约 112 B `fd_batch_result`；上游已由 `f968168a7cc9`（MR `!47597`，`26.3` 分支 `c98528e8` / `mesa 26.3.3`）改为 `FD_CACHE_FLUSH_TS`。
- **修复与实机验证（2026-12-30）**：
  - `tb522fu-desktop-policy` 升至 `20261230-1`，从 `/etc/pacman.d/tb522fu.conf` 的 `IgnorePkg` 移除 `mesa vulkan-freedreno vulkan-mesa-implicit-layers`（保留 `upower`），同步更新 `packages/tb522fu-desktop-policy/` 与 `configs/y900/system/etc/pacman.d/tb522fu.conf`。
  - 参考机通过 `pacman -U` 安装 `tb522fu-desktop-policy 20261230-1` 并执行 `sudo pacman -S extra/mesa extra/vulkan-freedreno extra/vulkan-mesa-implicit-layers`，由 `1:27.0.0_devel.20261213.ga2307d8a-*` 切换至 **`1:26.3.3-1`**（三包 `pacman -Qkk` 均为 0 altered）。
  - 实查 `eglinfo -B`（OpenGL 4.6 / ES 3.2 `Mesa 26.3.3-arch1.1`）、`vulkaninfo --summary`（`Turnip Adreno (TM) 830v1`, `Mesa 26.3.3-arch1.1`）、`vainfo`（Iris V4L2）、`ife980-fd-hw --gpu-selftest`（`FD_GPU_SELFTEST_PASS`）均通过，`systemctl --failed` 为 0。
  - 注：当前已运行的 `niri`/`dms` 进程仍映射旧 `libgallium-27.0.0-devel.so (deleted)`，需注销或重启后完全切换；尚未做 120 Hz 持续交互堆泄漏长稳压测。

## ISSUE-5：Bluetooth `hci0` 未注册进 `mgmt`（缺每机 `local-bd-address` / `qca_bdaddr`）

- **报告**：[`KIDult2226/Y900-13-TB522FU-Linux-Mainline#5`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/issues/5)
- **现状与配置**：公共 DTS（`KIDult2226/linux` `y900/loom10` `arch/arm64/boot/dts/qcom/sm8750-lenovo-y900-acm.dts`）不硬编码 `local-bd-address`（避免多机撞 MAC）。必须配置本机原厂地址：
  - 主路径：`/etc/modprobe.d/90-tb522fu-bluetooth.conf`（`root:root 0600`，模板见 `configs/y900/system/etc/modprobe.d/90-tb522fu-bluetooth.conf.example`），设置 `options hci_uart qca_bdaddr=XX:XX:XX:XX:XX:XX`。
  - 备选：`tb522fu-bluetooth-address@.service` + `/etc/tb522fu/bluetooth-address`（经 MGMT `0x0039` 注入）。
  - 已将 `docs/REPRODUCE.md` 中的蓝牙地址说明从“可选但推荐”修正为“必配”。
- **勘误**：DT 中 `max-speed` 原始字节 `00 7a 12 00` 按 DT 标准大端解析为 `0x007a1200 = 8000000`（并非小端 `1210880`），且 `drivers/bluetooth/hci_qca.c` 的 `qca_get_baudrate_value()` 已支持 `case 8000000: return QCA_BAUDRATE_8000000;`，无需改回 `3200000`。runtime FDT（`164293` B）大于 release DTB（`160832` B）属引导器追加节点所致。
- **待查**：手动 `serdev` `unbind/bind` 偶发 `tx_ibs_state=0` 卡死尚未在参考机复现。

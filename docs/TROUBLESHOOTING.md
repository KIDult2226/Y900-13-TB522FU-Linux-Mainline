# 故障排查：已知问题与还原常见坑（Y900 / TB522FU）

[返回 Hub](../README.md) · [完整首装](FULL-ROOTFS.md) · [日常更新](UPDATE.md) · [复现教程](REPRODUCE.md) · [硬件矩阵](hardware/MATRIX.md)

本页合并了仓库已追踪的已知问题（`ISSUE-*`）与其它 Y900 用户还原时的现场踩坑对照。不要把临时 workaround 当作所有版本的默认配置；先核对当前内核与包版本。

## 1. 已追踪的已知问题（ISSUE）

### ISSUE-1：`ath12k` / WCN7850 长时 `s2idle` 唤醒后 Wi-Fi 失联，后续唤醒卡约 20 秒

- **报告**：[`KIDult2226/Y900-13-TB522FU-Linux-Mainline#1`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/issues/1)
- **首发环境**：`7.4.0-rc7-tb522fu-loom10 #86`（2026-12-24），boot `db757025-af17-4c40-984d-bacf4f3e3a79`。
- **现象**：`wlp1s0`（`ath12k` / WCN7850 PEACH）在 2 小时 22 分钟 `s2idle` 唤醒后报 `mhi0 ... SYS ERROR` / `RAMDUMP`、`failed to set mhi state: RESUME(7)`、`failed to wakeup from wow: -108`，NetworkManager 重试后放弃，只能重启。之后每次挂起恢复还会多等约 20 秒（`ATH12K_RESET_TIMEOUT_HZ`）。
- **根因**：休眠时若 `wiphy.wowlan_config` 非空，`ath12k` 走 `ath12k_wow_op_suspend` 保留 WoW；该卡在 SM8750 上无法靠 WoWLAN 魔术包唤醒，长时间休眠后固件 RAMDUMP。恢复失败时 `ath12k_core_restart()` 没调 `complete(&ab->restart_completed)`，下一次 `resume` 在 `ath12k_hif_power_up()` 失败后仍会等满 20 秒。
- **修复与规避**：
  - 内核 `KIDult2226/linux` `y900/loom10` 提交 `ffd85b64a`：新增 `ath12k.wowlan_enable` 参数（设为 `0` 时拒绝 WoWLAN 并回退普通挂起），并在 power-up/recovery 失败时立即 complete `restart_completed`。
  - `y900-porting-services` 和内核 release 的 userspace tar 都包含 `/etc/modprobe.d/90-y900-ath12k.conf`（`options ath12k wowlan_enable=0`）与 `/usr/lib/systemd/system-sleep/00-y900-ath12k-wowlan-disable`（挂起前清空运行时 WoWLAN 配置的兜底钩子）。
  - 日常保持 WoWLAN 关闭；临时试验可写 `/sys/module/ath12k/parameters/wowlan_enable=1` 并重载模块。
- **验收命令**：

  ```bash
  cat /sys/module/ath12k/parameters/wowlan_enable          # 期望 N
  iw phy phy0 wowlan show 2>&1 | head -3                  # 应不支持或被拒绝
  journalctl -b -k --no-pager | grep -Ei 'ath12k|mhi|PM: suspend|reconfigure' | tail -40
  nmcli -f DEVICE,STATE,CONNECTION device status
  ```

- **状态**：内核补丁与用户态配置已合入并发布（参考机实查 `wowlan_enable=N`、`iw phy phy0 wowlan show` 返回 `-95`）；真实长时 `s2idle` 复验仍以实机结果为准。

### ISSUE-2：开机偶发 `pmic_glink` 绑定晚于 ADSP `charger_pd`，导致 `-110` 超时并触发 `hung_task_panic`

- **报告**：[`KIDult2226/Y900-13-TB522FU-Linux-Mainline#2`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/issues/2)
- **现象与根因**：
  - `flash/arch/overlay/etc/modules-load.d/tb522fu.conf` 原先将 `qcom_q6v5_pas` 排在 `qcom_battmgr` 前，且未列出 `i2c_qcom_geni`、`wcd939x_usbss`、`pmic_glink`、`pmic_glink_altmode`、`ucsi_glink`；
  - `/pmic-glink/connector@0` 与 `typec-mux@e`（`wcd939x_usbss`）存在 DT 循环依赖，可能引发 `-EPROBE_DEFER`；
  - `drivers/power/supply/qcom_battmgr.c` 在 `qcom_battmgr_bat_sm8350_update()` 使用不可中断 `mutex_lock(&battmgr->lock)`，在 `hung_task_panic=1` 下堆积可触发重启。
  - 注：参考机本次启动（`#190`）`charger_pd` 通知同样早于 `pmic_glink` 绑定日志 24 s，但电量与充放电正常，实际卡死窗口比“晚绑定即必崩”更窄。
- **已落地缓解**：已调整 `flash/arch/overlay/etc/modules-load.d/tb522fu.conf`，将 `i2c_qcom_geni`、`wcd939x_usbss`、`pmic_glink`、`pmic_glink_altmode`、`ucsi_glink`、`qcom_battmgr` 置于 `qcom_q6v5_pas` 之前。已有系统需同步更新 `/etc/modules-load.d/tb522fu.conf`。
- **待跟进**：内核侧 `charger_pd` 先上线时的重握手/`mutex_lock_interruptible()` 短路保护仍待排查，issue 暂保持 open。

### ISSUE-4：Mesa `freedreno` 在 Adreno 830（A8xx）上存在 autotune fence 堆内存泄漏，且旧 `IgnorePkg` 阻断升级

- **报告**：[`KIDult2226/Y900-13-TB522FU-Linux-Mainline#4`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/issues/4)
- **根因**：Mesa `fd6_fence_write()` 在 A7xx/A8xx 上误用 `FD_CACHE_CLEAN` 导致 `at->results->fence` 停在 `0`，每个 OpenGL batch 泄漏约 112 B `fd_batch_result`；上游已由 `f968168a7cc9`（MR `!47597`，`26.3` 分支 `c98528e8` / `mesa 26.3.3`）改为 `FD_CACHE_FLUSH_TS`。
- **修复与实机验证（2026-12-30）**：
  - `tb522fu-desktop-policy` 升至 `20261230-1`，从 `/etc/pacman.d/tb522fu.conf` 的 `IgnorePkg` 移除 `mesa vulkan-freedreno vulkan-mesa-implicit-layers`（保留 `upower`）。
  - 参考机切换至 **`1:26.3.3-1`**（三包 `pacman -Qkk` 0 altered）；`eglinfo -B`、`vulkaninfo --summary`、`vainfo`、`ife980-fd-hw --gpu-selftest` 均通过，`systemctl --failed` 为 0。
  - 注：运行中的旧 `niri`/`dms` 进程仍映射旧 `libgallium-27.0.0-devel.so (deleted)`，需注销或重启后完全切换；120 Hz 持续交互堆泄漏长稳压测尚未完成。

### ISSUE-5：Bluetooth `hci0` 未注册进 `mgmt`（缺每机 `local-bd-address` / `qca_bdaddr`）

- **报告**：[`KIDult2226/Y900-13-TB522FU-Linux-Mainline#5`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/issues/5)
- **现状与配置**：公共 DTS（`sm8750-lenovo-y900-acm.dts`）不硬编码 `local-bd-address`（避免多机撞 MAC），**必须配置本机原厂地址**：
  - 主路径：`/etc/modprobe.d/90-tb522fu-bluetooth.conf`（`root:root 0600`，模板见 `configs/y900/system/etc/modprobe.d/90-tb522fu-bluetooth.conf.example`），设置 `options hci_uart qca_bdaddr=XX:XX:XX:XX:XX:XX`。
  - 备选：`tb522fu-bluetooth-address@.service` + `/etc/tb522fu/bluetooth-address`（经 MGMT `0x0039` 注入）。
- **勘误**：DT 中 `max-speed` 原始字节 `00 7a 12 00` 按 DT 大端解析为 `0x007a1200 = 8000000`（并非小端 `1210880`），且 `hci_qca.c` 已支持 `8000000` 波特率，无需改回 `3200000`。runtime FDT 大于 release DTB 属引导器追加节点所致。
- **待查**：手动 `serdev` `unbind/bind` 偶发 `tx_ibs_state=0` 卡死尚未在参考机复现。

## 2. 模板速查（按需手动安装）

以下模板默认不自动安装到系统，按需从仓库 checkout 复制（`REPO` 指 `y900-porting` 根目录）：

```bash
sudo install -Dm644 "$REPO"/configs/y900/system/etc/locale.conf /etc/locale.conf
sudo install -Dm644 "$REPO"/configs/y900/system/etc/systemd/logind.conf.d/90-y900-power.conf \
  /etc/systemd/logind.conf.d/90-y900-power.conf
sudo install -Dm644 "$REPO"/configs/y900/system/etc/UPower/UPower.conf.d/90-y900-lowbat.conf \
  /etc/UPower/UPower.conf.d/90-y900-lowbat.conf
sudo install -Dm644 "$REPO"/configs/y900/system/etc/tmpfiles.d/y900-s2idle.conf \
  /etc/tmpfiles.d/y900-s2idle.conf
sudo systemd-tmpfiles --create /etc/tmpfiles.d/y900-s2idle.conf
```

`configs/y900/system/etc/systemd/system/tb522fu-hexagonrpcd-resume.service` 仅在机器已有私有 `tb522fu-hexagonrpcd.service` 时复制并启用。

## 3. 系统启动、关机与串口

| 问题 | 原因 | 仓库现状 / 处理 |
|---|---|---|
| 关机卡 1–3 分钟，出现 `A stop job is running for Session 1` | 旧 `tty1` 的 `getty` 直接拉起 `niri`，session scope 与 greetd 互相等待 | 启用 `greetd`/`dux-greeter` 前执行 `sudo systemctl disable getty@tty1.service`（见 [REPRODUCE.md 2.8.1](REPRODUCE.md)）。 |
| 关机常需约 16 秒 | `niri.service` 及 `app-*@autostart.service` 等默认 `TimeoutStopSec=10s` 后才 `SIGKILL` | **尚未根治**。仅在确认应用能接受短超时后，手动给 `~/.config/systemd/user/niri.service.d/TimeoutStopSec.conf` 加 `[Service]\nTimeoutStopSec=3s` 并 `systemctl --user daemon-reload`。 |
| 串口操作卡死或刷屏 | 热 unbind、外层 `timeout` 截断、未设 `raw -echo`、盲发控制字符 | 按下方“串口操作 10 条”执行；**唯一可靠强制恢复是长按电源键约 15 秒重启**。 |

**串口操作 10 条**：① 不热 `unbind` 正在使用的驱动；② 不用外层 `timeout` 截断串口交互；③ 先 `stty -F /dev/ttyGS0 raw -echo`；④ 逐行短命令、不盲贴大块控制字符；⑤ 不给 `serial-getty@ttyGS0.service` 加 `--autologin root`（会拖慢启动约 26 秒）；⑥ 串口与桌面不抢同一 tty；⑦ 发 `reboot`/`poweroff` 后立即停发；⑧ 不经串口传大文件（改用 SSH/`adb`/UFS）；⑨ 改内核/DT/驱动后先停依赖进程再重启；⑩ 卡死先查占用，无响应再长按电源键 15 秒。

## 4. 电源、电池与充电

| 问题 | 原因 | 仓库现状 / 处理 |
|---|---|---|
| 电量显示 0%、`qcom-battmgr -110` 刷屏 | **旧内核**误探 `&i2c5`（SE5）破坏 ADSP `charger_pd` | 主线已删 `&i2c5` 修复（`linux` `970ecc566`，`y900-porting-services 1.0.0-24` 移除旧 guard）；升级内核即可，**不要照抄旧 blacklist/延迟脚本**。 |
| 插 PC 一插就关机 | UPower 默认临界动作 `HybridSleep` 失败 | 安装 `90-y900-lowbat.conf`（`CriticalPowerAction=Suspend`、`AllowRiskyCriticalPowerAction=true`）。 |
| 一晚掉电 60%、挂起几秒就醒 | 进入 `deep` 而非 `s2idle` | 安装 `y900-s2idle.conf` 并 `systemd-tmpfiles --create`；确认 `cat /sys/power/mem_sleep` 显示 `[s2idle]`。 |
| 按电源键直接关机 | logind 默认 `HandlePowerKey=poweroff` | 安装 `90-y900-power.conf`（交由 niri `XF86PowerOff` 与 `y900-lid-accept` 接管；无 `y900-lid-accept` 可改 `HandleLidSwitch=suspend`）；需 `dux-lenovo-extras` 提供 `~/.local/libexec/tb522fu-media-key`。 |
| 充电超过 Dux 设定值 | 旧版本仅写通用 sysfs，Y900 旁路服务未就绪 | 升级配套 Dux 与 `y900-porting-services`（≥ `1.0.0-26`），用 `/usr/local/libexec/y900-charge-limit get` 核对；默认 100%，回差 5 个百分点。 |
| 旁路显示 `locked` / `blocked` | PM5 验收记录缺失/失效，或输入不稳/保护未满足 | 对照 `sudo /usr/local/libexec/y900-bypass-bar identity` 与 `/etc/y900-bypass-pm5`，按 [hardware/CHARGING.md](hardware/CHARGING.md) 重新验收；`blocked` 时查 `status` 原因（USB 在线、受电角色、电压、电流、温度）。 |

## 5. 音频、相机、NPU 与传感器

| 问题 | 原因 | 仓库现状 / 处理 |
|---|---|---|
| 没声音 / 无 TB522FU 声卡 | 缺少 SKTune/ACF 固件 | 安装 `y900-audio-firmware`（SKTune bc25 `TB522FU-skt-tplg.bin` `8efa4d5a…` + `aw88461_acf.bin`），重载音频或重启后查 `aplay -l`/PipeWire。 |
| 切到 Dolby DAP 后像没声音 | DAP 输出比直连低约 10–16 dB | 切到 Dolby 前先 `wpctl set-volume <direct-sink> 0.9` 再切换默认 sink；`y900-dolby-dap` 不自动改默认 sink。 |
| `cam --list` 无相机、服务被 skip | 旧 unit 的 `ExecCondition` 因显示未就绪跳过 | 从 `configs/y900/system/etc/systemd/system/` 恢复 `tb522fu-camera-loom10.service`、`tb522fu-aon-cam.service` 并 `daemon-reload` + enable；对照 [hardware/CAMERA-IFE980-FD.md](hardware/CAMERA-IFE980-FD.md)。 |
| `duxcamera` 报 `FD route setup failed` | FD 配置缺失或与 Braun drop-in 混用 | 确认 `/etc/modprobe.d/90-y900-camera-fd.conf` 与 `/etc/systemd/system/y900-camera-broker.service.d/10-fd.conf` 存在（回退 Braun 则删这两文件并 `daemon-reload` + 重启）。 |
| NPU verify 失败、无 `/dev/fastrpc-cdsp` | 重启后未激活或缺匹配内核的 NPU bundle | 确认 `/etc/tb522fu/board` 为 `lenovo-tb522fu`，先装匹配 `uname -r` 的 companion/NPU bundle，再 `sudo systemctl start y900-npu-activate@<user>` 或 `y900-npu enable`。 |
| 自动亮度不变 / 手调后不再自动 | 锁屏/熄灭保护门；手调会 latch 到 `paused` | 解锁后 `tb522fu-ambient resume` 恢复。 |
| 挂起唤醒后 `tb522fu-hexagonrpcd` inactive | 原 unit 只有 `Conflicts=suspend.target` | 可选启用 `tb522fu-hexagonrpcd-resume.service` 模板（`try-restart tb522fu-hexagonrpcd.service`）。 |
| `ssccli no light sensor` / 改 sensor 不生效 | ADSP 仅启动时读 sensors PD | 必须整机重启，不能只重启服务。 |

## 6. 桌面、输入法与外观

| 问题 | 原因 | 仓库现状 / 处理 |
|---|---|---|
| 虚拟键盘半透明、残影、拖动拖影 | 首帧 damage 不足 | 需 Dux Shell fork 中 `KeyboardWindow.qml`（`cached: false` + 16ms 强制 damage）修复版本；仅改配置无效。 |
| bar popout 关闭时阶梯拖影 | 帧队列未等待合成完成 | `configs/y900/niri/config.kdl` 的 `debug {}` 已加 `wait-for-frame-completion-before-queueing`。 |
| 无法输入中文、万象方案无候选 | 缺 `fcitx5-rime`/`librime` 或运行中 fcitx5 覆盖配置 | 补装 `fcitx5-rime librime fcitx5-gtk`；先停 `fcitx5` 再改 profile 并 `rime_deployer --build`。 |
| 虚拟键盘输入法按钮切不动 | 旧 Dux Shell 缺 `cycleInputMethod` | 更新含 `fcitx-support.js` 补丁的 Dux Shell；`Ctrl+Space` 仍经 `fcitx5-remote -t` 切换。 |
| 托盘紫黑棋盘格 / Rime 缺图标 | 指向未安装的图标主题或缺 `fcitx-rime.svg` | 模板已统一用 `Adwaita`；Rime 切换按钮缺图标时补对应 svg。 |
| DMS 变英文或字体异常 | 缺 `/etc/locale.conf` | 安装 `configs/y900/system/etc/locale.conf`（`LANG=zh_CN.UTF-8`、`LC_CTYPE=en_US.UTF-8`），勿同时设 `GTK_IM_MODULE`。 |
| 时区不对 | 未设 `/etc/localtime` | `sudo timedatectl set-timezone Asia/Shanghai`（按实际时区）。 |
| 音量键方向相反 | 本地覆盖与 `y900-porting-services` 冲突 | 确认已升级包含横竖屏反转的 `y900-porting-services`（`pacman -Qkk` 核对），不要用 `scp` 覆盖系统文件。 |
| 顶栏电量显示 N/A 或符号不对 | 旧脚本只匹配 `BAT*` | 更新 `configs/y900/dms/plugins/powerUsagePlugin/get-power-usage`（匹配 `type=Battery` 节点）。 |
| `fish` 提示符不对 / kitty 启动 bash | 缺主题与默认 shell 配置 | 按需装 `fish-pure-prompt` 并在 `kitty.conf` 顶部写 `shell /usr/bin/fish`。 |
| 蓝牙 `No default controller available` | 缺原厂 MAC `qca_bdaddr` | 见上文 `ISSUE-5`：填写本机原厂地址到 `/etc/modprobe.d/90-tb522fu-bluetooth.conf`（0600）。 |

## 7. 网络、更新与维护坑

| 问题 | 原因 | 仓库现状 / 处理 |
|---|---|---|
| 平板访问 GitHub 超时 / API 403 | 直连慢、TLS 中断或匿名限额 | 设置代理 `https_proxy=...`，或主机起 HTTP 服务并用 `Y900_UPDATE_API` / `Y900_UPDATE_BASE` 覆盖 `self-update.sh` 地址。 |
| 内核更新后 A 槽没变 | `self-update.sh` 按设计只写 `boot_b` | 不要覆盖原厂 Android `boot_a`；仅在确认启动链读 `boot_a` 且非原厂回退槽时才手动镜像并回读校验。 |
| `pacman` 报 Landlock/sandbox | 内核未启用 Landlock | 在 `/etc/pacman.conf` `[options]` 保留 `DisableSandbox`。 |
| SSH 密码正确却 `permission denied` | `sudo` 连续失败触发 `pam_faillock` 锁 10 分钟 | 停止重试，等解锁或本地/串口 root 执行 `faillock --user <user> --reset`。 |
| `ssh y900@...` 失败 | 示例用户名与本机不同 | 换成自己的实际用户名。 |
| `ath12k fw stats done` 约每 6 秒刷屏 | WCN7850 固件上游 stats 卡死 | 与 `ISSUE-1` 不同；可重载 `ath12k`/suspend-resume/重启，或 `journalctl --vacuum-size=...` 清理日志。 |
| 插主机 USB 口电量仍下降 | 主机口仅约 5V/100mA（0.5W） | 正常现象，使用原装或 PD 充电器。 |

## 8. 仍未解决或待验收

- 关机 10 秒级 `TimeoutStopSec`：尚未默认修改；
- Gaze 刷脸：公开包已齐全，仍需 UID 1001 用户与真机长稳复核；
- 手写笔吸附充电/`tb522fu_stylus`、SD 卡热插、USB OTG/DP 外屏、s2idle 整晚续航、多麦标定、`tb522fu-hexagonrpcd-resume`：待实机验收；
- 满电 PPS 重新协商：固件根因待查；
- `dux-shell-touch` 与上游 2.2.2 差异：由 fork 维护，待上游 rebase。

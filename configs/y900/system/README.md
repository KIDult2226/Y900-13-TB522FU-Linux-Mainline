# Y900 systemd / udev / modprobe 模板

这里存放 Y900 实机用到的 system 配置模板，蓝牙 MAC 和用户名已改成占位符。安装命令见上一级 [configs/y900/README.md](../README.md)。

- `etc/tb522fu/board`：内容为 `lenovo-tb522fu`，多个 Y900 服务和脚本拿它当板型检查。
- `etc/locale.conf`：中文 DMS / GTK / Qt 界面（`LANG=zh_CN.UTF-8`、`LC_CTYPE=en_US.UTF-8`），使用前确认 `locale-gen` 已生成对应 locale。
- `etc/pacman.d/tb522fu.conf`：板端 `IgnorePkg` 策略（由 `tb522fu-desktop-policy` 包拥有）。PPD 已不在忽略名单内，直接由公开包或 `[y900-local]` 更新。
- `etc/systemd/system/tb522fu-aon-cam.service`、`etc/udev/rules.d/70-tb522fu-aon-cam.rules`：原厂 AON 相机按需上电服务与 `/dev/tb522fu-aon-cam` 权限（`root:video 0660`）；模块来自 [linux](https://github.com/KIDult2226/linux) `y900/aon-cam/`。
- `etc/udev/rules.d/70-tb522fu-dma-heap.rules`、`81-mojito-ssc-accel.rules`、`90-y900-charge.rules`：分别给非 root `/dev/dma_heap/system`、SSC 传感器安装矩阵、Type-C 与充电器 systemd alias。
- `etc/systemd/user/tb522fu-gaze-awake.service`：注视不息屏 daemon 的 user unit（daemon 由 [dux-lenovo-extras](https://github.com/KIDult2226/dux-lenovo-extras) 安装）。
- `etc/systemd/user/dms.service.d/90-y900-bluetooth-wait.conf`、`usr/local/libexec/y900-wait-bluez`：DMS 启动前最多等 30 秒 `org.bluez`，超时照常启动。
- `etc/systemd/user/tb522fu-keyboard-rescan.service`：保护盖开关切换时通知 Dux 虚拟键盘重扫输入设备。
- `etc/modprobe.d/90-tb522fu-bluetooth.conf.example`、`etc/systemd/system/tb522fu-bluetooth-address@.service`、`usr/local/libexec/tb522fu-bluetooth-address`：填入自己设备的原厂蓝牙地址（权限 `root:root 0600`），让 `hci_qca` 首次 setup 就写入地址。
- `etc/modprobe.d/90-y900-ath12k.conf`、`usr/lib/systemd/system-sleep/00-y900-ath12k-wowlan-disable`：关闭 `ath12k` WoWLAN，并在休眠前清空运行时配置，避开 WCN7850 长睡后 MHI SYS ERROR（见 [KNOWN-ISSUES.md](../../../docs/KNOWN-ISSUES.md)）。
- `etc/modprobe.d/{90-y900-cam-icp.conf,tb522fu-panel-retained.conf,v4l2loopback.conf}`：IPE、面板保电（`keep_panel_on=1`）和 v4l2loopback 参数。
- `etc/udev/rules.d/90-tb522fu-stylus-notify.rules`、`usr/local/libexec/tb522fu-stylus-notify`、`usr/local/bin/pen-charge-status`：磁吸手写笔插拔与充电通知，直接读 `/sys/class/power_supply/tb522fu_stylus` 与模块参数。
- `usr/local/libexec/y900-zram-setup`、`etc/systemd/system/zram-swap.service`、`etc/sysctl.d/90-y900-zram.conf`：按 `MemTotal` 自适应设置 ZRAM（50%，1 GiB–8 GiB）和 `vm.min_free_kbytes`（32 MiB–64 MiB），8+128、12+256、16+512 通用。以上脚本与 unit 均由公开包 `y900-porting-services 1.0.0-25` 安装（升级时自动清掉旧 `61-y900-nvt-pen.hwdb`）。
- `etc/power-profiles-daemon.conf.d/90-y900-power.conf.example`：PPD 0.30-15 实机参数示例（放 `/etc/power-profiles-daemon.conf.d/90-y900-power.conf` 后重启 `power-profiles-daemon`）。包源码在 `packages/power-profiles-daemon/`，预编译包在公开 `y900-device-support-20261230` release。
- `etc/greetd/config.toml.example`、`etc/greetd/niri/{config.kdl,dms.kdl}`、`etc/greetd/niri_overrides.kdl`：Dux greeter 配置；配合公开包 `dux-greeter-git`（或上游 `dux-greeter`）和 [REPRODUCE.md 2.8.1](../../../docs/REPRODUCE.md) 安装。
- `etc/systemd/system/greetd.service.d/{80-tb522fu-upower,85-tb522fu-drm,90-y900-handoff}.conf`：greeter 等待 UPower 与 MSM DRM，并在启动前校验 handoff（需配套 `usr/local/lib/y900-handoff/guard` 和 `etc/pacman.d/hooks/95-y900-handoff.hook`）。
- `etc/systemd/system/y900-greeter-access.{service,path}`、`usr/local/libexec/y900-greeter-access`、`50-profile-bursts.conf`：Dux 原子保存配置后恢复 `greeter` 的只读 ACL，把 unit 里的 `USER` 改成实际用户名。
- `etc/systemd/logind.conf.d/90-y900-power.conf`：电源键、合盖交给 niri 与 `y900-lid-accept`；不用 lid 服务可把 `HandleLidSwitch` 改成 `suspend`。
- `etc/UPower/UPower.conf.d/90-y900-lowbat.conf`：低电临界动作改用 `Suspend`，避免落入 `HybridSleep`。
- `etc/tmpfiles.d/y900-s2idle.conf`、`etc/systemd/system/systemd-suspend.service.d/10-s2idle.conf`：保持 `/sys/power/mem_sleep` 为 `s2idle`。
- `etc/systemd/system/upower.service.d/10-wait-battery-ready.conf`：UPower 启动前等待 `qcom-battmgr-bat` 就绪，避免刚开机误报 0%。
- `etc/systemd/system/systemd-backlight@backlight:ktz8866-backlight.service.d/80-tb522fu-blank.conf`：防止锁屏暂黑把亮度 1 存成下次开机亮度。
- `etc/systemd/system/tb522fu-module-index.service`、`30-coldplug.conf`、`tb522fu-thp-madvise.service`：模块索引冷插顺序（QRTR / GPUCC / SMMU）和 THP 设为 `madvise`。
- `etc/systemd/system/tb522fu-hexagonrpcd.service`、`usr/local/libexec/tb522fu-wait-ssc`、`etc/systemd/system/tb522fu-hexagonrpcd-resume.service`：可选模板。`tb522fu-hexagonrpcd` 二进制和 `sns_reg.conf` 属私有组件，不在公开仓库；装了该组件的机器再启用 resume 钩子。
- `etc/systemd/system/y900-pm3-pon.service`、`usr/local/libexec/y900-pm3-read-pon`：诊断用 PM3 reset history 读取，默认未 armed 不运行。
- `etc/y900-local-sync.conf`、`etc/systemd/system/y900-local-sync.{path,service}`：仅在开发机维护 `/srv/y900-local-repo` 时用来监听 `y900-local.db.tar.gz` 变动并刷新 sync DB。
- `etc/tb522fu-aon-gaze/settings.json.example`：注视释放延迟示例（默认 3.0 秒）。
- `etc/pacman.d/hooks/wps-gpu.hook`、`wps-gpu/`：WPS Office Adreno Skia-EGL 应急修复脚本；正式 `wps-office-cn`（pkgrel 2+）是第三方闭源软件 repack，留在私有 `y900-local-pkgs` 维护。
- `wps-office-cn/`：早期 `pkgrel=1` 参考副本，不含 `.deb`，不是当前配方。
- `dux-handwriting/`：Zinnia 中文手写识别 D-Bus 服务源码参考（空闲 120 秒退出释放内存）；正式配方在 `packages/dux-handwriting/`，预编译包随公开 `y900-device-support-20261230` release 分发。
- `porting-services/`：历史参考目录；正式配方在 `packages/y900-porting-services/`（`1.0.0-25`），公开安装直接从 `y900-device-support-20261230` 安装 `.pkg.tar.zst`。

`scx_lavd` 调度管理器的配方在 `packages/scx-scheds-y900/`，默认不自动启用，需要时手动 `sudo systemctl enable --now y900-scx-lavd-manager`。

# Y900 实机配置说明

现场还原踩过的坑和仓库覆盖情况见 [TROUBLESHOOTING.md](../../docs/TROUBLESHOOTING.md)。

## niri

把 `niri/` 下的 `config.kdl`、`layout.kdl`、`animations.kdl`、`blur.kdl`、`fcitx.kdl`、`dms-theme-sync.kdl`、`cfg/`、`dms/`、`clavis/`、`scripts/` 复制到 `~/.config/niri/`，再把 `/home/USER` 换成实际家目录：

```bash
cp -a ~/.config/niri ~/.config/niri.bak-$(date +%Y%m%d-%H%M%S)
cp -a configs/y900/niri/. ~/.config/niri/
sed -i "s#/home/USER#$HOME#g" ~/.config/niri/config.kdl ~/.config/niri/cfg/gestures.kdl
chmod +x ~/.config/niri/scripts/*
niri validate
```

要点：

- `cfg/y900-output.kdl` 是参考基线（3840×2560@120、scale 2.5、max-bpc 10、HDR auto）；`config.kdl` 不 include 它，当前由 DMS 输出页生成 `dms/outputs.kdl`（`Lenovo Group Limited Y900 13 Unknown`，scale 3）。两个文件不要同时 include，改完用 `niri msg outputs` 核对。
- `cfg/y900-grips.kdl` 开启 niri `touch-resize-handles` 角抓柄。
- `cfg/gestures.kdl` 由 DMS「设置 → 触摸手势」根据 `dms/touch-gestures.json` 生成，调用 `dux-shell-touch` 安装到 `/usr/bin/niri-gesture` 的命令。
- `config.kdl` 末尾的电源键、音量键绑定调用 `~/.local/libexec/tb522fu-media-key`，合盖调用 `tb522fu-power`，并触发 `tb522fu-keyboard-rescan.service`。helper 和 unit 来自 [`dux-lenovo-extras`](https://github.com/KIDult2226/dux-lenovo-extras) 的 `power/` 与 `configs/y900/system/etc/systemd/user/tb522fu-keyboard-rescan.service`。
- Dux Shell `main` 已内置 `panelBlanked`、双击熄屏和竖屏时钟，不用再打旧的 `dux-core-*.patch`。`dux-shell-touch` 的 `dms.service` wrapper 默认忽略旧 drop-in 留下的 `DMS_SHELL_DIR`（除非设 `DMS_ALLOW_SHELL_OVERRIDE=1`）。
- 锁屏旋转依赖 `niri-rotate.service`，用 `systemctl --user enable --now niri-rotate.service` 启用。
- `dms/binds.kdl` 里的 `random-anime-wallpaper-dms` 缺了不影响其他绑定。

## DMS（Dux Shell）

```bash
cp -a ~/.config/dms ~/.config/dms.bak-$(date +%Y%m%d-%H%M%S)
cp -a configs/y900/dms/. ~/.config/dms/
```

- `settings.json` 是完整的 Dux 设置基线，亮度滑块设为 `backlight:ktz8866-backlight`，图标主题默认用系统自带的 `Adwaita`。屏幕或主题不同时在设置页改回来就行。
- `plugin_settings.json` 是插件开关与参数模板，已去掉 KDE Connect 设备 ID 和 DLNA 主机信息。用到的插件：`lenovoExtras`、`lenovoKbdLight`、`lenovoRingLight`（[dux-lenovo-extras](https://github.com/KIDult2226/dux-lenovo-extras)）、`virtualKeyboard`（[dux-virtualkeyboard](https://github.com/KIDult2226/dux-virtualkeyboard)）、`duxZones`（[dux-zones](https://github.com/KIDult2226/dux-zones)）、`transferShelf`（[dux-transfer-shelf](https://github.com/KIDult2226/dux-transfer-shelf)）、`networkIndicator`（[Network-Indicator](https://github.com/KIDult2226/Network-Indicator)）、`dmsThemeSync`、`easyEffects`、`powerUsagePlugin`、`systemMonitorPlus`、`y900DolbyProfile`。
- 两个插件文件直接由本仓库维护：
  - `plugins/powerUsagePlugin/`：Y900 旁路供电 overlay，先装上游 `powerUsagePlugin` 再覆盖（见目录内 [README.md](dms/plugins/powerUsagePlugin/README.md)）。后端 `y900-charge`、`y900-bypass-bar`、socket 和 polkit 规则由公开 release `最新设备支持 release` 里的 `y900-porting-services 1.0.0-26` 提供（源码在 `packages/y900-porting-services/`）。协议与安全边界见 [hardware/CHARGING.md](../../docs/hardware/CHARGING.md)；`/etc/y900-bypass-pm5` 只能在物理 PM5 验收后手动写入。
  - `plugins/y900DolbyProfile/`：控制中心可编辑瓦片（`plugin_y900DolbyProfile`，4×1），用来切换 Dolby DAP 的 `dynamic`、`movie`、`music`、`game`、`loud` 场景、横竖屏参数和可选 LSP 后级增强（见目录内 [README.md](dms/plugins/y900DolbyProfile/README.md)）。依赖 `y900-dolby-dap 1.0.0-7`。
- `touch-gestures.json`、`monitors.json`、`icc.json` 保存手势、3840×2560@120 / scale 3 / 10-bit 和色温输出键。逐机 ICC 和 `~/.config/dms/color-luts/*.cube` 3D LUT 不进公开仓库，需在自己的面板上标定或从私有备份恢复。

## EasyEffects（STAX SPIRIT S3）

详见 [easyeffects/README.md](easyeffects/README.md)。内置扬声器放在 `outputSinkBlocklist` 里，走 `y900-dolby.service`（或回退的 `y900-stockdax.service`）；STAX 耳机走 EasyEffects 自动加载 `y900-stax-spirit-s3-autoeq`（−6.7 dB 预放 + 10 段 AutoEq）。autoload 文件名和 `device` 中的 MAC 要换成自己的耳机。

## 自动亮度（ambient）

```bash
# 需要 python3-dbus、python3-gobject 与运行中的 Dux Shell
./configs/y900/ambient/install.sh --enable
systemctl --user restart tb522fu-ambient.service
~/.local/bin/tb522fu-ambient status
```

脚本把 `~/.local/libexec/tb522fu-ambient` 和 user unit 装到用户目录。安全下限 12%，手调亮度后进入 `paused`，运行 `tb522fu-ambient resume` 恢复。先观察采样可用只读的 `shadow` 模式。

## system 模板

每个模板的文件说明见 [system/README.md](system/README.md)。核心安装命令如下（公开包先按 [REPRODUCE.md 2.9.0](../../docs/REPRODUCE.md) 安装）：

```bash
# root
sudo install -Dm644 configs/y900/system/etc/tb522fu/board /etc/tb522fu/board
sudo install -Dm644 configs/y900/system/etc/pacman.d/tb522fu.conf /etc/pacman.d/tb522fu.conf
sudo install -Dm644 configs/y900/system/etc/systemd/system/tb522fu-aon-cam.service /etc/systemd/system/
sudo install -Dm644 configs/y900/system/etc/udev/rules.d/70-tb522fu-aon-cam.rules /etc/udev/rules.d/
sudo install -Dm644 configs/y900/system/etc/udev/rules.d/70-tb522fu-dma-heap.rules /etc/udev/rules.d/
sudo install -Dm644 configs/y900/system/etc/udev/rules.d/81-mojito-ssc-accel.rules /etc/udev/rules.d/
sudo install -Dm644 configs/y900/system/etc/udev/rules.d/90-y900-charge.rules /etc/udev/rules.d/
sudo systemctl daemon-reload && sudo udevadm control --reload && sudo udevadm trigger

# 若本机维护了可选的 /srv/y900-local-repo 缓存源，再装同步监听：
if [ -d /srv/y900-local-repo ]; then
  sudo install -Dm644 configs/y900/system/etc/y900-local-sync.conf /etc/y900-local-sync.conf
  sudo install -Dm644 configs/y900/system/etc/systemd/system/y900-local-sync.{path,service} /etc/systemd/system/
  sudo systemctl daemon-reload && sudo systemctl enable --now y900-local-sync.path
fi

# desktop user
install -Dm755 configs/y900/system/usr/local/libexec/y900-wait-bluez ~/.local/libexec/y900-wait-bluez
install -Dm644 configs/y900/system/etc/systemd/user/dms.service.d/90-y900-bluetooth-wait.conf \
  ~/.config/systemd/user/dms.service.d/90-y900-bluetooth-wait.conf
install -Dm644 configs/y900/system/etc/systemd/user/tb522fu-keyboard-rescan.service \
  ~/.config/systemd/user/tb522fu-keyboard-rescan.service
systemctl --user daemon-reload

# 可选：greetd + Dux greeter（先装公开包 dux-greeter-git，见 REPRODUCE 2.8.1）
sudo install -Dm644 configs/y900/system/etc/greetd/config.toml.example /etc/greetd/config.toml
sudo install -Dm644 configs/y900/system/etc/greetd/niri/config.kdl /etc/greetd/niri/config.kdl
sudo install -Dm644 configs/y900/system/etc/greetd/niri/dms.kdl /etc/greetd/niri/dms.kdl
sudo install -Dm644 configs/y900/system/etc/greetd/niri_overrides.kdl /etc/greetd/niri_overrides.kdl
```

调度与功耗模板（默认随 `y900-porting-services 1.0.0-26` 安装）：

- `system/etc/sysctl.d/90-y900-sched.conf`：`kernel.sched_util_clamp_min_rt_default=0`。
- `system/etc/systemd/user/{niri,dms}.service.d/90-y900-foreground-latency.conf`：前台 `TimerSlackNSec=1` 与 uclamp 触发。
- `system/etc/systemd/system/y900-{irq-affinity,lpm-bias,uclamp-apply}.service`、`y900-uclamp-trigger.path`、`system/etc/udev/rules.d/90-y900-irq-affinity.rules` 和 `system/etc/y900-power-tuning.conf`。
- `system/etc/power-profiles-daemon.conf.d/90-y900-power.conf.example`：Y900 PPD ≥ 0.30-16 参考配置（均衡档 2 W、55°C 启动、60°C 目标，`CoreCapSustainablePowerUw=300000`、`ScxLavd=false`）。优先使用包内自带配置；旧版 0.30-15 不支持新启动阈值。

AON 注视还需内核 `tb522fu_aon_cam.ko`（随 `linux` release companion 分发）与 `dux-lenovo-extras` 里的 `tb522fu-gaze-awake`；在插件设置页打开，或执行 `lenovo-extras-ctl attention apply 1 3`。

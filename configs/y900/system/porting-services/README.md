# `y900-porting-services` 历史参考模板

> 正式配方与源码已迁至公开目录 [`packages/y900-porting-services/`](../../../../packages/y900-porting-services/README.md)（当前 `1.0.0-25`），预编译 aarch64 包随公开 release [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) 分发。充电属性面与协议感知旁路路线见 [`docs/CHARGING.md`](../../../../docs/CHARGING.md)。
>
> **禁止在 Y900 平板上运行 `makepkg`**。本目录仅保留历史模板对照，新改动请直接改 `packages/y900-porting-services/`。

该包把 Y900 移植脚本及配套 systemd unit 统一打成一个 aarch64 包（`y900-porting-services`）：

- `usr/local/libexec/tb522fu-keyboard-light` 与对应系统 unit
- `usr/local/libexec/tb522fu-sd-mount` 与用户 unit
- `usr/local/bin/y900-sound` 与 `y900-cinema.service`
- `usr/local/libexec/tb522fu-sidekeys` 与用户 unit
- `usr/local/libexec/y900-lid-accept` 与用户 unit
- `usr/local/libexec/tb522fu-gaze-awake` 与用户 unit
- `etc/modprobe.d/90-y900-ath12k.conf`（`options ath12k wowlan_enable=0`）
- `usr/lib/systemd/system-sleep/00-y900-ath12k-wowlan-disable`
- `usr/local/libexec/tb522fu-stylus-notify` 与 `etc/udev/rules.d/90-tb522fu-stylus-notify.rules`
- `usr/local/bin/pen-charge-status`
- `usr/local/libexec/y900-zram-setup`（按 `MemTotal` 缩放 ZRAM 与 `vm.min_free_kbytes`）
- `y900-charge` / `y900-bypass-bar` 手动充电旁路控制器与 polkit/socket（详情见正式目录 README）
- `.install` 钩子自动清理废弃的 `/etc/udev/hwdb.d/61-y900-nvt-pen.hwdb`

从旧的手工路径迁移后，可用以下软链保持兼容（`tb522fu-media-key`、`tb522fu-power` 仍由 `dux-lenovo-extras` 提供，不要删除）：

```text
~/.local/bin/y900-sound -> /usr/local/bin/y900-sound
~/.local/libexec/tb522fu-sidekeys -> /usr/local/libexec/tb522fu-sidekeys
~/.local/libexec/y900-lid-accept -> /usr/local/libexec/y900-lid-accept
```

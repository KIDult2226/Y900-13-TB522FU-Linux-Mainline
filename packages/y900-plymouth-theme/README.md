# `y900-plymouth-theme`

Y900（TB522FU）3840×2560 面板用的 Connect-Arch Plymouth 开机动画主题，预编译包随公开 release [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) 分发。

- 240 张 PNG 帧，逻辑尺寸 545×680（`DeviceScale=2` 下为 1090×1360 物理像素），纯黑 OLED 背景。
- 底部联想红白徽标取自原厂 Y900 固件 `imagefv` → `main_logo1.bmp`，物理尺寸 576×192。
- 安装 `/usr/share/plymouth/themes/connect-arch`、`plymouth-arch-outro.service`（经 `multi-user.target.wants` 启用）及 `/usr/libexec/y900-plymouth-configure`（写入 `/etc/plymouth/plymouthd.conf`：`Theme=connect-arch`、`ShowDelay=0`、`DeviceScale=2`）。
- 依赖 ALARM 官方 `plymouth` 包，无需改动内核或 `boot_b`。
- 板端状态：参考机已安装 `y900-plymouth-theme 1.0.0-1`（`plymouth 26.134.222-3`）。

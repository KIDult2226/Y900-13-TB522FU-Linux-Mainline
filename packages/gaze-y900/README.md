# Gaze Y900（公开版）

本目录是 Gaze 0.6.2 的 Y900 集成层：密码/HWKM 模板解锁、Dux 锁屏人脸 PAM、以及直接使用 Y900 相机软 ISP 的 `gazed.service` 配置。

## 这里有什么

- `pam_gaze_hwkm.c` — `pam_gaze_session.so` 源码（v2，HWKM 封装；优先使用硬件封存，缺少硬件时退回密码链，不会降低系统登录安全性）。
- `kernel/gaze_hwkm.h` — 内核接口头（与公开 `KIDult2226/linux` `y900/gaze/` 同 ABI）。
- `20-password-session.conf` — `gazed --password-session` 的 systemd drop-in。
- `30-hwkm.conf`、`gaze-hwkm.service` — 加载内核 `tb522fu_gaze.ko` 并让 `gazed` 使用 HWKM。
- `80-tb522fu-camera.conf` — 让 `gazed` 使用 `tb522fu-camera-isp` 的用户态 libcamera。
- `gaze-0.6.2-y900-source.tar.gz` — Y900 分支完整 Rust/C 源码快照（含 `gazed`、`gaze-cli`、`gaze-gui`、`gaze-vision`、`pam-gaze`）。
- `PKGBUILD` — 可复用基础 payload 的 overlay 配方；会从 `pam_gaze_hwkm.c` 重新编译 PAM 模块。

## 安装（Y900 / TB522FU）

从公开 release `y900-device-support-*` 下载预编译包，在板端只安装，不编译：

```bash
sudo pacman -S --needed tb522fu-camera-isp
sudo pacman -U ./gaze-y900-*.pkg.tar.zst ./gaze-y900-camera-gui-*.pkg.tar.zst
sudo systemctl enable --now gazed.service
```

前提：内核 release 已装 `tb522fu_gaze.ko`，并安装了 `gaze-y900-camera-gui`（见 `../gaze-y900-camera-gui/`）。`gaze-y900` 提供 `/usr/lib/security/pam_gaze_session.so`、`pam_gaze.so`、`gazed`、`gaze` 和 `gaze-gui`；`gaze-y900-camera-gui` 提供 Y900 相机选择与镜像修正。

### greetd 会话钩子

若使用 Gaze 密码会话（首次密码登录后解锁加密模板），在 `/etc/pam.d/greetd` 加入（示例见 `greetd.pam.example`）：

```pam
auth    optional pam_gaze_session.so
session optional pam_gaze_session.so
```

然后用 `gaze` 完成人脸录入/配置，启用 `gazed.service`。`gaze-y900` 的 `gazed --password-session` 仍按 UID 1001 识别本地单用户；创建平板日常用户时请使用 `useradd -m -u 1001 ...`（与参考机一致的 UID 约定）。

### 从源码重建（仅工作站 / GitHub-hosted arm64）

`PKGBUILD` 的 `_base` 是基础 payload；`gaze-0.6.2-y900-source.tar.gz` 是完整源码，构建步骤见 [BUILD.md](BUILD.md)。基础 payload 在 arm64 工作站/容器完成，再用本目录 `PKGBUILD` 编译通用 PAM 模块和安装 service。不要在任何 Y900 平板本机编译。
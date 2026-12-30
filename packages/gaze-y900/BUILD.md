# Gaze Y900 构建说明（仅工作站或 GitHub-hosted arm64）

本目录保存完整源码快照 `gaze-0.6.2-y900-source.tar.gz` 及 Y900 集成补丁和服务文件。预编译包 `gaze-y900-0.6.2-6-aarch64.pkg.tar.zst` 发布在 [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230)：基础 payload 来自已验证的 Gaze 0.6.2 构建，`pam_gaze_session.so` 由 `pam_gaze_hwkm.c` 重新编译，drop-in（`20-password-session.conf`、`30-hwkm.conf`、`80-tb522fu-camera.conf`）取自本目录。**禁止在 Y900 平板上编译。**

## 前置

- aarch64 工作站或 GitHub-hosted `ubuntu-24.04-arm` 容器（Arch Linux ARM 用户态）
- `rust`、`cargo`、`cmake`、`ninja`、`pkgconf`、`gcc`/`clang`、`gettext`
- GTK4、libadwaita、GStreamer、libcamera、tpm2-tss、libsodium、PAM、systemd 开发包
- 与 Y900 构建一致的 OpenCV 静态库（`OPENCV_LINK_PATHS`/`OPENCV_INCLUDE_PATHS`，启用 `static=opencv_imgproc,static=opencv_core,dylib=z`）
- `libonnxruntime.so`（上游 ONNX Runtime，MIT；运行时安装到 `/usr/lib/gaze/libonnxruntime.so`）

## 从源码生成基础 payload

1. 解包 `gaze-0.6.2-y900-source.tar.gz` 到工作目录。
2. 按 `Cargo.toml` 构建 `gazed`、`gaze-gui`、`gaze`（`gaze-cli`）与 `pam-gaze`，生成：
   - `usr/bin/gaze`、`usr/bin/gazed`、`usr/bin/gaze-gui`
   - `usr/lib/security/pam_gaze.so`
   - `usr/lib/gaze/libonnxruntime.so`
3. 把 `crates/gaze-gui` 用 `gui.patch`（见 `../gaze-y900-camera-gui/gui.patch`）单独构建为 `gaze-y900-camera-gui` 的 `/usr/lib/gaze/gaze-gui-y900`。
4. 将基础 payload 打包为 `gaze-y900-base-0.6.2-4-aarch64.pkg.tar.xz`（文件布局与公开 release 包一致），放到本目录或 `$SRCDIR`；然后运行 `CARCH=aarch64 makepkg -A --nodeps` 构建 `gaze-y900-0.6.2-6`。本目录 `PKGBUILD` 会重新编译通用 `pam_gaze_session.so`。

## 已知限制

- 现有预编译 `gazed --password-session` 仍以本地 UID `1001` 作为单用户所有者（与参考机一致）；新装 Y900 请用 `useradd -m -u 1001 ...` 创建日常用户。PAM 模块本身已不再写死用户名。源码中 `crates/gazed/src/password_session.rs` 的 `OWNER` 后续可改为运行期解析。
- `gaze-y900-camera-gui` 依赖 `tb522fu-camera-isp` 提供的 libcamera 软 ISP；`gazed.service.d/80-tb522fu-camera.conf` 负责设置 `LD_LIBRARY_PATH=/usr/lib/tb522fu-camera/lib`。
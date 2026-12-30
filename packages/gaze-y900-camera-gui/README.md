# gaze-y900-camera-gui

Y900 相机选择器和前摄镜像修正，基于 `gaze-0.6.2-y900-source.tar.gz` 加 `gui.patch` 构建，安装为 `/usr/lib/gaze/gaze-gui-y900`。运行时依赖 `gaze-y900` 与 `tb522fu-camera-isp`，启动仍走 `gaze` / `gazed`。

预编译包 `gaze-y900-camera-gui-0.6.2-6-aarch64.pkg.tar.zst` 随公开 release `y900-device-support-*` 分发；不要在任何 Y900 平板本机编译。若从源码重建，需提供同一份 Rust 源码、`gui.patch`、GTK4/libadwaita/GStreamer 以及构建机上的 OpenCV 静态库（`OPENCV_LINK_PATHS` / `OPENCV_INCLUDE_PATHS`）。
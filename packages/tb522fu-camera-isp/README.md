# tb522fu-camera-isp

公开的 Y900 / TB522FU libcamera 软 ISP 配方与补丁，提供 `/usr/lib/tb522fu-camera` 下的 libcamera 0.7.2、OV13B10 / SC820ACS / OV02B10 helper 和 WirePlumber 相机描述。`gaze-y900` 的 `80-tb522fu-camera.conf` 把 `gazed` 的 `LD_LIBRARY_PATH` 指向这里。

预编译包随公开 release `y900-device-support-*` 分发；Y900 平板不编译。工作站/arm64 容器构建前请准备 `libcamera-0.7.2.tar`（`git archive v0.7.2`，或 distro 的 0.7.2 源码 tar）放到 PKGBUILD 同目录。
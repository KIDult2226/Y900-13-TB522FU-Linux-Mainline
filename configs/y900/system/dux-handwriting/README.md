# `dux-handwriting` 参考模板

> 正式源码与配方已迁至 [`packages/dux-handwriting/`](../../../../packages/dux-handwriting/README.md)，预编译 aarch64 包随公开 release [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) 分发。**禁止在 Y900 平板上运行 `makepkg`**；本目录仅作历史参考。

基于 Zinnia 与 Tegaki 简体中文模型的本地手写识别 D-Bus 服务，供 Dux 虚拟键盘调用（`org.fcitx.Fcitx5.Handwriting1.Recognize`）。

服务按需由 D-Bus 拉起，空闲后自动退出以释放约 42 MiB PSS 的模型内存；下次识别时重新启动：

- 默认空闲超时：`120` 秒；
- 测试覆盖：`DUX_HANDWRITING_IDLE_TIMEOUT=2 /usr/libexec/dux-handwriting-service`。

安装请直接从公开 release 下载 `dux-handwriting-0.1.1-1-aarch64.pkg.tar.zst` 并执行 `sudo pacman -U`；维护者在工作站或 GitHub-hosted `ubuntu-24.04-arm` 容器重建时，需准备 `zinnia-0.07.tar.gz` 与 `tegaki-zinnia-simplified-chinese-0.3.zip`（均不随仓库分发）。

安装的 D-Bus 服务文件位于 `/usr/share/dbus-1/services/org.fcitx.Fcitx5.Handwriting.service`。

# `dux-handwriting` 本地手写识别服务

基于 Zinnia 与 Tegaki 简体中文模型的 D-Bus 手写识别服务，供 Dux 虚拟键盘调用（`org.fcitx.Fcitx5.Handwriting1.Recognize`）。预编译包 `dux-handwriting-0.1.1-1-aarch64.pkg.tar.zst` 随公开 release [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) 分发；**禁止在 Y900 平板上运行 `makepkg`**。

服务按需由 D-Bus 拉起，空闲退出以释放约 42 MiB PSS 的模型内存；下次识别时自动拉起：

- 默认空闲超时：`120` 秒；
- 测试覆盖：`DUX_HANDWRITING_IDLE_TIMEOUT=2 /usr/libexec/dux-handwriting-service`。

安装直接用 release 里的预编译包：

```bash
sudo pacman -U dux-handwriting-0.1.1-1-aarch64.pkg.tar.zst
```

维护者在工作站或 GitHub-hosted `ubuntu-24.04-arm` 容器重建时，把 `zinnia-0.07.tar.gz` 与 `tegaki-zinnia-simplified-chinese-0.3.zip`（均不随仓库分发）放在本目录旁，用 `bsdtar` 解压模型（`PKGBUILD` 已不再依赖 `unzip`），然后运行 `LC_ALL=C.UTF-8 LANG=C.UTF-8 makepkg -d -f --nocheck`。

安装的 D-Bus 服务文件位于 `/usr/share/dbus-1/services/org.fcitx.Fcitx5.Handwriting.service`。

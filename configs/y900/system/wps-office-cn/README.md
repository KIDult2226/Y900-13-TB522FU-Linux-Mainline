# WPS Office CN aarch64 配方

> **警告**：以下命令只允许在维护者工作站或 GitHub-hosted `ubuntu-24.04-arm` 容器里执行，**禁止在 Y900 平板上运行 `makepkg`**。正式包由私有 `y900-local-pkgs`（闭源第三方软件 repack）的 `build-local.yml` 构建，板端只接收预编译包。

本目录保留 `PKGBUILD` 参考配方，用来把 WPS 365 官方 ARM64 `.deb` 重新打包成 `wps-office-cn`。专有 `.deb` 不随仓库分发；构建时 `makepkg` 按固定 URL 下载并校验 SHA-256。

在工作站或 arm64 容器中用 UTF-8 locale 构建（保留中文资源路径）：

```bash
LC_ALL=C.UTF-8 LANG=C.UTF-8 makepkg -d -f --nocheck
# 构建产物推送到平板后安装（平板只执行 pacman -U）：
LC_ALL=C.UTF-8 LANG=C.UTF-8 sudo pacman -U wps-office-cn-12.1.2.30327-2-aarch64.pkg.tar.zst
```

配方保留 Writer、Sheets、Slides、PDF，删除内置的 `xiezuo` 组件以及旧版 `libstdc++`、`libjpeg`、`freetype`、`cef/libm`，在四个 `/usr/bin` 启动脚本里注入 `XMODIFIERS=@im=fcitx`、`QT_IM_MODULE=fcitx`、`QT_QPA_PLATFORM=xcb`，并补上 `custom-wps-office.xml` MIME 关联。

Y900 GPU 加速方案见同级目录 [`../wps-gpu/`](../wps-gpu/README.md)。

# dux-greeter（上游 release 参考配方）

> 公开 release [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) 与参考机当前改发从上游 `master` `ba31180c`（`QTRUNTIME=0`）构建的 [`dux-greeter-git`](../dux-greeter-git/PKGBUILD)（`2.2.0.r19.gba31180c-1`）。本目录仅保留上游 release 二进制 `v2.2.1` 对照配方。

Dux Shell 风格的 greetd 登录页（`dms-greeter`）。本包直接打包上游 `duxlabs-dev/dux-greeter` 的 aarch64 release 二进制 `v2.2.1`，不依赖 AUR 在板端编译。包内自带上游的 `sysusers.d`、`tmpfiles.d` 配置（创建 `greeter` 系统用户和缓存目录）以及命令补全。

## 安装

```bash
sudo pacman -S --needed greetd niri-dux-touch
sudo pacman -U ./dux-greeter-2.2.1-1-aarch64.pkg.tar.zst
sudo systemctl daemon-reload
sudo systemd-sysusers /usr/lib/sysusers.d/dms-greeter.conf
sudo systemd-tmpfiles --create /usr/lib/tmpfiles.d/dms-greeter.conf
```

把 `configs/y900/system/etc/greetd/config.toml.example` 安装到 `/etc/greetd/config.toml`，把 `configs/y900/system/etc/greetd/niri/` 和 `niri_overrides.kdl` 放到 `/etc/greetd/niri/` 与 `/etc/greetd/niri_overrides.kdl`，确认 `/etc/greetd/niri/config.kdl` 的 `include` 路径后：

```bash
sudo systemctl enable --now greetd.service
```

确认 TCP/SSH 会话仍可用、串口/第二 VT 能登录，再重启验证登录页。请不要在未配置好 `config.toml` 时启用 greetd。

## 上游来源

- 二进制：`https://github.com/duxlabs-dev/dux-greeter/releases/download/v2.2.1/dms-greeter-linux-arm64.tar.gz`（sha256 `05bc4dbd...`）
- 补全与账号模板：同 release / `assets/systemd/`，许可证 MIT。
- 维护者若需本地重新打包，在工作站执行 `CARCH=aarch64 makepkg -A --nodeps -f`（不得在 Y900 上执行）。
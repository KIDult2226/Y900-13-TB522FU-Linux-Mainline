# 完整桌面 rootfs：安全首启与桌面默认值

`scripts/full/build.sh` 以空 rootfs pacstrap；它先叠加 `flash/arch/overlay/` 与匹配 kernel layer，再执行 `scripts/full/configure.sh /rootfs`。不要把该步骤移到通用/基础 rootfs 构建里。

## 构建侧接口

```bash
bash /workspace/scripts/full/configure.sh /rootfs
```

`/workspace` 是只读仓库挂载；脚本仅写参数指定的 rootfs。它拒绝相对路径、`/`、符号链接目标、缺少 `board=lenovo-tb522fu` / `root=arch` 标记的目录，以及不完整的 Arch 帐号数据库。执行前会验证包真实落点：`/usr/bin/niri`、`niri-session`、`dms`、`greetd` 和**普通可执行文件** `/usr/bin/dms-greeter`，并要求 `/usr/lib/systemd/user/{dms,niri-rotate}.service` 存在；缺少任一关键件就停止构建，不生成一个看似可启动却没有桌面的镜像。

脚本移除 `alarm` 用户、组成员和 home，锁定 root 密码；不创建默认普通用户或共享密码。它使用逐文件白名单安装，统一将新文件设为 `root:root`，新建目录也为 `root:root`；保留已有目录属主/权限，不用 `cp -a` 继承容器 runner 的 UID。目录路径逐级拒绝符号链接，目标文件以同目录临时文件原子替换，不跟随已有链接。

## skeleton 桌面白名单

安全模板进入 `/etc/skel/.config/{niri,dms}`，由 `useradd -m -k /etc/skel` 复制给首次创建的用户。Niri 只安装主配置及其 include 需要的布局、输入、快捷键、DMS 子配置和脚本；不复制未引用的参考输出配置。DMS 只安装经过过滤的 `settings.json`、最小插件默认值、触摸手势、空插件锁文件和经过审阅的 powerUsagePlugin 源文件。

明确不预置 `dms/monitors.json`、`icc.json`（避免硬件输出 ID 与逐机校准），也不预置剪贴板历史设置/内容、历史记录、用户 home、密钥或任意插件目录。`settings.json` 的硬件 `deviceName` 会剔除；模板里出现个人路径、MAC 或私钥样式数据时配置脚本拒绝继续。DMS 运行后按实际显示器生成本机输出文件。`/home/USER` 仅保留在 root-owned skeleton 的 Niri 模板里；账号创建后通过固定目录 FD、`O_NOFOLLOW` 与属主校验原子替换为新用户 home，不用 root 对可被用户链接替换的路径执行 `sed`/`chown`。

`dms.service` 与 `niri-rotate.service` 通过 skeleton 下 `graphical-session.target.wants/` 的链接启用，待 niri session 启动 graphical-session 后由该用户的 systemd manager 拉起。DMS `virtualKeyboard` 默认开启。powerUsagePlugin 只有在 root backend（`y900-bypass-bar` 和 `y900-charge`）实际安装时才启用。

模板快捷键引用 `~/.local/libexec/tb522fu-media-key` 与 `tb522fu-power`。完整镜像装配在 `configure.sh` 之后把固定公开 commit 的 reviewed helpers 放入 `/etc/skel/.local/libexec/`，并安装 greeter helper；首启仍用无跟随符号链接的方式检查新用户 home 中两者是否为该用户拥有的可执行普通文件，并在 USB 串口提示缺项。可选 helper 缺失不会阻断桌面登录。

## Locale 与首启服务

rootfs 的 `/etc/locale.gen` 启用 `en_US.UTF-8`、`zh_CN.UTF-8`，`/etc/locale.conf` 使用脱敏仓库基线。首启服务在启动桌面、NetworkManager 与 getty 前运行 `locale-gen`、动态验证根设备后扩展 `userdata` ext4，再初始化每机 pacman keyring，并从 `/etc/pacman.d/keys/` 导入、本地签名 `dux-kidult226-pacman` 与 `y900-pacman` 两把仓库公钥。完成首启后，系统使用的 `[dux-aarch64]`/`[y900-device]` 仓库已受 `TrustedOnly` 保护；联网后直接运行 `pacman -Sy` 或按指南执行 `pacman -Syu`。该阶段不运行 `pacman -Sy`，因为首启发生在联网之前。基础 rootfs 由独立的 `y900-pacman-repos-firstboot.service` 完成同样的每机 keyring 初始化与公钥信任。

交互通过可重开的 USB ACM `/dev/ttyGS0`，复用单一 FD，不会每次输出都重新打开。USB 串口断开时输入/输出循环会关闭旧 FD、等待重连并重显当前提示；桌面登录保持阻塞，直到本地设置完成。独立的 serial-getty drop-in 也要求 `complete` 标记，避免首启服务失败/重启时 getty 抢占串口。密码输入关闭终端回显，要求两次相同且至少 12 个 UTF-8 字符；随后由 `chpasswd` 交给系统 PAM，PAM 若有更严格规则会拒绝并允许在同一账号上重试。冒号不接受，避免 `chpasswd` 输入歧义。

账号名先写入 root-only `/var/lib/y900-firstboot/pending-user`，再创建锁定账号。断电/串口掉线后重启会恢复同一 pending 用户，不会重复创建管理员；pending 账号密码未设置前不能登录。只有用户配置、密码、实际桌面二进制与单位检查、greetd 启用全部成功后才写 `complete`。root 始终锁定。

`greetd` 配置使用现有脱敏模板，并等待 UPower/DRM 初始化。Dux greeter 需确认为实际的 `/usr/bin/dms-greeter`；成功后设置 `graphical.target`，启动 Dux greeter + niri。USB ACM 串口不再启动 getty，但始终保留 systemd emergency/recovery 能力；若首启失败，service 会重试，pending 状态不清除。服务未完成之前不会启动 NetworkManager 或任何图形登录。

## 离线验证

```bash
TMPDIR=/path/with/free-space fakeroot \
  python3 -m unittest discover -s tests/full -p 'test_configure.py' -v
bash -n scripts/full/configure.sh flash/arch/full-overlay/usr/local/libexec/y900-full-firstboot
```

PTY 的无 root 控制台测试只输入临时用户名和测试密码，不调用 `useradd` / `chpasswd`：

```bash
python3 -m unittest discover -s tests/full -p 'test_configure.py' -k console_pty -v
```

测试仅构造临时 rootfs，覆盖路径门禁、账号清理、root-owned skeleton、桌面和 rotate unit 链接、DMS 设备信息过滤、greeter 实际文件门禁、locale 及首启串口/恢复静态约束。若测试主机装有 `systemd-analyze` / `niri`，还会分别验证首启 unit 与生成的 Niri 配置。测试不执行 `locale-gen`、pacman key、resize2fs、真实 greetd、密码交互或设备操作；真实完整用户会话仍需后续构建与设备验收。

## 边界

- 首启需要 USB ACM 控制台连接；未连时停留等待，不退化成共享口令、root shell 或自动登录。
- 扩容仅支持直接挂载的 `userdata` ext4；dm-crypt、LVM、overlayfs 或根设备身份不符会拒绝。
- 装配方在 `configure.sh` 之后从固定公开 commit 安装用户级 power helpers 并放入 `/etc/skel/.local/libexec/`；`configure.sh` 自身不下载或复制这些源码，首启只检查、提示并继续桌面登录。
- 尚未做真机首启、登录或显示器/旋转验证。

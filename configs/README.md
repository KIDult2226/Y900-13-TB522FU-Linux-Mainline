# Y900 配置模板

这里存放 Lenovo Y900 13"（TB522FU / SM8750）的日用配置模板，已脱敏，不含个人路径、账号、API key、局域网地址、设备序列号和私有二进制。复制到另一台 Y900 前只需替换下面几处占位符。

| 路径 | 内容 | 目标位置 |
|---|---|---|
| [`y900/niri/`](y900/niri/) | niri `config.kdl`、布局、动画、模糊、DMS include、触控手势、Y900 输出与角抓柄、脚本 | `~/.config/niri/` |
| [`y900/dms/`](y900/dms/) | Dux Shell 设置、插件设置（含 `powerUsagePlugin`、`y900DolbyProfile`）、触控手势 JSON、输出与色温 | `~/.config/dms/` |
| [`y900/easyeffects/`](y900/easyeffects/) | STAX SPIRIT S3 AutoEq 预设、蓝牙 autoload 示例、`easyeffectsrc` 片段 | `~/.local/share/easyeffects/`、`~/.config/easyeffects/` |
| [`y900/ambient/`](y900/ambient/) | Y900 环境光自动亮度 daemon、user unit、`install.sh` | `~/.local/libexec/`、`~/.config/systemd/user/` |
| [`y900/system/`](y900/system/) | AON 相机服务与 udev、注视不息屏 unit、蓝牙等待、greetd、电源、调度和 modprobe 模板 | `/etc/` 或 `~/.local/` |

## 占位符与脱敏范围

- niri 配置里的家目录统一写成 `/home/USER`，安装时换成自己的 `$HOME`：
  ```bash
  sed -i "s#/home/USER#$HOME#g" ~/.config/niri/config.kdl ~/.config/niri/cfg/gestures.kdl
  ```
- `dms/plugin_settings.json` 已删去 KDE Connect 设备 ID、DLNA 主机名和 IP；亮度设备指向 `backlight:ktz8866-backlight`。
- EasyEffects 的 autoload 文件名和 `device` 里的蓝牙 MAC 用 `XX_XX_XX_XX_XX_XX` 占位，换成 `pw-dump` 或 `pactl list sinks` 里的真实设备名。
- 蓝牙 modprobe 示例用 `XX:XX:XX:XX:XX:XX` 占位，填自己平板的原厂蓝牙地址。
- 原厂 ICC、逐机 3D LUT `.cube`、全量 vendor 固件不随仓库分发。获取与校验见 [REPRODUCE.md](../docs/REPRODUCE.md)。

## 安装顺序

1. 按 [REPRODUCE.md](../docs/REPRODUCE.md) 装好系统、内核、桌面栈和 `y900-device-support-20261230` 公开包。
2. 备份现有 `~/.config/niri` 和 `~/.config/dms`，合并 `y900/niri/` 与 `y900/dms/`，跑通 `niri validate` 后重登。
3. 按需装 `y900/easyeffects/`、`y900/ambient/` 和 `y900/system/`。

非 Y900 设备不要照搬本目录里的输出、键盘和电源配置，通用桌面安装见 [UNIVERSAL.md](../docs/UNIVERSAL.md)。

# Arch 双仓库分发设计

2027-01-02｜两个 GitHub 源仓库均已发布签名 `latest` 快照：`dux-kidult226-pacman` 的 `dux-snapshot-2027.01.02`（aarch64 + x86_64 各 8 包）与 `y900-pacman` 的 `y900-device-2027.01.02`（18 个设备包）。迁移工具 `dux-repo-migrate.py` 与中英双语指南随通用仓库最新快照（`dux-snapshot-2027.01.06` 起）发布。配套：[中英双语迁移指南](MIGRATION.md) · [签名方案](SIGNING.md) · [逐包候选表](packages.tsv) · [上线验收](ROLLOUT.md)。

## 1. 用户只需选设备

| 设备 | 项目软件源 | 默认内容 |
|---|---|---|
| Y900 TB522FU，aarch64 | `[dux-aarch64]` + `[y900-device]` | `dux-kidult226-pacman` 通用桌面、应用；`y900-pacman` 设备驱动、策略及专用软件。Android 等功能按需保留 |
| 其他 Arch aarch64 | `[dux-aarch64]` | `dux-kidult226-pacman` 中通过非 Y900 环境验证的通用软件 |
| Arch x86_64 | `[dux-x86_64]` | 同一个 `dux-kidult226-pacman` GitHub 仓库的另一架构数据库；原生构建完成后才开放 |

**通用 GitHub 仓库定名为 `KIDult2226/dux-kidult226-pacman`，同一个 GitHub Release 同时接收 aarch64（arm64）和 x86_64 两类构建产物；设备仓库保留 `KIDult2226/y900-pacman`。** 通用仓库内按架构生成独立数据库 `dux-aarch64.db` 与 `dux-x86_64.db`，pacman 源节名分别为 `[dux-aarch64]` 和 `[dux-x86_64]`。架构专用包不能混装进另一架构的数据库；原生 `any` 包只构建一次，两个架构库共享同一文件名和摘要。当前冻结基线只核实了 aarch64/any 产物，x86_64 必须先由原生 x86_64 runner 构建并通过通用性、依赖和安装测试后，才加入 `dux-x86_64.db`；尚未就绪时保留上一份可用 x86_64 索引，不能用 arm64 包替代，也不能发布空库。

官方 Arch/ALARM 源照常保留。两个不同的库要写两个节；同一节的多个 Server 只用于相同数据库和包的镜像。pacman 对重名包按库顺序选择，不能靠“哪个版本更新”消解冲突。默认将两个项目库放在官方源后，公共库在前；正式发布前消除重名，例外见第 4 节。普通设备绝不启用设备库。`any` 代表包的 CPU 架构，不代表可以跨机型使用。

### 配置样例（仅展示目标态，不可直接粘贴到旧系统）

```ini
[dux-aarch64]
SigLevel = PackageRequired DatabaseRequired TrustedOnly
Include = /etc/pacman.d/dux-aarch64.mirrors

[y900-device]
SigLevel = PackageRequired DatabaseRequired TrustedOnly
Include = /etc/pacman.d/y900-device.mirrors
```

首期两个 mirrors 文件分别只写一行：

```ini
# dux-aarch64.mirrors（x86_64 版使用另一节名和独立文件，同一 URL）
Server = https://github.com/KIDult2226/dux-kidult226-pacman/releases/latest/download
```
```ini
# y900-device.mirrors
Server = https://github.com/KIDult2226/y900-pacman/releases/latest/download
```

两个 GitHub 仓库只发完整仓库快照。GitHub Release 资产是平铺的，不能依靠 `$arch/` 子目录。`dux-kidult226-pacman` 的同一个 Release 发布 `dux-aarch64.db`、`dux-x86_64.db` 及各自的 `.files`、`.db.sig` 和全部包签名；`y900-pacman` 发布 `y900-device.db`、`.files`、签名和 arm64/any 包。GitHub Release 资产是平铺的，不依靠 `$arch/` 子目录，而是由客户端选择对应的源节与数据库 basename。aarch64、x86_64 各自运行对应的原生构建与依赖闭包检查，原生 `any` 在两库中保持同文件名同摘要。客户端节名和数据库 basename 严格对应。若本期只有 arm64 产物，不能删除或替换 x86_64 旧索引；也不能把 arm64 包塞入 x86_64 数据库。

境内上线时只更新镜像列表包，在每个文件头各加对应的境内目录，例如 `https://mirror.example.cn/arch/$repo`（占位域名，服务端按库名建目录）。若采用 CNB，按库维护固定下载通道并验证覆盖行为。两个源仍独立；不能把通用源和设备源互相填为备用。镜像原样复制签名、索引、包，禁止重跑 repo-add；包先行、索引最后，未追平不加入。故障时客户端可切回 GitHub。pacman 不会自动比较镜像新旧，也不保证签名错误自动换站。

## 2. 从已有项目到新仓库

冻结基线的三个公开 Release 对应 39 + 8 + 10 = 57 份 aarch64/any 包。按文件名匹配本地冻结归档，读取 `.PKGINFO` 并核对 `pacman -Q`：28 个通用候选进入 `dux-kidult226-pacman` 的 `dux-aarch64` 目标库（其中原生 `any` 可复用；其余需另做 x86_64 原生构建），29 个设备候选进入 `y900-pacman` 的 `y900-device` 目标库。见 packages.tsv。数量包含暂缓项，不代表已允许公开或已验证二进制完全相同；x86_64 产物尚未从基线核实。其余系统依赖继续由 Arch/ALARM 提供；不复制整个 rootfs 的 1,062 包。

| 维护入口 | 分发决策 |
|---|---|
| desktop-env-forks | 保持桌面版本清单和双架构构建权。niri、Shell、Files、Qt runtime、Quickshell、虚拟键盘、Zones 七包同批，aarch64 与 x86_64 分别构建并分别验证；qcom-va-driver 归设备。去除硬编码的板级路径与默认值后再给其他设备 |
| Y900 移植主仓库 | 设备策略、PPD、调度器、Plymouth、相机、Gaze、音频、WowType NPU、Lenovo 插件与服务归设备；手写、传输架、Greeter 等通用部分归桌面，PAM/摄像头策略留在设备侧 |
| linux | 现有内核 Release 保留给恢复和显式升级。按第 3 节拆包，禁止让通用设备得到板级固件 |
| droidloom | 当前产物有板级补丁，十包全在设备库。保留现有 base→image→runtime 精确依赖；GUI、microG、superdrag、inputflinger、图标、通知、freezer 按组合测试。通用版将来另拆 |
| PiliPlus、mark-shot、kitty、dux-gallery | 使用经审计的现有配方，通用应用各架构各一份（x86_64 原生构建，`any` 共享）；Gallery 模型单独审权并做可选包。禁止用独立项目较旧的最新附件回退冻结版本 |
| Network-Indicator、mpv-dux-y900 | 插件拟建 `dux-network-indicator`；mpv UI 与面板 LUT/HDR 分为通用 `dux-mpv-config` 和设备 `y900-mpv-profile`。只提供系统默认值，不写用户家目录 |
| dux-virtualkeyboard、dux-zones、dux-transfer-shelf、dux-camera、dux-lenovo-extras | 已被上述包消费，按源码修订追踪，禁止二次发布同名包 |
| dms-wifi-qr-scanner、video-touch-enhancer-dux 等未打包项目 | 先核实独立安装需求和依赖，通用插件优先；板级功能单拆。源码库、文档、课程项目、仅作为构建依赖的 fork 无需逐个发包 |
| 私有 y900-local-pkgs | 保留配方、输入和权限清单；仅导出逐项批准的干净二进制。清单中旧 dux-imefocus、droidloom-gapps 只作迁移识别，不能强换 microG。私有库不做公开镜像 |
| 完整 rootfs / 基础 rootfs | 保留全新安装镜像和救援工具。新镜像已预置签名 `[dux-aarch64]` + `[y900-device]` 源、公钥与首启 keyring 信任（`y900-rootfs-20270102`、`rootfs-base-20270102-pacman` 起）；旧镜像可按 [MIGRATION.md](MIGRATION.md) 迁移 |

归属判定：通用库只可依赖官方包和通用库，设备库可依赖两者。CI 在不挂载设备库的干净环境解析通用包，扫描板级路径、udev、权限、服务默认行为。无法证明通用的包先暂缓。第三方应用、模型、固件和二进制重建包逐项记录再分发权、源码提供义务与隐私审核。历史上公开过也须重审。无授权不镜像，不自动卸载用户已装版本。关键依赖未获准时阻断对应组合上线。

## 3. 系统级软件的边界

- 一期沿用 `y900-kernel-update --plan` 与原受控更新路径。二期 `linux-y900-bundle` 把 boot 镜像、DTB、initramfs、模块和校验清单放入按构建 ID 隔离的暂存目录；`y900-kernel-tools` 提供显式部署、验收及恢复。模块 ABI、外置 ko、NPU/IRIS/ICP/AON/PM3 配套件绑定同一个 build ID，不能只比较 uname -r。相同内核版本号也不可覆盖运行模块树。保留可启动旧组合，独立维护窗口才允许操作 boot_b；不添加自动刷写 hook，不自动替换 linux-aarch64。
- `y900-firmware-*` 分 DSP、相机等组件；已有音频包继续拥有原路径。逐文件对照 `y900-porting-services`、ALARM firmware 和内核安装脚本，确定唯一所有者后才移交。只打包允许分发的静态文件，逐机校准、身份、密钥、模板和运行状态不纳入升级覆盖。
- DroidLoom 保留 cell.json、Android 数据、用户映射与覆盖配置。状态迁移前单独备份；不得在 pacman hook 重建容器、删除镜像数据或重启会话。配置用 backup 数组与 .pacnew；不在升级时强行 enable 服务。
- 可选元包：`dux-desktop`（桌面闭包）、`y900-base`（最小设备支持）、`y900-camera`、`y900-android`。元包只为新装或主动选择；迁移不安装全家桶。依赖用真实包名，元包不包含运行数据。

## 4. 版本与冲突

延续包名、epoch、pkgver、pkgrel 和显式安装原因。按 libalpm/vercmp 比较版本，例如 `dux-shell-touch` 有 epoch 1，不能解析文件名猜测。相同包名、架构、版本不得更换内容；变更必须提高 pkgrel。重建包和原包若同版异内容须人工确认，不能假定来自同一维护者。

`power-profiles-daemon`、`kitty`、`gnome-clocks` 等与官方同名的 fork，建议分别引入 `power-profiles-daemon-y900`、`kitty-dux`、`gnome-clocks-dux`，声明正确的版本化 provides 与 conflicts；不使用无条件 replaces。校验真实依赖和反向依赖，旧 fork 经可验证来源识别后，在独立确认的完整事务中换名。官方原版用户保持原版；来源不明或 PPD 即将被官方版本覆盖时停止自动迁移。设备专用元包直接依赖专用包名。检查所有启用仓库重名，不能只查这三项。

## 5. 发布契约

1. 每个配方只认一个生产者。维护 `catalog`：包名、归属、架构、上游仓库与提交、配方、许可证明、依赖组、替代关系、测试和保留策略。各项目仍发各自的 Release，聚合器只消费明确批准的清单和 SHA-256，禁止按账号抓取全部资产。
2. GitHub-hosted 原生 ARM64 / x86_64 分别干净构建，Y900 不编译。已核验包复用，不同平台不重复构建同一版本。对公开脚本、tar、deb 用 PKGBUILD 规范安装；校验来源、路径、权限、依赖和 hook。第三方输入不可访问签名私钥。
3. 聚合器串行锁定快照，继承上一稳定版未变包；显式批准退役。受保护环境签包，按架构在空目录用 repo-add 一次加入完整集合，再签数据库和 files。把符号链接解引用到独立上传目录；每库都发布真实 `.db`、`.files`、对应 `.sig` 和各包签名。生成签名快照清单、兼容范围、中文说明、变更与回退指引。
4. 独立离线主密钥、可轮换签名子密钥；只在受控签名环境接触签名能力。首次通过独立可信渠道核对完整指纹，验证引导包后建立 pacman 信任；禁止静默信任下载页上同源新钥。提前发双钥 keyring，确认旧机可更新再切换。密钥泄露时暂停、撤销、重新引导。GitHub 校验和不能替代签名。
5. 草稿回验后发非 latest 候选，按固定候选地址匿名验签、隔离 pacman 同步、下载和测试。确认两库 N/N-1 混合组合均安全，再逐库切 latest；不能跨库原子切换。破坏性升级先发向后兼容过渡版本，无法兼容时冻结整批。保留上期包文件与签名供旧索引下载，数据库每名只索引目标版。数据库及签名切换竞态仅允许整组重试，绝不降级签名策略。
6. 把两个项目库的快照、官方依赖版本和兼容范围写入发布记录。同步失败停止推广；已切换时恢复上一兼容组合。历史 Release 保留，回退服务端入口不会降级客户端。普通 pacman 不防重放，迁移工具另校验签名清单序号和有效期。分卷 rootfs 与 pacman Release 分开。

参考：[pacman.conf](https://man.archlinux.org/man/pacman.conf.5) · [repo-add](https://man.archlinux.org/man/repo-add.8) · [GitHub Release 链接](https://docs.github.com/en/repositories/releasing-projects-on-github/linking-to-releases)
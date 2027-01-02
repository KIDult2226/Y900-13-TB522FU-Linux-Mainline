# Y900 13 / TB522FU 完整桌面首装包

面向 **TB522FU（SM8750）** 的 Arch Linux ARM、niri 和 Dux。适用于从原厂系统全新安装；已经在使用 Arch 的设备应走 [板端更新](REPRODUCE.md#210-板端自更新release-直装与回退)。这条新装路径还需要在备用机做完整冷启动验收。不要用唯一的日用机做首装测试。

## 拿到安装包后

1. 先确认平板的型号、**原厂 2.5.10.076、活动槽 B、已解锁、电量高于 60%**。另存个人数据、原厂分区和校验值，保留可回退的原厂启动文件。解锁会清空数据且目前没有公开回锁路径；写入 `userdata` 将再次覆盖其内容，恢复启动镜像不能找回用户数据。安装器不会替你解锁、切槽、重启进系统或修改 GPT。
2. 只使用可信构建的完整安装包。用独立可信渠道核对发布者、源码提交和压缩包摘要后解压到一个空目录；包内同源 `SHA256SUMS` 只校验一致性。Linux 主机需要 Python 3.11+、bash、coreutils、e2fsprogs、util-linux、zstd。仅准备镜像留出 40 GiB 以上可用空间。刷写和回读合计建议预留 40 GiB 以上，个人数据备份另计。请使用普通用户准备镜像。
3. 当前候选 rootfs 已随构建加入并校验机型级 firmware、SSC runtime/config、31 项实机 factory sensor-calibration records，以及清除已知 OV13B10 serial 字段的 camera EEPROM/OTP 快照；正常 `prepare` 不再需要原厂 `vendor/` 转储。旧版/自定义基础 kit 若仍需从自己的 stock `vendor/` 补注入，才传 `--vendor /path/to/vendor`。相机运行时仍读板上 NVMEM；运行期 gyro 学习表、日志、人脸模板与用户数据不随 rootfs。

在解压后的目录执行下列命令。`verify` 和 `prepare` 不访问 USB，不写平板：

```bash
python3 flash/arch/install-full.py verify
python3 flash/arch/install-full.py prepare --output "$HOME/y900-new.img"
```

`prepare` 展开压缩的 32 GiB ext4，生成新的文件系统 UUID，按清单逐件校验镜像内 firmware，再通过 `e2fsck -fn` 后才创建输出。只有显式提供 `--vendor` 时才会覆盖注入该目录中通过清单校验的文件。输出路径必须尚不存在。成品含机型级固件；若使用 `--vendor`，成品也含该设备来源固件，请不要上传。`boot_b.img` 必须与根镜像使用同一次构建，校验清单包含这两者。

**写入前先看 [EDL 前置检查、命令和失败处理](FULL-FLASH.md)**。已有 `prepare` 结果时，把生成的镜像与同包的 `boot_b.img` 传给 `flash-full.py`。也可一次执行 `install-full.py flash --output /path/to/new.img -- ...`，把文档中除 `--root-image` 与 `--boot-image` 外的参数放在 `--` 后；未明确授权写入时只生成镜像和计划。不要把两条路径串起来重复生成同一个输出。首次启动请先接好 [USB ACM 控制台](FULL-FIRSTBOOT.md)，创建自己的管理员并设置密码。没有统一 root 密码。

电源键、音量键和合盖处理用 `dux-lenovo-extras` 公开提交 `7a976af9` 中按 SHA-256 核对的 6 个脚本和服务，随新用户模板安装。不安装写入固定用户目录的旧插件包；截图组合键依赖的 `mark-shot` 未预装。浏览器快捷键使用 Firefox。 相机 broker/前端（`dux-camera`）暂不预装：当前公开设备包仍含固定的个人目录路径，仓库配方已修复，待重新构建并发布后再纳入；桌面其余组件不受影响。

## 电源策略

`scripts/full/build-exact.sh` 在 GitHub-hosted 原生 ARM64 容器的空目录里安装冻结的 1,062 个软件包（含 PPD **0.30-18**、Plymouth **1.4.0-1**、DroidLoom v75 与 WowType），叠加匹配内核 release 的完整运行模块、固件和校准，以及 7 个静态 WowType 模型，生成 32 GiB ext4 镜像。包自带的 `/etc/power-profiles-daemon.conf.d/90-y900-power.conf` 必须通过 2 W、55°C 启动、60°C 目标、ScxLavd 关闭的检查并由包拥有；`power-mode.txt` 记录策略，`ppd.json` 记录实际版本、包摘要和配方提交。仍需真机核对限频、发热和功耗。

## 维护者：构建与核查

- 维护者在私有 `y900-full-rootfs` 仓库运行原生 ARM64 `rootfs-full` 工作流，下载冻结包输入和最新完整内核 release，执行 `scripts/full/build-exact.sh` 生成 kit；kit 经公开 Release 草稿回验后自动转为正式 Release。构建记录 `packages.json`、`kernel.json`、`packages.txt` 与 `revision.txt`；用户请从 [完整 rootfs Releases](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases?q=rootfs) 获取最新正式版。
- [采集与比对](FULL-REFERENCE.md)：参考机只读导出包、显式标记和启用的服务。原始记录、候选列表和差异报告仅供本地审阅。不要提交清单、用户目录、系统备份或任何私有源凭据。审核新增应用的许可、架构、依赖和兼容性后，再修改 `scripts/full/desktop-packages.txt`；每行一个官方包名，注释独占一行。`session-packages.txt` 列出首启依赖。选用官方包功能集，不自动复制测试版、远控软件、开发环境或商业应用。
- [公开软件包](FULL-PACKAGES.md) 与 [内核组件](FULL-KERNEL.md) 分别准备。构建使用 GitHub-hosted 原生 ARM64，经 GPG 验证的 ALARM 容器；`pacman` 在空目录安装 `base`、官方软件和下载后校验的公开包。仅构建时使用临时文件仓库。不会从平板复制 `/etc`、`/var`、`/home` 或已用磁盘块。制作 ext4 前核对账户、首次启动服务、网络连接、主机密钥和随机种子等；规则只覆盖明确检查的路径，不能取代逐项审阅软件与固件的分发许可。
- Full-rootfs 专用的人工 config delta、sudoers 原子安装检查及模块完整保留测试见 [FULL-CONFIG-DELTA.md](FULL-CONFIG-DELTA.md)。该增量目前保持手动入口，不在 build 脚本中强制应用；目标内核/首启最终验收由 rootfs 组负责。
- 设备上的常规包走 ALARM 与两个强制签名仓库：`[dux-aarch64]` 和 `[y900-device]`（`SigLevel = PackageRequired DatabaseRequired TrustedOnly`，放在官方源之前，设备包优先）。构建会在 rootfs 中预置仓库管理块、`/etc/pacman.d/dux-aarch64.mirrors`、`/etc/pacman.d/y900-device.mirrors` 和 `/etc/pacman.d/keys/` 公钥；首次启动初始化本机 keyring 时导入并本地签名两把公钥，不再写入旧 `[y900]` / `Optional TrustAll`。首次启动完成并联网后直接执行 `sudo pacman -Sy` / `sudo pacman -Syu`。已安装旧系统的迁移步骤见 [pacman/MIGRATION.md](pacman/MIGRATION.md)。内核与模块按同一 Linux release 配套更新（`y900-kernel-update --plan` 只读预览）。未配置私有 `[y900-local]`。不预装 Android 用户数据、第三方登录、运行期 SSC state、已识别的相机模块 serial、脸部模板或蓝牙身份；机型级静态固件、SSC runtime/config、factory sensor calibration、脱敏 camera calibration snapshots 与静态 WowType 模型已包含，DroidLoom 在首次登录时按新用户配置。
- 新基础 rootfs（`rootfs-base-20270102-pacman` 起）同样预置 `[dux-aarch64]`/`[y900-device]` 签名源、公钥和 `y900-pacman-repos-firstboot.service`，首启自动初始化 keyring 并信任仓库公钥。旧 `y900-rootfs-20270101`、`rootfs-base-20270102`、`rootfs-base-20261230` 不含新签名源，在新 rootfs 构建并校验通过后移除；仍在使用旧镜像的设备可按 [pacman/MIGRATION.md](pacman/MIGRATION.md) 迁移。`make-rootfs.sh` 仍只负责底包/overlay/固件拼装；完整镜像使用独立入口，**不要用基础流程重设完整版的口令**。

本地验证：`fakeroot python3 -m pytest -q tests/full`（部分测试用 fakeroot 模拟 root 属主和权限）。发布前还要在真实备用机完成备份、分区核验、首装、断电冷启动、首启账户恢复、桌面触控与软键盘、网络、音频、休眠唤醒、包更新和可回退性验证；记录版本和制品摘要。打包链接与校验值一致、许可和中英发布说明通过审查后才能发布。

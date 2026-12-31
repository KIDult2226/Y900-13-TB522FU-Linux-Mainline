# Full rootfs 公共 pacman 包 staging

`scripts/full/stage_packages.py` 在 **Ubuntu runner 主机**从两个真实公开 GitHub Release 下载并校验预编译包；不编译、不安装到系统、不访问设备，也不处理内核或 companion。产物适合复制到 ARM 容器，在容器内用 `repo-add` 建临时仓库。

```bash
export TMPDIR="$(mktemp -d)"
python3 scripts/full/stage_packages.py --output "$TMPDIR/packages-live"
# 可固定任一来源；不传时各自选择最新非 draft、非 prerelease 且带 SHA256SUMS 的匹配 Release
python3 scripts/full/stage_packages.py --output "$TMPDIR/packages-live" \
  --desktop-tag desktop-... --support-tag y900-device-support-...
```

下载缓存默认位于 `$TMPDIR/pkgs-cache`（可用 `PKGS_CACHE` 覆盖）。缓存键绑定来源仓库、release tag、资产名和期望 SHA-256；复用前重新校验，不匹配时保留原文件并报错。可将输出目录放在 `$TMPDIR` 下；临时检查文件不使用系统 `/tmp`。

输出：

- `*.pkg.tar.zst`：aarch64 桌面栈与经过筛选的 Y900 支持包。
- `packages.txt`：包名，一行一个，排序后可直接用于审阅/脚本。
- `sources.json`：来源仓库、tag、来源 `SHA256SUMS` 自身摘要，以及每个被选包的 SHA-256、包名、版本、架构、depends/conflicts/provides。

当前选择基于 `scripts/full/public-packages.json`：

- 桌面 release 的七个 ALARM 包：`niri-dux-touch`、`dux-shell-touch`、`dux-files-touch`、`dux-qt-runtime-git`、`quickshell-git`、`dux-plugin-zones`、`dux-plugin-virtualkeyboard`。若 release 留有多个候选版本，优先排除文件名明确标为 alpha/beta/rc/pre/dev 的候选，再按资产名确定性选择排序靠后的版本；若 release 对该角色只发布 beta 候选，则保留该唯一资产并在 `sources.json` 原样记录其版本，供用户决定是否接受。会从 `.PKGINFO` 核对实际包名与架构。
- 设备支持 release 的桌面/实机支持子集：`dux-greeter-git`、`power-profiles-daemon`、`tb522fu-desktop-policy`、`y900-audio-firmware`、`y900-porting-services`。与七个桌面包合计 12 个；其中 PPD 0.30-15 在构建时按公开配方重建为 0.30-16，不直接安装 staging 中的旧包。

电源配置说明：staging 当前仍收到 `power-profiles-daemon 0.30-15`，但完整 rootfs 的 `build.sh` 会按本仓库公开 `packages/power-profiles-daemon` 配方（0.30-16）在原生 ARM64 容器中重建它，并拒绝低于 0.30-16 的构建结果；并不是直接把 staging 的 0.30-15 装进镜像。`ppd.json` 记录重建结果。

实机包审查结论：暂不收入公开 `dux-camera` 与仅它依赖的 `braun`。当前 `y900-device-support-20261230` 中旧 `dux-camera` 的 system broker 服务和 meishe helper 仍把 `DUXCAMERA_STOCK_DIR` 写死在 `/home/<user>/...`；仓库 `packages/dux-camera` 已用 `1000-remove-hardcoded-home.patch` 修复配方并改为系统路径 `/var/lib/y900-camera/stock`，但在重新构建并发布新公开包前，不能让旧包进入公共 rootfs。相机 broker/前端因此暂不预装。`dux-lenovo-extras` 的公开旧包同样写入固定个人目录，构建时只用经过 SHA-256 核对的 `dux-lenovo-extras` 固定提交中的 6 个用户/会话 helper 并放入 skeleton；配方已改为全局 `/etc/xdg/quickshell/dms-plugins/lenovoExtras`，仍需后续发版。检查器拒收包内 `home/` 和 `root/` 成员路径。`y900-fd-3a` 是可选相机 provider，不在本桌面基础集合中。

有意不收入 `tb522fu-camera-isp`：配方归档 `tb522fu-cc14.tar.gz` 含来源标记为 “unit calibration” 的三摄 CC14 数据，未找到独立的再分发授权说明；也不收入 `y900-ipe-3a`（配方明确含 proprietary license、stock ICP/HWL assets）、内核/companion、额外固件/runtime 大归档、DroidLoom/闭源应用、Dolby 桥接、Gaze、与特定内核 ABI 绑定的 `v4l2loopback-y900`，以及和桌面虚拟键盘冲突的 `dux-imefocus`、会与 ALARM `scx-scheds` 冲突的 `scx-scheds-y900`。不把公开可下载误当成明确授权；增加这些功能前先核实许可和用户数据边界。

## 校验与依赖边界

脚本先从 GitHub Release API 选择公开正式 release，再读取其 `SHA256SUMS`。每个下载包必须在清单里恰好命中一个 basename，且 SHA-256 与 GitHub asset digest（若 API 提供）一致。包还必须满足：资产架构后缀符合 aarch64/any、tar 成员路径不含绝对路径、链接解析不得逃出包根、`.PKGINFO` 是唯一的常规文件且包名与选择名相同、架构为 `aarch64` 或 `any`。检测选中包彼此的 `conflicts`；外部 `depends` 留给目标 Arch Linux ARM 官方仓库解决，并完整记录在 `sources.json`。脚本不会下载 ALARM 依赖或生成仓库数据库。正常使用 Python HTTPS；若其网络证书/连接路径失败，会依次用系统 `curl`、`gh release download` 重试下载。检查 `.pkg.tar.zst` 需要 GNU tar 与 zstd 支持。

因此这些包**不是完整离线依赖闭包**：在 ARM 容器的临时 repo 中 `repo-add` 后，使用者仍需将 ALARM 官方 aarch64 仓库配置为可访问的依赖来源，或另行准备其依赖包。特别是 Dux Shell / Qt runtime / niri 的大部分依赖属于 ALARM 官方仓库；greeter 依赖 `greetd`；音频和 porting 服务也依赖 ALARM 软件包。设备策略包也有系统库依赖。`packages.txt` 仅列本 staging repo 的包，不应误当完整安装事务清单。

注意 `tb522fu-desktop-policy` 的公开 recipe 声明了严格 ABI 依赖（例如 `libLLVM.so=23.1-64`、`libdisplay-info.so=4-64`、`libinput.so=10-64`，以及 Qt 6.12 范围）。如果目标 ALARM 仓库/对应桌面 release 不提供这些确切 soname 版本，该包会阻塞 pacman 事务；不能用忽略依赖或 `--nodeps` 绕过。此时应在受控 rootfs 仓库验证后决定暂时排除此包或同步匹配 ABI 包。

当前实际抓到的 desktop release 中 `dux-shell-touch` 资产版本带 `2.3.beta`；Release 本身是正式非 prerelease，但包版本仍标 beta。stager 保留了该唯一公开资产并在 `sources.json` 明示，不把它伪装成 stable。若 rootfs 只接受 stable shell，应通过 `--desktop-tag` 固定到仍同时提供七个所需包的较早正式 release，再重新 staging。

验证仅使用离线 unittest：

```bash
python3 -m pytest -q tests/full/test_stage_packages.py
```

## 当前公开 release 核查记录

本次实跑解析到桌面正式 release `desktop-2026.12.31.1`（含 `SHA256SUMS`、双架构包；aarch64 七个角色）和设备支持正式 release `y900-device-support-20261230`。这些 tag 仅是核查时快照；脚本默认动态发现，不将它们作为永久版本 pin。当前 Dux Shell 包版本带 `2.3.beta`，原因与处理方式见上文。脚本的排序选择规则需覆盖资产命名变化；若上游改用不具版本排序语义的命名，应先更新选择逻辑并测试，不要假设“字典序最大”永远代表兼容版本。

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

2027-01-01 里程碑的完整 rootfs 直接安装冻结的 **1,062 个精确软件包**（标准 ALARM 兼容包 + 公开/本地 Y900 包 + 桌面栈 + DroidLoom + 固件/校准数据），不再使用选择性子集过滤；包含 PPD `0.30-18`、Plymouth `1.4.0-1`、相机/音频/NPU/电源/DroidLoom 扩展与 7 个 WowType 本地模型文件。构建时对每个包校验 `.PKGINFO` 名称/版本/架构、摘要并由本地仓库解析依赖；公开 release 资产以各仓库的 **Releases 页面最新正式版** 为准（完整 rootfs 见 [完整 rootfs Releases](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases?q=rootfs)）。

legacy 的 `scripts/full/stage_packages.py` 与 `build.sh` 只保留给旧的精简/选择性构建流程；正式完整 rootfs 由 `scripts/full/build-exact.sh` 使用冻结输入构建，详见 [FULL-ROOTFS.md](FULL-ROOTFS.md)。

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

本次实跑解析到桌面正式 release `最新桌面 release`（含 `SHA256SUMS`、双架构包；aarch64 七个角色）和设备支持正式 release `最新设备支持 release`。这些 tag 仅是核查时快照；脚本默认动态发现，不将它们作为永久版本 pin。当前 Dux Shell 包版本带 `2.3.beta`，原因与处理方式见上文。脚本的排序选择规则需覆盖资产命名变化；若上游改用不具版本排序语义的命名，应先更新选择逻辑并测试，不要假设“字典序最大”永远代表兼容版本。

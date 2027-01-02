# 迁移实现与上线验收清单

状态（2027-01-02）：正式签名源快照、迁移工具第一版、新的签名源 rootfs 构建链路已落地。配套 [设计](README.md) 与 [中英双语用户指南](MIGRATION.md)。真机升级验收、离线完整回退演练仍按本清单逐项记录，不因源上线而自动视为通过。

## 已完成的验证

`dux-kidult226-pacman` 的同一个 GitHub Release 同时承载 aarch64 与 x86_64 产物：两份架构索引分别验证，`any` 包在两库同文件名同摘要。早期冻结基线只含 aarch64/any；后续正式快照已补齐 x86_64 原生包并通过发布工作流签名验证。

- 早期隔离验证：使用临时 DBPath、独立 GPG 密钥环及一次性测试密钥，按 packages.tsv 生成本地索引并核对 `pacman -Sl`；未签名或破坏签名的索引被拒绝，测试密钥已销毁。
- 正式签名快照验收：匿名下载并核对 GitHub digest、`SHA256SUMS` 与全部 `.sig`，在独立 GNUPGHOME 用主仓库公钥验签；在临时 DBPath 用 `pacman -Sl/-Si/-Fl` 核对包名、版本与架构。
- 本机 x86_64 迁移验收（CachyOS，2027-01-02）：按 `MIGRATION.md` 信任 `dux-kidult226-pacman` 公钥，`dux-repo-migrate.py plan/apply/verify` 生成 `[dux-x86_64]` 源并刷新索引；随后从仓库安装/升级全部 8 个 x86_64 包（`dux-files-touch`、`dux-gallery`、`dux-plugin-virtualkeyboard`、`dux-plugin-zones`、`dux-qt-runtime-git`、`dux-shell-touch`、`niri-dux-touch`、`quickshell-git`），pacman 事务无移除/替换。安装后 `pacman -Qk` 全部 8 包 0 缺失文件，`niri validate` 通过，`dms version`/`dms doctor`、`niri --version`、`qs --version` 正常，运行中的 `niri.service`/`dms.service` 保持 active。完整桌面重启/新版本会话与 Y900 真机回退仍按发布流程单独验收；不得把未验证项写成已通过。

## 先修复旧入口

- 本次核对时，移植主仓库 GitHub `latest` 返回完整 rootfs。此前设备支持文档中的无 tag 下载可能误取整套镜像。设备支持与 rootfs 各自按 tag 前缀分页查询正式发布、按发布时间选择，先检查预期资产再下载。网页入口使用[设备支持发布列表](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases?q=y900-device-support)和[rootfs 发布列表](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases?q=y900-rootfs)，自动化不得解析网页。新版 pacman 专仓才使用独占 latest。
- 现有 desktop-env-forks 正式发行有 8 份 ARM 包；实际下载 `y900.db` 只有 `dux-plugin-virtualkeyboard`、`dux-plugin-zones` 两条 desc。不可据此推断用户只安装过两个包。先冻结旧通道、保留原资产，另建候选核对历史各架构与已安装内容；不可把新设备库发布到旧地址。旧地址不能被直接重定向到新数据库。
- 已完成：`scripts/full/build-exact.sh`、`scripts/full/build.sh`、`build-rootfs-base.sh` 及私有 `rootfs-full.yml` 改为写入签名 `[dux-aarch64]` + `[y900-device]` 管理块、公钥与镜像文件，首次启动自动初始化 keyring 并本地签名仓库公钥；旧的 `[y900]` / `Optional TrustAll` 与旧无 pacman 仓库 rootfs 不再作为新安装入口。主仓库 README、REPRODUCE、PACMAN-REPO-Y900、FULL-ROOTFS、FULL-FIRSTBOOT、OTHER-DISTROS、PACKAGING-MATRIX/STANDARD 与双语 MIGRATION 已统一；严禁重写历史镜像内容或替换同名已发布包。

## 迁移工具与落地记录

第一版迁移工具 `dux-repo-migrate.py` 已随通用仓库当前快照 `dux-snapshot-2027.01.07` 发布，与双语 `MIGRATION.md`、两把公钥和对应 `.sig` 一起分发；工具无需预先启用新源即可运行。首次信任由用户核对完整指纹后导入公钥建立，不能假设旧 `Optional TrustAll` 是可信根。新 rootfs 在首启自动完成相同的公钥信任，无需运行迁移工具。当前实现范围如下；完整升级与包级回滚继续作为独立人工步骤，不塞进迁移脚本。

| 已实现/后续接口 | 当前契约 |
|---|---|
| `dux-repo-migrate.py plan` | 无需 root；只读检查并生成脱敏计划 JSON、计划摘要和有效期，不泄露原始 `pacman.conf` |
| `apply --plan <摘要>` | 提权后重新检查输入，先备份配置，再只切源；不升级、不删除、不降级任何软件包 |
| `verify` | 复核配置、密钥信任与同步索引/签名；索引需在联网 `pacman -Sy` 后存在 |
| `rollback --id <编号>` | 恢复换源前配置与镜像文件，检测后续变更；不降级已升级包，升级后按发布说明整组恢复 |
| `upgrade-plan` / `upgrade` | 未纳入迁移脚本；首次完整升级按 MIGRATION.md 先看 `pacman -Qu` 并单独确认 `pacman -Syu` |

### 只读规划

1. 通过 pacman-conf/libalpm 解析实际配置、递归 Include、Server、Usage、架构、签名、IgnorePkg/Group、HookDir；另记录配置来源行。禁止执行配置中的 shell 字符串。仅自动识别 `[y900]` 加已知 desktop-env-forks URL；未知同名、自定镜像、重复节、通配符多处定义和无法安全写回的 include 均转人工。只装过本地包、没有旧节的 Y900 也支持。
2. 要求 aarch64、`/etc/tb522fu/board` 为 `lenovo-tb522fu`、设备树 model/compatible 与实机白名单相符。旧机缺标记、交叉架构 chroot、信号矛盾或存在板级包但机型未知时停下核实；绝不凭旧库名猜机型。已确认的普通设备只选通用。离线、时钟不可信、锁占用、磁盘不足、未处理上次事务均不写。
3. 用本地数据库读取全部包、安装原因、文件清单、版本和关键配置哈希。`pacman -Qm` 仅辅助，不能判定来源。按本机记录匹配签名迁移目录，识别可信缓存包、历史文件摘要、补丁、服务及用户改动。同名同版不重装，已验证旧版本正常升级，更高版本不降级；同版不同内容、未知 fork、手工覆盖、旧版 imefocus 与虚拟键盘冲突必须单列。无接替包保留为本地包，提示后续维护风险。
4. 保留 `/etc/pacman.d/tb522fu.conf` 和用户自定义锁。现有策略涉及内核、固件、upower、Greeter、输入法、DroidLoom、相机、VA 驱动等。由 `tb522fu-desktop-policy` 后续版本逐组解除经验证的项目锁；用户锁不动。依赖不满足阻断升级，不用临时忽略依赖强过。`[y900-local]`、其同步服务与本地缓存默认保留；重名冲突时转维护者模式，不调整顺序或删库。
5. 用临时 DBPath、CacheDir、GPGDir、日志和配置副本，复制一致的 local 数据库，禁用真实 hook 和写入；在隔离环境同步所有启用源，验证签名、快照、完整性、依赖求解、完整升级事务及反向依赖。用目标文件清单比对本机归属，不能只靠 `--print`。无归属文件也不自动覆盖；必要时逐路径备份并单独批准接管。发现 PPD/kitty 等错误替换、意外卸载、破坏性 hook 或不可支持的旧 ABI，就不切源，给出具体包名和补救说明。

### 切源与恢复

- 保存 root 专用、权限 0700 的事务目录：原配置与被修改的 include、权限/属主、镜像列表、原同步索引、包清单与显式安装原因、信任变更记录和恢复程序。单独保留校验过的离线恢复介质。不导出私人密钥。记录旧文件摘要及每一步，持久化后才提交。工具互斥，并与包管理器协调；遇锁中止，不删除他人锁。
- 先准备可信材料、镜像列表、已验证索引，再通过同文件系统临时文件和原子 rename 切配置；涉及多个文件时使用事务日志、断电续作与反向恢复，不能假定跨文件原子。使用 libalpm 同步新项目库，不单独刷新正式系统的官方库；保持旧索引可恢复。若计划和实时快照不一致须重新规划。旧节只在新库通过检查后停用，保留原文备份。已迁移的重复执行必须零修改。
- 切换后重新核对包版本和安装原因（除明确列出的引导包外零变化）、源列表和索引覆盖。失败立即恢复原配置、原同步状态和本次新增信任，已有信任及其他仓库不动。若备份后用户另有编辑，停止自动覆盖并提供差异。程序中断后先按日志恢复再允许升级。
- 首次完整升级前保留受影响的旧包、依赖、配置及数据备份，包含官方包；无法取得一致回退集时要求可验证的系统备份，ext4 不假设有快照。停用冲突的旧更新任务须单独获准。先在克隆环境演练完整 `-Syu` 和必要的显式换名，确认事务再执行。升级失败不能假定 pacman 自动回滚。已升级系统按兼容整组恢复旧二进制、依赖和配置，避免只还原 pacman 数据库；容器数据有迁移时从匹配备份恢复。内核未改，无需刷分区。

## 分阶段开放

| 阶段 | 放行条件 | 不通过时 |
|---|---|---|
| 0 盘点 | 对照 packages.tsv、官方仓库、第三方许可和敏感资产；修正旧下载选择器和索引验证 | 保留旧源，阻止不合规资产进入镜像 |
| 1 GitHub 候选 | 通用仓库同时验收 aarch64 与 x86_64 两份 `.db`（x86_64 未就绪时保留旧库，不发空库）；每架构验证名称、版本、架构、文件名、摘要和签名与目标清单完全相等；`any` 在两库摘要一致；匿名 GET 逐包回验，隔离 pacman 下载成功 | 候选不转 latest |
| 2 离线演练 | 冻结完整镜像副本、历史基础系统、手装机、普通 ARM64、x86_64 分别在对应架构验证；x86_64 仅验收原生构建产物、开发机逐类验证；连续两次 apply 第二次无变化，离线 rollback 复原 | 按机型/版本缩小开放范围 |
| 3 小范围实机 | 经授权的独立测试机验证换源、完整升级、恢复、重启、登录、Wi-Fi、音频、相机、电源、休眠、DroidLoom，核对 boot 分区未变 | 暂停并恢复上个兼容快照 |
| 4 正式上线 | 发布签名工具、公钥核对渠道、中文指南与已验证版本表，再将新镜像默认改为新源。建议旧渠道至少保留 90 天且跨两个稳定周期，未覆盖设备继续保留 | 旧用户可继续使用原配置，明确旧渠道维护期限 |
| 5 境内镜像 | 在境内实测匿名下载、Range、超时切换、缓存过期、缺包和签名一致性；只更新镜像列表 | 回到 GitHub，无需第二次换源 |

故障注入至少覆盖：签名缺失/错误、旧快照重放、两库不同步、数据库仅两条、缺失 x86_64、磁盘满、重复节、锁占用、版本 epoch、未归属文件、用户定制 IgnorePkg、旧 PPD 被官方包替换、分阶段中断和升级后恢复。保留每项证据；未完成实机测试标记 pending-board。

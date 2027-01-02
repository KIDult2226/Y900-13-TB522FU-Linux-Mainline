# Y900 / TB522FU Arch Linux 复现教程（Release 优先 / 最短路径）

对象：联想拯救者 Y900 13（Lenovo TB522FU，SM8750 / Snapdragon 8 Elite，Adreno 830，BOE NT36536E 3840×2560 120 Hz 双 DSI）。**8+128、12+256、16+512 等所有 SKU 均适用（仅 RAM/UFS 容量不同）**：SoC/屏幕/外设相同，仅 RAM/UFS 容量不同；所有内存、userdata 起点/大小与 rootfs 身份都按设备实际值动态处理，不再写死 16+512 参考值。

起点：原厂 Android ZUI 2.5.10.076，B 槽。
终点：Arch Linux ARM64 运行在 `userdata`（ext4）上，niri + Dux Shell 桌面、全硬件补丁内核（含 AON 注视、Gaze、NPU/IRIS/相机/手写笔/ath12k 修复）、中文输入、Android 应用（DroidLoom）、音频与 Y900 配置模板可用。

## 0. 最短路径（先看这里）

**两条路线，优先使用 Release，不需要编译内核/应用源码：**

- **A. 已经有 Arch 系统的平板升级/修复** → 先按 [pacman/MIGRATION.md](pacman/MIGRATION.md) 把软件源迁移到签名仓库 `[dux-aarch64]` + `[y900-device]`（需要 root；旧系统也可继续按原配置工作，但新包与文档以双仓库为准），再执行 [2.10 板端自更新](#210-板端自更新release-直装与回退)。从 `KIDult2226/linux` 的最新合适 Release 下载 `Image`、`modules.tar.gz`、DTB、portable `boot_b` 与 userspace tar；脚本按资产自动发现 release（可用 `RELEASE_TAG` 固定）并自动校验 SHA-256、备份、安装及回读核验 `boot_b`。
- **B. 全新安装（推荐）** → 直接使用内置签名 pacman 仓库的[完整 rootfs](FULL-ROOTFS.md)（`y900-rootfs-20270102` 起；首启自动初始化 keyring、导入并信任仓库公钥），按 [FULL-ROOTFS.md](FULL-ROOTFS.md) 准备和刷入并在首启完成账户设置；或按 2.1–2.9 用新的 `rootfs-base-20270102-pacman` 底包制作基础 rootfs（同样已预置签名源与首启 keyring 信任服务）。内核、`boot_b`、模块、DTB 取自 `KIDult2226/linux` 的合适 Release（资产名见 [2.10](#210-板端自更新release-直装与回退)）；本机使用仓库内的固件和 SSC runtime inputs 生成 rootfs overlay（`make-rootfs.sh`，不编译）。不需要用户另行提供 stock dump；只有维护者改内核/发新 release 时才看 [maintainer/BUILD-AND-RELEASE.md](maintainer/BUILD-AND-RELEASE.md)。
- **C. 只更新用户态（不换内核）**：Release 的 userspace tar（`y900-*userspace-*.tar.gz`，文件名随 release 变化）与 `configs/y900/` 模板可直接安装；`y900-porting-services` 也可从 `[y900-device]` 或 `[y900-local]`/模板更新。

| 步 | 目的 | 做什么 | 判据 |
|---|---|---|---|
| 1 | 解锁并留回退底牌 | 9008 EDL 备份 LUN4/LUN0，UBL 解锁，恢复原厂 LUN4 GPT 与 `boot_a/boot_b` | `fastboot getvar unlocked` 为 `yes` |
| 2 | 准备固件 | 直接使用仓库内置 `bundled` 输入生成 firmware 与 runtime overlay（无需提取原厂 `vendor/` 或 root Android） | 108 个文件对上 [firmware-manifest.tsv](../flash/arch/firmware-manifest.tsv) |
| 3 | 生成 rootfs（不编译） | `make-rootfs.sh` 拼装 Arch base + overlay + 固件；`boot_b` 直接下载 Release 的 universal 镜像 | ext4 标签 `arch`、`/etc/y900-arch-root` 含 board/root 标记 |
| 4 | 写入并首启 | 从**本机 GPT** 解析 `boot_b` 与 `userdata` 的 LBA，9008 写入并回读核验 | 串口 `1d6b:0104`，`root/arch` 登录，`resize2fs` 扩满 |
| 5 | 桌面与 Y900 配置 | 联网，使用已预置的签名 `[dux-aarch64]` + `[y900-device]` 源（旧系统先按 MIGRATION.md 迁移），装预编译桌面包/插件/模板；安装自适应 ZRAM 与内存策略 | `niri-session` + DMS 进入桌面；`niri validate` 通过；`df -h /` 显示实际 userdata 大小 |
| 6 | 后续更新/验收 | 之后用 2.10 的板端自更新脚本/请求；无需再编译 | `uname -r` 为 loom10；模块/服务/UPower/输入设备正常 |

每一步先写“目的”，再给命令；不适用于你的情况的可选步骤可以跳过。命令按 Linux / WSL2 / 容器 / macOS 终端写，Windows 原生工具做同一件事，对照 1.1 表操作即可。

> 只支持当前槽位 `_b` 且固件为 2.5.10.076 的设备。2.0.15.026 的 `gpt_main4` 不是本机的 GPT，不能混用。解锁会清空 Android 数据，且**没有公开回锁路径**。
> **SKU 差异**：参考机是 16+512（文档里的示例 LBA `userdata=6448808`、`boot_b=331552` 和 `~448 GiB` 仅为参考）；8+128/12+256 必须跑 `flash/arch/gpt-part-info.py` 用自己的 GPT dump 取实际起点/大小，不要复制参考数字。内存策略（ZRAM、`vm.min_free_kbytes`、DroidLoom memory-pressure）按 `MemTotal` 自动缩放。


### 0.1 SKU 平衡策略（8+128 / 12+256 / 16+512 等）

所有 SKU 共用同一套内核/桌面/Release；只有 RAM/UFS 容量不同，以下均由脚本按实际设备值计算，而不是写死：

| 项 | 实现 | 8GB 级 | 12GB 级 | 16GB 级 |
|---|---|---|---|---|
| userdata 起点/大小 | `flash/arch/gpt-part-info.py` 读本机 GPT；`y900/init` 按 `PARTNAME=userdata` 动态发现；32GiB 初始 rootfs 后 `resize2fs` 扩满 | 128GB SKU 实际值（通常远大于 32GiB） | 256GB SKU 实际值 | 512GB 参考机约 441GiB |
| `boot_b` | portable root-id + 96MiB 分区（不绑定参考 rootfs）；脚本检查分区大小并回读 SHA-256 | 同 | 同 | 同 |
| ZRAM | `y900-zram-setup`：`MemTotal` 50%，上限 8GiB，下限 1GiB | 约 3.6–4.0GiB（取决于实际 MemTotal） | 约 5.5–6.0GiB | 约 7.5–8.0GiB（上限） |
| `vm.min_free_kbytes` | `MemTotal/250`（0.4%），32–64MiB | 32MiB 下限 | 约 45–50MiB | 64MiB 上限 |
| DroidLoom memory-pressure | 按 `MemTotal`：11% / 4% / 8%，下限 768/256/512MiB，上限 1536/512/1024MiB | 约 768/256/512MiB（实际值按 MemTotal） | 约 1.1–1.3GiB / 0.4–0.5GiB / 0.9–1.0GiB | 1536/512/1024MiB |

32GiB 是初始 rootfs 镜像大小（所有 ≥128GB 存储 SKU 均足够，首启扩满）；实际 `df -hT /` 必须匹配本机 userdata 容量。`boot_b` 仍要求 96MiB 分区（脚本拒绝其它 size，不会误写）。以上数值可用 `y900-zram-setup` 输出和 `droidloom-memory-pressure` 启动日志核对；8+128 尚未在实机跑过，但代码路径与 8+128/12+256/16+512 完全相同。

## 1. 前期准备

### 1.1 设备与主机

- Y900 13（TB522FU）一台，电量 > 60%，USB-C 数据线；能进 9008（EDL）与 fastboot。
- 主机不限系统：Windows、macOS、Linux 都能完成整条刷入流程；打包镜像的 bash 脚本需要 Linux 用户态（Windows 用 WSL2、macOS 用 Docker/Lima/UTM，Linux 直接跑）。
- 约 15 GB 空闲磁盘：EDL 分区备份约 4.2 GiB、rootfs/镜像约 3 GiB、可选原厂全量包 13 GB。

| 要做什么 | Windows | macOS | Linux |
|---|---|---|---|
| `adb` / `fastboot` | Android SDK Platform Tools（必要时装 Google USB Driver） | `brew install android-platform-tools` | 装 `android-tools` |
| 9008 EDL 读写 | 刷机匣 / LTBox 等按 UBL 原帖操作；或 WSL2 里跑 `qdl-rs`（usbipd-win 把 9008 设备转进 WSL） | Linux 虚拟机里跑 `qdl-rs` 并直通 USB；原生 macOS 用 `adb`/`fastboot` | `qdl-rs`（参考机在 `/tmp/qdlrs/target/release/qdl-rs`） |
| 打包 rootfs / `boot_b` 镜像 | WSL2/Docker Linux 运行 [`flash/arch/`](../flash/arch/) 脚本 | Docker/Lima/UTM 的 Linux 运行同样脚本 | 本机直接运行脚本 |
| 串口控制台 | 设备管理器看 COM 口，PuTTY/Tera Term，115200 8N1 | `/dev/cu.usbmodem*`，`screen /dev/cu.usbmodem* 115200` | `/dev/ttyACM0`，`tio`/`screen`/`minicom`，115200 8N1 |
| Magisk 修补 `init_boot` | 平板端执行 `boot_patch.sh`，主机 `adb pull/push` | 同左 | 同左 |

- 打包脚本依赖：`debugfs` 等 e2fsprogs、`fakeroot`、`mkbootimg`、`unpack_bootimg`、`avbtool`、`openssl`、`python3`、`blkid`（算 `root-id`）。参考机（Arch）：
  ```bash
  sudo pacman -S --needed android-tools e2fsprogs fakeroot openssl python3 7zip util-linux
  ```
- 内核只在**工作站交叉编译**或 **`linux` 仓库 GitHub-hosted `loom10-build.yml`**（手动 `workflow_dispatch`，`ubuntu-latest`）构建，**绝不在 Y900 平板上编译**。发版时给 `loom10-build.yml` 传 `release_tag` 和 `changelog`，Action 自动产出 `Image`/`modules.tar.gz`/DTB/companion/portable `boot_b`/`userspace` tar（`0:0`、无目录条目）和 `SHA256SUMS` 并发布 release。若 GitHub-hosted 无法编译（Actions 不可用或内核构建失败），则在工作站编译，校验通过后用 `flash/arch/board/publish-host-kernel-release.sh` 直接发布同一资产契约的完整 GitHub release，板端仍只走 `self-update.sh`。

### 1.2 需要准备的文件

| 文件 | 来源 | 参考机路径（换成自己的目录即可） | 是否已推到 repo |
|---|---|---|---|
| `y900-arch-base-*.tar.gz`（推荐）或 `ArchLinuxARM-aarch64-latest.tar.gz` + `.sig` | 推荐用 [`.github/workflows/rootfs-base.yml`](../.github/workflows/rootfs-base.yml)（GitHub-hosted `ubuntu-24.04-arm`）基于官方 GPG 验签底包生成的预置联网底包（预装 `networkmanager`、`wpa_supplicant`、`iwd`、`wireless-regdb` 并启用 `NetworkManager.service`；自 `rootfs-base-20270102-pacman` 起已预置签名 `[dux-aarch64]`/`[y900-device]` 源、公钥与首启 keyring 服务，不含厂商固件与共享 `pacman-key`）；离线场景仍可用 [Arch Linux ARM 官方](https://archlinuxarm.org/os/ArchLinuxARM-aarch64-latest.tar.gz) + `archlinuxarm.gpg` 验签并按迁移指南补配置 | `~/Y900/private/build/y900-arch-base.tar.gz`（或 `ArchLinuxARM-aarch64-latest.tar.gz`） | workflow 已入库（`workflow_dispatch` 手动触发，未随仓库存大文件）；若换用其它发行版 rootfs，需自用本仓库源码编译用户态包，见 [§3 更换其它发行版 / 自选 Rootfs](#3-更换其它发行版--自选-rootfs) |
| UBL 解锁包（`TB522_xbl_s_devprg_ns.melf`、`B_GPT_main4.bin`、`Unlock_8E_UEFI.img` 等） | 酷安 [74842401](https://www.coolapk.com/feed/74842401)（作者 `@啊对对对6`）；哈希见 `~/Y900/private/ubl-restore/README.md` | `~/Y900/TB522_UBL_酷安@啊对对对6/` | 否（第三方文件，按哈希核对） |
| 原厂固件包 | ZUI 全量包 `TB522_ZUXOS_2.0.15.026_Tool.7z`（仅作恢复/参考，别拿它的 GPT 当 2.5.10.076）；设备实际运行 2.5.10.076 | `~/Y900/TB522_ZUXOS_2.0.15.026_Tool.7z` | 否（13 GB，超过 GitHub 限制） |
| 内核 Image / 模块 / 脚本 / boot_b | [linux](https://github.com/KIDult2226/linux) 默认分支 `main`（head 随提交更新）；最新合适 release 从 [Releases](https://github.com/KIDult2226/linux/releases) 按资产自动选择（选最新含 `Image`、`modules.tar.gz`、`sm8750-lenovo-y900-acm.dtb`、`boot_b-*.img`、`y900-*userspace-*.tar.gz` 与 `SHA256SUMS` 的非草稿 release；具体 tag/资产名会变） | 板端联网用 `flash/arch/board/self-update.sh` 直接拉取并选择（见 2.10），或维护者本机 `y900/build-kernel.sh` 编译后用 `flash/arch/board/publish-host-kernel-release.sh` 发布 | 板端安装/更新不需要编译；发版优先 GitHub-hosted `loom10-build.yml`，GitHub 无法编译时主机编译通过后直接发布完整 release |
| 桌面栈与通用包 | 已发布在通用签名源 `[dux-aarch64]`（x86_64 为 `[dux-x86_64]`），来源固定于 `dux-kidult226-pacman` 的 `snapshot-sources.json` | 新 rootfs 首启后直接 `pacman -S`；旧系统按 [pacman/MIGRATION.md](pacman/MIGRATION.md) 迁移后安装 | 生产仓新构建后更新 `snapshot-sources.json` 并手动触发 `publish-snapshot.yml`；Y900 不编译 |
| 刷机套件 | 本仓库 [`flash/arch/`](../flash/arch/)（overlay/manifest、`make-rootfs.sh`、`gpt-part-info.py`、`board/self-update.sh`）；portable `boot_b` 从 `KIDult2226/linux` 最新合适 release 取（脚本自动选择） | 克隆本仓库；或下载 release | 是；旧 `arch-kit-*` release 已清理废弃，不再使用 |
| 配置模板 | 本仓库 [`configs/y900/`](../configs/y900/README.md)：niri/DMS/EasyEffects/ambient/system | 同上 | 是 |
| 固件（108 文件）、SSC runtime 与 factory calibration | 86 个非公开源固件在 `firmware/device-inputs/tb522fu-firmware-overlay.tar.gz`；20 个 CDSP、ACF 与 bc25 topology 由仓库公开输入补齐；SSC runtime/config、31 项 sensor factory calibration 和脱敏三摄 EEPROM/OTP 快照在 `firmware/device-inputs/` | 两个 overlay builder 做 manifest/hash/member-path 校验；仅清除已识别的 OV13B10 serial field，运行期 gyro learning state/logs、MAC、密钥、人脸模板和用户数据不分发 |
| Magisk v30.7 APK | [topjohnwu/Magisk](https://github.com/topjohnwu/Magisk/releases/tag/v30.7) | `~/Y900/private/magisk/Magisk-v30.7.apk` | 否（第三方） |
| `dux-lenovo-extras` | <https://github.com/KIDult2226/dux-lenovo-extras> `main` `7a976af9` | git clone | 是 |
| 其它应用包 | `dux-gallery` 已进入 `[dux-aarch64]`/`[dux-x86_64]`；Y900 硬件/服务包进入 `[y900-device]`（也可继续从公开 `y900-device-support-*` release 直装或回退，2.9.0）；`mark-shot` / `PiliPlus` / `mpv-dux-y900` / `media-kit` 按各自 release；SPlayer、WPS 等按各自来源 | 新系统用 pacman 源；旧系统先迁移或按第 2.9 节 | Y900 硬件/服务、Gaze/HWKM 与 Dux greeter 已进入 `y900-pacman` 签名快照并保留公开设备支持 release；SPlayer/WPS 等为应用侧来源 |

> 刷机脚本以本仓库 `main` 为准；内核/`boot_b`/DTB/modules/userspace 统一从 `KIDult2226/linux` 最新合适 Release（脚本按资产自动发现，或用 `RELEASE_TAG` 固定）下载。旧 `arch-kit-*` release 已清理废弃，不再使用。

### 1.3 参考机与板端路径约定

`~/Y900/...` 是参考机（Linux 主机）的路径，用来对应本文命令和日志；你在 Windows/macOS 上可以换成任意工作目录，脚本参数都是显式路径，不依赖这些固定位置。

| 路径 | 内容 |
|---|---|
| `~/Y900/private/build/tb522fu-loom7/` | 参考机验收证据、私有脚本与旧候选（`R`） |
| `~/Y900/private/firmware/` | 原厂固件与提取目录 |
| `~/Y900/evidence/stock-20261213-110929/` | 原厂 EDL 备份（LUN4 分区、LUN0 GPT、日志） |
| `/var/lib/tb522fu/` | 板端内核镜像、回退镜像、NPU/IRIS/AON bundle、内核选择脚本 |
| `/usr/local/libexec/y900-*`、`/usr/local/lib/y900-*` | 板端辅助命令与服务（`y900-npu`、`y900-stockdax-switch`、`y900-ambient` 等） |
| `~/.config/niri/`、`~/.config/dms/` | 桌面与 Shell 配置（模板见 `configs/y900/`） |
| `~/.local/share/easyeffects/`、`~/.config/easyeffects/` | STAX AutoEq 预设与 EasyEffects 配置 |
| `/etc/tb522fu/board` | 内容 `lenovo-tb522fu`，多个 Y900 服务和 helper 的板型门禁 |

## 2. 刷入

### 2.1 进 9008、备份原厂分区

**目的**：动任何分区前先拿走本机 GPT、`boot_a/boot_b`、`init_boot`、`vbmeta`、`pvmfw`；确认 `boot_b` 与 `userdata` 的 UFS 扇区偏移。

进入 9008：关机（长按电源 15 秒），按住音量加（部分机器音量加+减）再插 USB，主机出现 `05c6:9008`。`fastboot oem edl` / `reboot edl` 不支持。Windows 可用刷机匣/LTBox；下面为 Linux/WSL 的 `qdl-rs`。

`LUN4` 放 boot 系列分区，`LUN0` 是主 LUN（`userdata` 在其中）。使用 `qdl-rs`（从上游 [`qualcomm/qdlrs`](https://github.com/qualcomm/qdlrs) 构建或按 [FULL-ROOTFS.md 4.1](FULL-ROOTFS.md#41-qdl-rs-补丁与构建) 编译 patched 版本；以下 `Q=` 替换为你实际的可执行文件路径）和 loader `TB522_xbl_s_devprg_ns.melf`，4096 字节扇区：

```bash
Q=/tmp/qdlrs/target/release/qdl-rs
L=~/Y900/TB522_UBL_酷安@啊对对对6/TB522_xbl_s_devprg_ns.melf
D=~/Y900/evidence/stock-20261213-110929/edl-backup

# LUN4 GPT 与分区（boot_a/boot_b/init_boot/vbmeta/pvmfw/...）
$Q --backend usb -l "$L" -s ufs --phys-part-idx 4 --sector-size 4096 dump-gpt -o "$D/gpt-lun4"
$Q --backend usb -l "$L" -s ufs --phys-part-idx 4 --sector-size 4096 dump -o "$D/lun4"
# LUN0 GPT（确认 userdata 起始扇区）
$Q --backend usb -l "$L" -s ufs --phys-part-idx 0 --sector-size 4096 dump-gpt -o "$D/gpt-lun0"

sha256sum "$D"/lun4/boot_a "$D"/lun4/boot_b "$D"/lun4/init_boot_b "$D"/lun4/vbmeta_b "$D"/lun4/pvmfw_b \
  > "$D/lun4-SHA256SUMS.txt"
```

参考机原厂值：`boot_a` SHA-256 `0506bd9df9d4abd166b878aeac90d9dc65aacb496343afcc31f5a6000027878a`，`boot_b` `aeb04f967db8d5d35af82b21502824efff39f6016f16e0778cc58484cae3d45a`，各 100663296 字节；`boot_b` 在 LUN4 LBA 331552（24576 个 4K 扇区），`init_boot_b` 在 LBA 426244（8 MiB），`userdata` 在 LUN0 LBA 6448808（sysfs 512 字节扇区号 51590464）。

### 2.2 解锁 bootloader（UBL 路线）

**目的**：让 bootloader 接受非原厂签名的 `boot_b`。解锁标志在设备安全分区里；用临时 UEFI 解锁后写回原厂 GPT 与 `boot_a/boot_b`，保持解锁又让 Android 能正常启动。

官方 `sn_*.img` + `fastboot oem unlock` 路线在 2.5.10.076 未走通，使用酷安 UBL 方案（只操作当前 B 槽）：

1. Android 开发者选项打开「OEM 解锁」，记录当前槽位为 `b`。
2. 进 9008，按 2.1 备份原厂 LUN4 与 LUN0 GPT。
3. 把 `B_GPT_main4.bin` 写到 LUN4 的 `gpt_main4`（LBA 0 起 6 个 4K 扇区）；B 版临时删掉 `vbmeta_b`、`pvmfw_b` 条目。
4. 把 `Unlock_8E_UEFI.img` 写到 `boot_a` 和 `boot_b`。
5. 重启进临时 UEFI / fastboot，执行 `fastboot flashing unlock`（按屏幕提示确认）。
6. 回 9008，用 2.1 的本机原始备份写回 LUN4 主/备 GPT、`boot_a`、`boot_b`，逐项回读比对 SHA-256。解锁标志保持，Android 正常启动。
7. 重启后核对：`fastboot getvar unlocked` 为 `yes`，Android 中 `ro.boot.flash.locked=0`、`verifiedbootstate=orange`。

UBL 包内文件哈希（参考机）：`TB522_xbl_s_devprg_ns.melf` `ba48ef98…`，`Unlock_8E_UEFI.img` `87f077c1…`，`B_GPT_main4.bin` `c00a16d8…`，官方 `sn_*.img` `414c8a20…`。UBL 没有公开回锁路径，不要试 `fastboot flashing lock`。

### 2.3 可选：Magisk root 与从 Android 提取固件

**目的**：临时拿到 root，从运行中的原厂 Android 读出本机设备树、固件和传感器配置。只装 Linux 可跳过，改用原厂全量包提取。

1. 用 Magisk APK 内 `boot_patch.sh`（arm64 的 `libmagiskboot.so`/`libmagiskinit.so` 重命名为 `magiskboot`/`magiskinit`）修补当前槽 `init_boot_b.img`：
   ```bash
   KEEPVERITY=false KEEPFORCEENCRYPT=false PATCHVBMETAFLAG=false RECOVERYMODE=false sh boot_patch.sh init_boot_b.img
   ```
2. bootloader 的 fastboot 不认 `flash init_boot`（`unknown command`），走 9008 写 LUN4 `init_boot_b`（LBA 426244，2048×4K）：
   ```bash
   $Q --backend usb -l "$L" -s ufs --phys-part-idx 4 --sector-size 4096 --read-back-verify \
     write-raw --start-sector 426244 --sectors 2048 new-boot-b.img
   ```
3. 重启后 `su -c id` 为 uid 0。抓取 `/vendor/firmware`、`/vendor/firmware_mnt/image`、`/vendor/bt_firmware/image` 与 `/proc/device-tree`，参考机产物：`~/Y900/private/firmware/y900-fw.tar`（165 MB）、`fdt.dtb`、`gpt-main.bin`。

### 2.4 制作 Arch rootfs（不编译，按自己设备生成）

**目的**：做出新内核能校验、能挂载的根文件系统。overlay 补首启配置（fstab、串口登录、模块自动加载含 `tb522fu_sd`、面板 `keep_panel_on=1`、UCM/音频拓扑）；固件 overlay 决定 GPU/音频/Wi-Fi/BT/触控能否加载；`/etc/y900-arch-root` 的 `board=lenovo-tb522fu` / `root=arch` 标记让 `y900/init` 拒绝把别的分区当根挂载。

```bash
# 0) 克隆本仓库，并免登录下载最新的预置签名源基础底包（当前为 rootfs-base-20270102-pacman）
git clone https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline.git y900-porting
cd y900-porting
mkdir -p /tmp/y900-base
REPO=KIDult2226/Y900-13-TB522FU-Linux-Mainline
BASE_TAG=$(curl -fsSL "https://api.github.com/repos/$REPO/releases?per_page=100" | python3 -c '
import json, sys
rels = [r for r in json.load(sys.stdin)
        if not r.get("draft") and not r.get("prerelease") and r.get("tag_name", "").startswith("rootfs-base-")]
assert rels, "no stable rootfs-base-* release found"
print(sorted(rels, key=lambda r: r["published_at"])[-1]["tag_name"])
')
BASE_URL="https://github.com/$REPO/releases/download/$BASE_TAG"
curl -fL "$BASE_URL/SHA256SUMS" -o /tmp/y900-base/SHA256SUMS
BASE_TAR=$(awk '/\.tar\.gz$/ {print $2; exit}' /tmp/y900-base/SHA256SUMS)
curl -fL "$BASE_URL/$BASE_TAR" -o "/tmp/y900-base/$BASE_TAR"
(cd /tmp/y900-base && sha256sum --ignore-missing -c SHA256SUMS)

# 1) 固件 overlay（108 个目标；均由仓库的机型级 input /公开固件构成）
./flash/arch/make-firmware-overlay.sh bundled /tmp/y900-fw-overlay

# 2) SSC runtime/config + verified factory sensor/camera calibration overlay;
#    learned runtime state and vendor logs are excluded
./flash/arch/make-device-runtime-overlay.sh /tmp/y900-runtime-overlay

# 3) Arch rootfs 镜像（默认 32GiB 便于先写入，首启后 resize2fs 扩满 userdata）
# 自 rootfs-base-20270102-pacman 起已预装 NetworkManager/wpa_supplicant/iwd/wireless-regdb/sudo、
# 签名 [dux-aarch64]/[y900-device] 源与首启 keyring 信任服务。
# 离线场景也可继续传入官方 ArchLinuxARM-aarch64-latest.tar.gz（首启需联网后按 MIGRATION.md 配置新源）。
DEVICE_OVERLAY_DIR=/tmp/y900-runtime-overlay ./flash/arch/make-rootfs.sh \
  "/tmp/y900-base/$BASE_TAR" \
  ./flash/arch/overlay /tmp/y900-fw-overlay /tmp/arch.img 32G
```

> **想换用 Debian / Ubuntu / Fedora 等其它发行版 rootfs？** 本项目预编译包仅提供 Arch Linux 格式（`.pkg.tar.zst`）；拉取其它 rootfs 需要自己用本仓库及子仓库源码解决依赖与编译打包，详见 [§3 更换其它发行版 / 自选 Rootfs](#3-更换其它发行版--自选-rootfs)（只提供更换发行版所需的底层对齐指南）。

`make-rootfs.sh` 在 fakeroot 内完成解压、叠加与 `mke2fs -L arch`，校验 `LABEL=arch`、`/etc/y900-arch-root`、`sudo` 与 `%wheel` sudoers drop-in；底包预装 `sudo`，`/etc/sudoers.d/10-y900-wheel` 以标准密码校验方式授权 wheel（不启用 NOPASSWD）。root 临时口令 `arch`。写入标记为：

```text
board=lenovo-tb522fu
root=arch
```

（如果你的 GPT 已知 `userdata` 起点，可额外 `USERDATA_START=… USERDATA_START_4K=…` 让脚本写进诊断行；initramfs 只核对前两行。）`rootfs.tar.gz` 是临时文件，不会留在当前目录。**Release 的 portable `boot_b` 不再要求预先计算 root-id**；只有维护者显式做严格绑定构建时才使用 `Y900_ROOT_ID_FILE`（见 [maintainer/BUILD-AND-RELEASE.md](maintainer/BUILD-AND-RELEASE.md)）。参考机原始工件在 `~/Y900/private/build/arch-rootfs.tar.gz`、`arch.img`；rootfs 不带运行期个人 state，但会带经路径与 hash 审核的功能性 factory sensor calibration。

### 2.5 获取 `boot_b`（优先直接下载 Release）

**目的**：把内核 `Image` 装进 bootloader 认识的 96 MiB `boot_b` 分区格式。Release 镜像已经内置 initramfs 和匹配的 `modules.tar.gz`，**不需要编译内核，也不需要自己打包**。

**推荐（Release 直装/升级）**：从 [`KIDult2226/linux` Releases](https://github.com/KIDult2226/linux/releases) 选择最新且同时含下列资产的 Release（`cd y900-porting && bash flash/arch/board/self-update.sh --plan` 免登录即可自动发现并打印实际 tag 与资产名）：

- `boot_b-*.img`（96 MiB，可直接写入 `boot_b`；具体文件名含 release tag）
- `Image`、`modules.tar.gz`、`sm8750-lenovo-y900-acm.dtb`、`y900-*userspace-*.tar.gz`
- `SHA256SUMS`

在主机上免登录下载并校验 `/tmp/boot_b.img`：

```bash
PLAN=$(bash flash/arch/board/self-update.sh --plan)
echo "$PLAN"
KTAG=$(awk '/^release:/ {print $3}' <<<"$PLAN")
BOOT_ASSET=$(awk '/^boot_b asset:/ {print $3}' <<<"$PLAN")
KURL="https://github.com/KIDult2226/linux/releases/download/$KTAG"
curl -fL "$KURL/SHA256SUMS" -o /tmp/kernel.SHA256SUMS
curl -fL "$KURL/$BOOT_ASSET" -o /tmp/boot_b.img
(cd /tmp && grep -E "  (\\./)?${BOOT_ASSET//./\\.}$" kernel.SHA256SUMS | sed "s#${BOOT_ASSET}#boot_b.img#" | sha256sum -c -)
```

验证后即可在 2.6 写入；`boot_b` 的 initramfs 使用 `portable` root-id，**8+128、12+256、16+512 等 SKU 与任意自建 rootfs 都可首启**（仍校验 `PARTNAME=userdata`、ext4 标签 `arch`、`/etc/y900-arch-root`、文件系统健康）。其它发行/自定义内核可用：

```bash
# 仅维护者/自定义严格绑定需要：
# Y900_PORTABLE_ROOT_ID=0 Y900_ROOT_ID_FILE=/tmp/y900-root-id bash y900/build-kernel.sh
# 或从原厂 boot_b 备份 + 任意 Image 重打包：
./flash/arch/make-bootimg.sh \
  <原厂 boot_b 备份> /path/to/Image /tmp/boot_b.img
```

`make-bootimg.sh` 从原厂 `boot_b` 取 AVB 元数据（参考哈希 `c82349c7…`）和空 ramdisk，保留布局，不是厂商签名；详见 [maintainer/BUILD-AND-RELEASE.md](maintainer/BUILD-AND-RELEASE.md)。旧 `arch-kit-*` 非通用 root-id `boot_b` 已清理废弃，不再使用。

### 2.6 9008 写入并重启（LBA 从本机 GPT 解析）

**目的**：把 `boot_b` 与 Arch 根镜像写进 UFS 正确位置。**不同容量 SKU 的 GPT 起点/大小可能不同**：不要复制示例数字；在 2.1 已 dump 本机 LUN0/LUN4 GPT，用 `gpt-part-info.py` 读取自己的 LBA：

```bash
cd y900-porting   # 2.4 已克隆的仓库目录
python3 flash/arch/gpt-part-info.py ~/Y900/evidence/stock-20261213-110929/edl-backup/gpt-lun4/gpt.primary.bin boot_b
python3 flash/arch/gpt-part-info.py ~/Y900/evidence/stock-20261213-110929/edl-backup/gpt-lun0/gpt.primary.bin userdata
# 设置上面命令输出的变量（下面以 16+512 参考值举例，8+128/12+256 必须用自己输出）
BOOT_START=331552; BOOT_SECTORS=24576
USERDATA_START=6448808
# 镜像只有 32GiB = 8388608 个 4K 扇区；确认自己的 userdata 足够大
```

```bash
Q=/tmp/qdlrs/target/release/qdl-rs
L=~/Y900/TB522_UBL_酷安@啊对对对6/TB522_xbl_s_devprg_ns.melf

# 只写 boot_b（LUN4，96MiB = 24576 个 4K 扇区）
$Q --backend usb -l "$L" -s ufs --phys-part-idx 4 --sector-size 4096 --read-back-verify \
  write-raw --start-sector "$BOOT_START" --sectors "$BOOT_SECTORS" /tmp/boot_b.img

# 写 32GiB rootfs 到自己的 userdata（LUN0，8388608 个 4K 扇区；首启后扩满）
$Q --backend usb -l "$L" -s ufs --phys-part-idx 0 --sector-size 4096 --read-back-verify \
  write-raw --start-sector "$USERDATA_START" --sectors 8388608 /tmp/arch.img

$Q --backend usb -l "$L" -s ufs reset system
```

写完用 `dump-part boot_b` 回读 SHA-256 核对。`userdata` 被覆盖后 **Android 应用数据全部丢失**；原厂系统分区仍在，之后由 DroidLoom 使用。

### 2.7 首启、串口登录、扩满 userdata

**目的**：确认设备动态找到 `userdata` 并挂载 Arch，拿到 root shell 后把 32 GiB 根扩到整个分区。**不写死 `/dev/sda16`/起始扇区**；用 `PARTNAME=userdata` 查实际设备（8+128、12+256、16+512 等起点/大小可能不同）。

首次启动约 30 秒内出现 USB gadget `1d6b:0104`，115200 8N1。登录后先改密码：

```text
y900-arch login: root
Password: arch
[root@y900-arch ~]# passwd
```

```bash
# 动态找 userdata 设备（例如 /dev/sda16 或其它分区号）
USERDATA=$(for u in /sys/class/block/*/uevent; do
  grep -qx 'PARTNAME=userdata' "$u" && basename "$(dirname "$u")"; done | head -1)
echo "/dev/$USERDATA"
cat "/sys/class/block/$USERDATA/uevent" | grep -E 'PARTNAME=userdata|PARTN=|PARTUUID='
cat "/sys/class/block/$USERDATA/start"    # 实际 512B 起始扇区（不要照抄参考值）
blkid "/dev/$USERDATA"                    # LABEL="arch" TYPE="ext4"
cat /etc/y900-arch-root                   # 至少含 board=lenovo-tb522fu / root=arch
resize2fs "/dev/$USERDATA"
df -hT /                                  # 应显示本机 userdata 大小：512GB 参考机 ~441G；256GB 机型按实际值
```

串口在最终系统里仍由 `serial-getty@ttyGS0.service` 提供，tty1 默认由 `getty@tty1.service` 提供；启用 greetd/Dux greeter 后按 2.8.1 停用 `getty@tty1.service`。

### 2.8 联网、基础系统与桌面栈

**目的**：让平板连上网，建普通用户，装桌面栈（线 B 的包）+ 插件 + 配置模板，能进入 niri + Dux 桌面。

首启 USB gadget 只提供 ACM 串口（`1d6b:0104`，`/dev/ttyACM0`），**不提供 `usb0` 网卡**。

- **如果使用新的 `.github/workflows/rootfs-base.yml` 产出的 `y900-arch-base-*.tar.gz`（`rootfs-base-20270102-pacman` 起）**：`NetworkManager`、`wpa_supplicant`、`iwd`、`wireless-regdb` 已预装且 `NetworkManager.service` 已启用；底包已预置 `[dux-aarch64]` + `[y900-device]` 签名源与 `/etc/pacman.d/keys/` 公钥。底包不含共享 `pacman-key` 私钥；首启时 `y900-pacman-repos-firstboot.service` 会自动初始化本机 keyring、导入并本地签名两把公钥，然后才进入网络阶段。联网并核对源后直接刷新：

```bash
nmcli device wifi list
nmcli device wifi connect "<SSID>" password "<密码>"
# 若使用的是 rootfs-base-20270102-pacman 且 pacman 报 Landlock/sandbox 错误，先在 /etc/pacman.conf 的 [options] 下加一行 DisableSandbox：
grep -qx 'DisableSandbox' /etc/pacman.conf || sudo sed -i '/^\[options\]$/a DisableSandbox' /etc/pacman.conf
pacman-conf --repo-list          # 应含 dux-aarch64、y900-device、官方源
pacman-key --list-keys 9EF89E1A74CF61579F5C2D1A8A1D43BE97D62A27 FA4AD3B58D3840EC887B830A17631ED838728863
sudo pacman -Sy
# 确认事务后再执行 sudo pacman -Syu
```

- **如果使用旧的 `y900-arch-base-*.tar.gz` 或原始 `ArchLinuxARM-aarch64-latest.tar.gz`**：先按 [pacman/MIGRATION.md](pacman/MIGRATION.md) 完成 `pacman-key` 初始化、公钥核对/信任与 `plan`/`apply`（或改用新 rootfs），再更新软件。使用原始底包时 Wi-Fi 固件已装，但用户态 supplicant 需要自行离线放进 rootfs 或装包后才能连网；旧底包可先按原流程初始化 keyring 后安装联网组件，再迁移源。

建日常用户（与 greetd/服务门禁兼容，示例用户名 `y900`，自己换成需要的名字）：

```bash
useradd -m -u 1001 -G wheel,video,render,input,audio -s /bin/bash y900
# Gaze 密码会话当前按 UID 1001 绑定本地单用户；如 1001 已占用，跳过 Gaze 或改源码重建
passwd y900
# make-rootfs.sh 已预装 sudo 与 /etc/sudoers.d/10-y900-wheel（wheel 组需输密码提权）；串口仍可用 root 恢复
```

新 rootfs 已由构建/首启流程写入下面的签名源管理块（位于 `[core]` 之前，设备包优先于官方同名包）；旧系统用 `dux-repo-migrate.py` 生成同样的块：
```ini
# BEGIN dux-repo-migrate
[dux-aarch64]
SigLevel = PackageRequired DatabaseRequired TrustedOnly
Include = /etc/pacman.d/dux-aarch64.mirrors

[y900-device]
SigLevel = PackageRequired DatabaseRequired TrustedOnly
Include = /etc/pacman.d/y900-device.mirrors
# END dux-repo-migrate
```
镜像文件由构建/迁移工具写入 `/etc/pacman.d/dux-aarch64.mirrors` 与 `/etc/pacman.d/y900-device.mirrors`，内容见 [pacman/SIGNING.md](pacman/SIGNING.md)。旧 `[y900]`（`Optional TrustAll`）已被这两个强制签名源替代；详情与公钥指纹见 [pacman/MIGRATION.md](pacman/MIGRATION.md)。`[y900-local]` 是私有 `y900-local-pkgs` 由 GitHub-hosted `build-local.yml` 构建预编译 GitHub release，再由 `sync_release_repo.py` 下载同步到 `/srv/y900-local-repo` 的本地源（由 `y900-local-sync.path` 事件刷新；**Y900 绝不编译**）。**公开机器不需要配置 `[y900-local]`**：Y900 硬件/服务包已进入公开 `[y900-device]` 源并保留 `y900-device-support-*` release 直装作为回退；只有你的机器已有 `/srv/y900-local-repo`（开发机/参考机）时才把下面这段作为可选缓存源：

```ini
# 可选：仅已有 /srv/y900-local-repo 时加入
[y900-local]
SigLevel = Optional TrustAll
Server = file:///srv/y900-local-repo
```
**Y900 平板绝不编译**：本节全部使用二进制 `pacman` 包或预编译 `.pkg.tar.*`，**不在 Y900 上跑 `makepkg`、`yay` 构建 AUR 源码包或编译内核**。需要的 AUR/本地源码包在本机工作站（或 GitHub-hosted Action）编成 `.pkg.tar.zst` 后发布到公开 `y900-device-support-*` release / 其它公开 release，再在平板 `sudo pacman -U` 安装（2.9.0 已给出直装命令）。

安装桌面栈与官方仓库依赖（只装二进制包）：

```bash
sudo pacman -Sy
sudo pacman -S --needed niri-dux-touch dux-shell-touch dux-files-touch \
  dux-qt-runtime-git quickshell-git dux-plugin-zones dux-plugin-virtualkeyboard dux-gallery
systemctl --user enable --now niri-rotate.service

if [ -d /srv/y900-local-repo ] && grep -q '^\[y900-local\]' /etc/pacman.conf; then
  # 可选缓存源（开发机/参考机）；公开机器已用 2.9.0 release 直装 Y900 包，可跳过此段
  sudo pacman -S --needed kitty niri-screenshare wemeet-bin gnome-clocks \
    dux-gallery dux-plugin-transfer-shelf dux-handwriting dux-imefocus \
    cmb-firmbank denial-wine denial-fex-wine wps-office-cn todesk-bin
fi

# 中文输入、音频/主题/系统服务、greetd、git 等（ALARM 官方仓库预编译 aarch64 包）
sudo pacman -S --needed git greetd fcitx5 fcitx5-chinese-addons fcitx5-rime librime fcitx5-gtk fcitx5-qt \
  easyeffects python-dbus python-gobject
# 在平板端克隆本仓库（供下方配置模板、系统单元与 self-update.sh 使用）
[ -d ~/y900-porting ] || git clone https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline.git ~/y900-porting
```

其余不在上述源中的包，在工作站或 GitHub-hosted Action 构建好 `.pkg.tar.zst` 后传到平板执行 `sudo pacman -U ./<pkg>-*.pkg.tar.zst`；平板只负责运行测试和抓日志。

> 从旧手工部署升级若 `pacman` 报 `exists in filesystem`（旧文件原先不归属任何包），不要用 `--overwrite '*'`。从 release 下载 `safe_pacman_install.py` 后执行 `sudo python3 safe_pacman_install.py y900-local/y900-porting-services`（或对应包/本地 `.pkg.tar.zst`）：它先正常调用 pacman，仅对经 `pacman -Qqo` 验证为无归属且非目录的精确冲突路径追加 `--overwrite <path>`；被其他包拥有则中止。一次性迁移后这些路径归属新包，后续 `pacman -S`/GUI 更新不再冲突。

> 首次还原遇到的现场问题（关机、串口、UPower/s2idle、旁路、音频、相机/FD/NPU、fcitx/Rime、图标主题、locale、网络/自更新等）及其仓库覆盖状态见 [TROUBLESHOOTING.md](TROUBLESHOOTING.md)；其中新增或修改的模板在 `configs/y900/system/`、`configs/y900/niri/` 与 `configs/y900/dms/`，按对应 README 安装。
>
> 桌面栈与通用包的版本由 `desktop-env-forks` / `dux-gallery` 生产 Release 固定到 `dux-kidult226-pacman/snapshot-sources.json`，再通过 `publish-snapshot.yml` 签名聚合为 `[dux-aarch64]` / `[dux-x86_64]` 的 `latest`；`[y900-device]` 由 `y900-pacman` 的同类快照发布。生产仓新构建不会自动进入 pacman 仓库：必须更新 `snapshot-sources.json` 的固定 tag 并手动触发快照 workflow。需要改 pin 时在对应生产仓手动触发 `workflow_dispatch`（`desktop-env-forks/build-all.yml`、`dux-gallery/release.yml` 等），具体流程见 [pacman/SIGNING.md](pacman/SIGNING.md)。

**插件**（在 `~/.config/dms/plugins/`）：

```bash
# 1) 联想附加功能（键盘 RGB/灯环/手电筒/AON 注视）+ 电源策略
git clone https://github.com/KIDult2226/dux-lenovo-extras /tmp/dux-lenovo-extras
cd /tmp/dux-lenovo-extras && sudo ./install.sh --system && ./install.sh && cd -
# 1b) 电源策略 helper（config.kdl 的 sidekey/cover 绑定与 porting-services 都依赖）
POWER=/tmp/dux-lenovo-extras/power
install -Dm755 "$POWER/tb522fu-power" ~/.local/libexec/tb522fu-power
install -Dm755 "$POWER/tb522fu-media-key" ~/.local/libexec/tb522fu-media-key
sudo install -Dm755 "$POWER/tb522fu_display.py" /usr/local/libexec/tb522fu_display.py
ln -sf /usr/local/libexec/tb522fu_display.py ~/.local/libexec/tb522fu_display.py
sudo install -Dm755 "$POWER/tb522fu-greeter-light" /usr/local/libexec/tb522fu-greeter-light
sudo install -Dm644 "$POWER/niri_overrides.kdl" /etc/greetd/niri_overrides.kdl
install -Dm644 "$POWER/tb522fu-lock-idle.service" ~/.config/systemd/user/tb522fu-lock-idle.service
install -Dm644 "$POWER/tb522fu-blank.service" ~/.config/systemd/user/tb522fu-blank.service
systemctl --user daemon-reload
systemctl --user enable tb522fu-lock-idle.service
# 若未使用本仓库的 configs/y900/niri/config.kdl，则把 power/niri-user-binds.kdl 合并到自己的 config.kdl

# 2) 中转站（复合插件目录，直接复制）
git clone https://github.com/KIDult2226/dux-transfer-shelf ~/.config/dms/plugins/transferShelf

# 3) Wi-Fi 二维码扫描插件（需当前 Dux main 的 plugin capability）
git clone https://github.com/KIDult2226/dms-wifi-qr-scanner ~/.config/dms/plugins/wifiQRScanner

# 4) 其它 Dux 插件（如 Network-Indicator、dmsThemeSync、easyEffects、chineseCalendar、
#    powerUsagePlugin、systemMonitorPlus 等）从各自仓库或 Dux 插件商店安装；
#    插件开关模板见 configs/y900/dms/plugin_settings.json。
#
# 4b) powerUsagePlugin 的 Y900 旁路供电 overlay：先安装上游插件，再覆盖本仓库文件。
#     需要 polkit（pkexec）与 inotify-tools（inotifywait）。
mkdir -p ~/.config/dms/plugins/powerUsagePlugin
cp -a ~/y900-porting/configs/y900/dms/plugins/powerUsagePlugin/. \
  ~/.config/dms/plugins/powerUsagePlugin/
sudo systemctl enable --now y900-bypass-bar.socket
# 1.0.0-26：配合新版 Dux 的“电池 → 保护 → 充电上限”，默认 100%。
# 使用前按 docs/hardware/CHARGING.md 完成 PM5 实机验收和版本核对，未通过时保持锁定。
# 依据实际有线输入和电池电流决定能否旁路；供电不足时仍由固件决定充电。
# 旧的 1.0.0-25 发布包只提供手动旁路。
```

**Y900 配置模板**（关键：先备份，再把占位替换成自己的家目录/设备）：

```bash
# 复制前先备份现有 ~/.config/niri 和 ~/.config/dms
cp -a ~/.config/niri ~/.config/niri.bak-$(date +%Y%m%d-%H%M%S) 2>/dev/null || true
cp -a ~/.config/dms ~/.config/dms.bak-$(date +%Y%m%d-%H%M%S) 2>/dev/null || true
cp -a ~/y900-porting/configs/y900/niri/. ~/.config/niri/
cp -a ~/y900-porting/configs/y900/dms/. ~/.config/dms/
sed -i "s#/home/USER#$HOME#g" ~/.config/niri/config.kdl ~/.config/niri/cfg/gestures.kdl
chmod +x ~/.config/niri/scripts/*
niri validate
```

系统级模板（板型文件、AON 服务/规则、蓝牙等待、modprobe 示例）与自动亮度/EasyEffects 模板见
[`configs/y900/README.md`](../configs/y900/README.md)：

```bash
cd ~/y900-porting
# root: 板型文件（self-update.sh 与 install-y900-public-support.sh 的前置门禁）+ 系统服务/udev（AON 模块与服务在 2.10 安装后 enable）
sudo install -Dm644 configs/y900/system/etc/tb522fu/board /etc/tb522fu/board
sudo install -Dm644 configs/y900/system/etc/pacman.d/tb522fu.conf /etc/pacman.d/tb522fu.conf
sudo install -Dm644 configs/y900/system/etc/y900-local-sync.conf /etc/y900-local-sync.conf
sudo install -Dm644 configs/y900/system/etc/systemd/system/y900-local-sync.path /etc/systemd/system/
sudo install -Dm644 configs/y900/system/etc/systemd/system/y900-local-sync.service /etc/systemd/system/
sudo install -Dm644 configs/y900/system/etc/systemd/system/tb522fu-aon-cam.service /etc/systemd/system/
sudo install -Dm644 configs/y900/system/etc/udev/rules.d/70-tb522fu-aon-cam.rules /etc/udev/rules.d/
sudo install -Dm644 configs/y900/system/etc/udev/rules.d/70-tb522fu-dma-heap.rules /etc/udev/rules.d/
sudo install -Dm644 configs/y900/system/etc/udev/rules.d/81-mojito-ssc-accel.rules /etc/udev/rules.d/
sudo install -Dm644 configs/y900/system/etc/udev/rules.d/90-y900-charge.rules /etc/udev/rules.d/
sudo systemctl daemon-reload && sudo udevadm control --reload && sudo udevadm trigger
# 本地同步/本地包服务只在 /srv/y900-local-repo 存在时启用
[ -d /srv/y900-local-repo ] && sudo systemctl enable --now y900-local-sync.path || true
# user: DMS 等待 BlueZ（可选，CP284）、键盘重扫与 ambient/easyeffects 模板
install -Dm755 configs/y900/system/usr/local/libexec/y900-wait-bluez ~/.local/libexec/y900-wait-bluez
install -Dm644 configs/y900/system/etc/systemd/user/dms.service.d/90-y900-bluetooth-wait.conf \
  ~/.config/systemd/user/dms.service.d/90-y900-bluetooth-wait.conf
install -Dm644 configs/y900/system/etc/systemd/user/tb522fu-keyboard-rescan.service \
  ~/.config/systemd/user/tb522fu-keyboard-rescan.service
systemctl --user daemon-reload
# 移植辅助服务包（SD 自动挂载、键盘灯、侧键、y900-sound、手写笔 UPower/udev 通知、
# y900-charge 旁路控制器与 y900-bypass-bar 只读 socket 等；按需启用 units）
# 预编译包已随公开 release `y900-device-support-*` 发布，由 2.9.0 的
# install-y900-public-support.sh 安装（不需要私有 [y900-local]）。
# 只有开发机/参考机已配置 [y900-local] 时可用 pacman -S --needed y900-porting-services 直接更新；
# 配方/源码在公开仓库 packages/y900-porting-services/。
if [ -d /srv/y900-local-repo ] && grep -q '^\[y900-local\]' /etc/pacman.conf; then
  sudo pacman -S --needed y900-porting-services
fi
# 若用公开 release 直装（所有其它 Y900 设备），在 2.9.0 下载目录执行：
#   sudo ./install-y900-public-support.sh --assets-dir . --enable-services
# 首次从手工安装迁移若 pacman 报 exists in filesystem，用 release 内 safe_pacman_install.py。
sudo systemctl enable --now y900-bypass-bar.socket 2>/dev/null || true
# 内存/存储 SKU 通用：ZRAM 大小与 vm.min_free_kbytes 按 /proc/meminfo 自动缩放（8+128/12+256 不再套 16+512 的固定值）
sudo install -Dm755 configs/y900/system/usr/local/libexec/y900-zram-setup /usr/local/libexec/y900-zram-setup
sudo install -Dm644 configs/y900/system/etc/systemd/system/zram-swap.service /etc/systemd/system/zram-swap.service
sudo install -Dm644 configs/y900/system/etc/sysctl.d/90-y900-zram.conf /etc/sysctl.d/90-y900-zram.conf
# 以 Y900 PPD ≥ 0.30-16 自带的配置为准，不覆盖已有设置；旧版不支持新版示例中的启动阈值。
if pacman -Qo /etc/power-profiles-daemon.conf.d/90-y900-power.conf 2>/dev/null | grep -q power-profiles-daemon; then
  powerprofilesctl list   # 三档应显示 CpuDriver: cpufreq / PlatformDriver: y900-adreno
fi
sudo systemctl daemon-reload
sudo systemctl enable --now zram-swap.service
# 已有 droidloom-memory-pressure 时，用 Release userspace tar 或 droidloom 最新 contrib/y900/memory-pressure 更新
# （阈值按 MemTotal 自动缩放，12GB 机型不再使用 16GB 固定阈值）。
# 以下 units 由 y900-porting-services 提供；未安装该包时跳过
if [ -f /usr/lib/systemd/system/tb522fu-keyboard-light.service ]; then
  sudo systemctl enable --now tb522fu-keyboard-light.service
fi
if [ -f /usr/lib/systemd/user/tb522fu-sd-mount.service ]; then
  systemctl --user enable tb522fu-sd-mount.service tb522fu-sidekeys.service
fi
# y900-lid-accept.service 在物理验收后保持 disabled；y900-cinema.service 按需手动启用
# 磁吸手写笔自检（吸附后应出现 power_supply / UPower 设备；无需 Python 守护进程）:
pen-charge-status
cat /sys/class/power_supply/tb522fu_stylus/capacity 2>/dev/null
ls /sys/module/tb522fu_pen_charger/parameters/
sysctl vm.min_free_kbytes vm.swappiness vm.page-cluster
zramctl; free -h
grep -A12 'NVTCapacitivePen' /proc/bus/input/devices 2>/dev/null || true
./configs/y900/ambient/install.sh --enable
# EasyEffects 见 configs/y900/easyeffects/README.md（替换耳机 MAC 后复制）
```

#### 2.8.1 Dux greeter 登录页（greetd + dms-greeter）

`greetd` 已在 2.8 的基础命令中安装；`dux-greeter-git` 包随公开 release `y900-device-support-*` 分发（2.9.0 的 `install-y900-public-support.sh` 会安装它）。下面在 2.9.0 下载 `~/y900-support` 后执行；也可先免登录只下载 `dux-greeter-git-*.pkg.tar.zst` 完成本节：

```bash
# 如尚未执行 2.9.0，免登录按 y900-device-support-* 前缀选最新 tag 下载（不要使用裸 releases/latest，它现指向完整 rootfs）
mkdir -p ~/y900-support && cd ~/y900-support
REPO=KIDult2226/Y900-13-TB522FU-Linux-Mainline
TAG=$(curl -fsSL "https://api.github.com/repos/$REPO/releases?per_page=100" | python3 -c '
import json, sys
rels = [r for r in json.load(sys.stdin)
        if not r.get("draft") and not r.get("prerelease") and r.get("tag_name", "").startswith("y900-device-support-")]
assert rels, "no y900-device-support-* release found"
print(sorted(rels, key=lambda r: r["published_at"])[-1]["tag_name"])
')
BASE="https://github.com/$REPO/releases/download/$TAG"
curl -fL "$BASE/SHA256SUMS" -o SHA256SUMS
GREETER=$(awk '/dux-greeter-git-.*\.pkg\.tar\.zst$/ {print $2; exit}' SHA256SUMS)
curl -fL "$BASE/$GREETER" -o "$GREETER"
sha256sum --ignore-missing -c SHA256SUMS
sudo pacman -U --noconfirm --needed "./$GREETER"
sudo systemd-sysusers /usr/lib/sysusers.d/dms-greeter.conf
sudo systemd-tmpfiles --create /usr/lib/tmpfiles.d/dms-greeter.conf

cd ~/y900-porting
sudo install -Dm644 configs/y900/system/etc/greetd/config.toml.example /etc/greetd/config.toml
sudo install -Dm644 configs/y900/system/etc/greetd/niri/config.kdl /etc/greetd/niri/config.kdl
sudo install -Dm644 configs/y900/system/etc/greetd/niri/dms.kdl /etc/greetd/niri/dms.kdl
sudo install -Dm644 configs/y900/system/etc/greetd/niri_overrides.kdl /etc/greetd/niri_overrides.kdl
sudo systemctl daemon-reload
sudo systemctl disable getty@tty1.service 2>/dev/null || true   # 避免 getty 直接拉 niri 导致关机 session scope 死锁
sudo systemctl enable greetd.service
```

模板 `config.toml.example` 引用 `/usr/bin/dms-greeter` 和 `/etc/greetd/niri/config.kdl`，`greeter` 用户由包内 `sysusers.d` 创建。确认 SSH/串口仍可登录后再重启验证登录页；若 `dms-greeter` 不在 PATH，核对 `pacman -Ql dux-greeter-git`。不需要 greeter 时可跳过本节，仍可从 tty 运行 `niri-session`。若使用 `tuigreet` 替代 `dms-greeter`，`config.toml.example` 的 command 改成对应的 `tuigreet --cmd niri-session`，并同样 disable `getty@tty1.service`。

没有 greeter 时也可以直接 tty 登录后运行 `niri-session`：

```bash
systemctl --user enable dms.service
niri-session        # 从 tty1 普通用户会话启动 niri + DMS（或 greetd 登录）
```

**蓝牙地址（必配）**：把本机原厂地址写入 `/etc/modprobe.d/90-tb522fu-bluetooth.conf`（`root:root 0600`，**不要复制别人设备的 MAC**），
内容照 `configs/y900/system/etc/modprobe.d/90-tb522fu-bluetooth.conf.example` 填（`options hci_uart qca_bdaddr=XX:XX:XX:XX:XX:XX`）。
公共 DTS 不硬编码 `local-bd-address`（避免多台设备撞地址）；若跳过配置，`hci0` 的 `public_addr` 会保持全 0 并被内核关闭，导致 `btmgmt info` 为空、`bluetoothctl show` 报 `No default controller available`（见 issue [#5](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/issues/5)）。
也可改用 `configs/y900/system/etc/systemd/system/tb522fu-bluetooth-address@.service` + `/etc/tb522fu/bluetooth-address`（`root:root 0600`）经 MGMT `0x0039` 注入。

#### 2.8.2 本机日常配置模板（前 3 项强烈建议必装，其余按需）

`2.8.1` 之外，参考机日常使用的系统模板已全部放在 `configs/y900/system/`、`configs/y900/niri/`、`configs/y900/dms/`。其中 **`90-y900-power.conf`（防按电源键直接关机）、`90-y900-lowbat.conf`（防插 PC 直接关机）和 `y900-s2idle.conf`（防休眠一晚掉电 60%）强烈建议必装**；其余按需复制（`USER` 替换成你的日常用户名；先备份）：

| 模板 | 用途 |
|---|---|
| `configs/y900/system/etc/systemd/logind.conf.d/90-y900-power.conf` | 电源键/合盖/空闲交给 niri + `y900-lid-accept`（与参考机一致）；不用 lid 服务可改 `HandleLidSwitch=suspend` |
| `configs/y900/system/etc/locale.conf` | 中文 DMS/GTK/Qt 界面（`LANG=zh_CN.UTF-8`、`LC_CTYPE=en_US.UTF-8`） |
| `configs/y900/system/etc/UPower/UPower.conf.d/90-y900-lowbat.conf` | 避免 UPower 低电临界动作落 HybridSleep |
| `configs/y900/system/etc/systemd/system/upower.service.d/10-wait-battery-ready.conf` | UPower 启动前等 `qcom-battmgr-bat` 电压/设计容量就绪 |
| `configs/y900/system/etc/systemd/system/systemd-suspend.service.d/10-s2idle.conf`、`etc/tmpfiles.d/y900-s2idle.conf` | 保持 `s2idle` |
| `configs/y900/system/etc/systemd/system/systemd-backlight@backlight:ktz8866-backlight.service.d/80-tb522fu-blank.conf` | 锁屏暂黑不把亮度 1 写回开机最低值 |
| `configs/y900/system/etc/systemd/system/greetd.service.d/{80-tb522fu-upower,85-tb522fu-drm,90-y900-handoff}.conf` | greeter 等 UPower/DRM；`90-y900-handoff` 配合 `usr/local/lib/y900-handoff/guard` 和 pacman `95-y900-handoff.hook` |
| `configs/y900/system/etc/systemd/system/y900-greeter-access.{service,path}`、`usr/local/libexec/y900-greeter-access` | Dux 原子保存后恢复 `greeter` 只读 ACL（把单元里的 `USER` 改成实际用户名） |
| `configs/y900/system/etc/systemd/system/tb522fu-bluetooth-address@.service`、`usr/local/libexec/tb522fu-bluetooth-address` | 用 `/etc/tb522fu/bluetooth-address`（root 0600，自己的原厂 MAC）配置 WCN7861 |
| `configs/y900/system/etc/systemd/system/tb522fu-hexagonrpcd.service`、`usr/local/libexec/tb522fu-wait-ssc` | SSC 服务单元与等待助手；daemon、SSC libraries、`sns_reg.conf` 与机型级 sensors config 已在 `firmware/device-inputs/tb522fu-ssc-runtime.tar.gz`，由 runtime overlay 脚本落到 rootfs |
| `configs/y900/system/etc/systemd/system/tb522fu-module-index.service` + `...service.d/30-coldplug.conf`、`tb522fu-thp-madvise.service`、`y900-pm3-pon.service` + `usr/local/libexec/y900-pm3-read-pon` | 模块索引/QRTR/SMMU 冷插顺序、THP=madvise、诊断用 PM3 reset history（默认未 armed） |
| `configs/y900/system/etc/modprobe.d/{90-y900-cam-icp.conf,tb522fu-panel-retained.conf,v4l2loopback.conf}` | 参考机实际 modprobe 参数（IPE/面板保电/v4l2loopback） |
| `configs/y900/niri/config.kdl`、`configs/y900/dms/settings.json`、`configs/y900/dms/plugins/powerUsagePlugin/get-power-usage` | `wait-for-frame-completion-before-queueing`、Adwaita 图标主题、按所有 `type=Battery` 节点统计功耗 |
| `packages/scx-scheds-y900/` | 可选 `scx_lavd` PPD mode manager；不自动启用，默认 EEVDF 回退 |

安装前先看对应 `configs/y900/system/README.md`，其中每个 unit/脚本都列出了用途、依赖和是否可选。常见安装片段：

```bash
cd ~/y900-porting
sudo install -Dm644 configs/y900/system/etc/systemd/logind.conf.d/90-y900-power.conf /etc/systemd/logind.conf.d/90-y900-power.conf
sudo install -Dm644 configs/y900/system/etc/locale.conf /etc/locale.conf
sudo install -Dm644 configs/y900/system/etc/UPower/UPower.conf.d/90-y900-lowbat.conf /etc/UPower/UPower.conf.d/90-y900-lowbat.conf
sudo install -Dm644 configs/y900/system/etc/systemd/system/upower.service.d/10-wait-battery-ready.conf /etc/systemd/system/upower.service.d/10-wait-battery-ready.conf
sudo install -Dm644 configs/y900/system/etc/systemd/system/systemd-suspend.service.d/10-s2idle.conf /etc/systemd/system/systemd-suspend.service.d/10-s2idle.conf
sudo install -Dm644 configs/y900/system/etc/tmpfiles.d/y900-s2idle.conf /etc/tmpfiles.d/y900-s2idle.conf
sudo systemd-tmpfiles --create /etc/tmpfiles.d/y900-s2idle.conf
sudo install -Dm644 configs/y900/system/etc/systemd/system/greetd.service.d/{80-tb522fu-upower,85-tb522fu-drm}.conf /etc/systemd/system/greetd.service.d/
# 需要 Dux greeter 的 profile ACL 修复时（替换 USER），并安装 path/script：
sed 's/USER/你的用户名/g' configs/y900/system/etc/systemd/system/y900-greeter-access.service | sudo tee /etc/systemd/system/y900-greeter-access.service >/dev/null
sudo install -Dm644 configs/y900/system/etc/systemd/system/y900-greeter-access.path /etc/systemd/system/
sudo install -Dm755 configs/y900/system/usr/local/libexec/y900-greeter-access /usr/local/libexec/
sudo systemctl daemon-reload
```

蓝牙地址 helper、greeter handoff、remount 后的模块索引、`hexagonrpcd` 等待、scx_lavd 等更完整的依赖/启用步骤见 `configs/y900/system/README.md` 与 [TROUBLESHOOTING.md](TROUBLESHOOTING.md)；不要在没有对应私有组件/自己的 MAC 时盲目启用。

### 2.9 Y900 专用功能与模块

**目的**：在内核/桌面已经能启动的基础上，装上 Y900 专有模块、服务、音频配置和 Android 运行时。

#### 2.9.0 公开硬件/服务包安装（首选 `[y900-device]` 签名源；release 直装作回退）

**新系统（已启用 `[y900-device]` 签名源，推荐直接走 pacman 安装 18 个核心设备包，不在平板编译）**：

```bash
sudo pacman -Sy
sudo pacman -S --needed braun denial-app-camera dux-camera dux-lenovo-extras \
  gaze-y900 gaze-y900-camera-gui power-profiles-daemon scx-scheds-y900 \
  tb522fu-camera-isp tb522fu-desktop-policy v4l2loopback-y900 wowtype-npu \
  y900-audio-firmware y900-dolby-dap y900-fd-3a y900-ipe-3a \
  y900-plymouth-theme y900-porting-services
```

**回退 / 补充资产（`y900-device-support-*` release 免登录直装）**：注意仓库 `releases/latest` 现指向完整 rootfs `y900-rootfs-*`，**不要**使用裸 `gh release view`；请按 `y900-device-support-*` 前缀筛选 tag：

```bash
mkdir -p ~/y900-support && cd ~/y900-support
REPO=KIDult2226/Y900-13-TB522FU-Linux-Mainline
TAG=$(curl -fsSL "https://api.github.com/repos/$REPO/releases?per_page=100" | python3 -c '
import json, sys
rels = [r for r in json.load(sys.stdin)
        if not r.get("draft") and not r.get("prerelease") and r.get("tag_name", "").startswith("y900-device-support-")]
assert rels, "no y900-device-support-* release found"
print(sorted(rels, key=lambda r: r["published_at"])[-1]["tag_name"])
')
echo "selected support tag: $TAG"
# 免登录下载 SHA256SUMS、安装脚本、safe_pacman_install.py 与全部 .pkg.tar.zst
curl -fsSL "https://api.github.com/repos/$REPO/releases/tags/$TAG" | python3 -c '
import json, sys, urllib.request
for a in json.load(sys.stdin)["assets"]:
    n = a["name"]
    if n in ("SHA256SUMS", "install-y900-public-support.sh", "safe_pacman_install.py") or n.endswith(".pkg.tar.zst"):
        print("downloading", n)
        urllib.request.urlretrieve(a["browser_download_url"], n)
'
sha256sum --ignore-missing -c SHA256SUMS
chmod +x install-y900-public-support.sh
sudo ./install-y900-public-support.sh --assets-dir . --enable-services
```

> **资产分布说明（截至 2027-01-02）**：
> - `y900-device-support-20270101` 提供更新后的核心 `.pkg.tar.zst` 包（含 `power-profiles-daemon 0.30-18`、`y900-plymouth-theme 1.4.0-1`、`dux-greeter-git` 等）；其中附带的可选闭源/第三方 `.pkg.tar.xz`（如 `wps-office-cn`/`todesk-bin`/`wemeet-bin`/`cmb-firmbank`）不会被 `install-y900-public-support.sh` 自动安装。
> - `y900-npu-runtime.tar.zst`、`droidloom-gui`/`droidloom-superdrag`/`droidloom-y900-*`、`wowtype-npu-runtime.tar.zst` 等附加资产目前仍在 `y900-device-support-20261230` 中（可单独按 tag 下载校验）；音频/CDSP 固件已由 `make-firmware-overlay.sh bundled` + `y900-audio-firmware` 覆盖，`tb522fu-camera-loom10.service` 已由 `self-update.sh --companions-only` 覆盖。

Release 中包含的 Y900 硬件/服务包（共 23 个预编译包，清单见 [`packages/README.md`](../packages/README.md)）：
`braun`、`dux-camera`、`y900-fd-3a`、`y900-ipe-3a`、`v4l2loopback-y900`、`y900-porting-services`、
`power-profiles-daemon`、`y900-dolby-dap`、`y900-audio-firmware`、`tb522fu-desktop-policy`、
`dux-lenovo-extras`、`scx-scheds-y900`、`y900-plymouth-theme`、`tb522fu-camera-isp`、`gaze-y900`、
`gaze-y900-camera-gui`、`dux-greeter-git`、`dux-handwriting`、`droidloom-gui`、
`droidloom-superdrag`、`droidloom-y900-icon-overlay`、`droidloom-y900-inputflinger`、
`droidloom-y900-notification-sound`；以及 `y900-cdsp-firmware.tar.zst`、
`y900-npu-runtime.tar.zst`、`y900-audio-firmware.tar.zst`、`wowtype-0.7.18-npu-source.tar.zst`、
`wowtype-npu-runtime.tar.zst`、`tb522fu-camera-loom10.service`。
`y900-fd-3a` 提供 FD 默认 modprobe/broker drop-in；`y900-ipe-3a 0.3.8-1` 在静态相机 DT 可用时
安装/升级自动启用 IPE 预览 Mode1（`sudo y900-ipe disable-preview` 一键回退 FD 并跨升级记住
opt-out）；`v4l2loopback-y900 0.15.4-4`（`this_module=0x500`）已与 `7.4.0-rc7-tb522fu-loom10` #190
（`最新内核 release`）匹配，后续换内核时仍需同树重建。
不需要私有 `y900-local-pkgs`、`[y900-local]` 源或 `build-inputs`。独立 `dux-imefocus` 已移出默认公开 release（由 `dux-plugin-virtualkeyboard` 内置更新版 `libduximefocus.so` 跳过 `wayland_v2`），配方保留在 `packages/dux-imefocus/`（`1.0.2-1`，声明 `conflicts=('dux-plugin-virtualkeyboard')`），仅在未装 `dux-plugin-virtualkeyboard` 时按需构建。若已有旧手工文件
导致 `pacman -U` 报 `exists in filesystem`，用 release 内 `safe_pacman_install.py`：

```bash
sudo python3 ~/y900-support/safe_pacman_install.py ~/y900-support/y900-porting-services-*.pkg.tar.zst
```

#### 2.9.1 内核模块与服务（NPU / IRIS / 相机 / AON / Gaze）

**做法（推荐：由同一 release 的 companion 资产安装，不编译）**：模块/DTB 与 NPU/IRIS/相机/AON/PM3 脚本和服务都随 `KIDult2226/linux` release 发布；**`self-update.sh` 全量更新会自动安装这些 companion**。全新安装首启后，在板端以 root 运行一次（要求 release 的内核 release 与当前 `uname -r` 相同，否则脚本拒绝）：

```bash
# 使用当前运行内核对应的 release；不固定 tag 时自动选最新完整 release
sudo bash flash/arch/board/self-update.sh --companions-only
# 或明确固定：sudo RELEASE_TAG=<release-tag> bash flash/arch/board/self-update.sh --companions-only
```

脚本会下载并校验 `SHA256SUMS`，安装：

- userspace 模板（`90-y900-ath12k.conf`、`90-tb522fu-stylus-notify.rules`、`90-y900-zram.conf`、`zram-swap.service`、`00-y900-ath12k-wowlan-disable`、`tb522fu-stylus-notify`、`pen-charge-status`、`y900-zram-setup`、`droidloom-memory-pressure`）；
- **NPU/CDSP 固件与 helper**：固件 20 文件在公开 `firmware/npu/`，并随公开 [最新设备支持 release](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases?q=y900-device-support) 的安装资产直接解包到 `/usr/lib/firmware/qcom/sm8750/lenovo/tb522fu/`（2.9.0 安装脚本已做；`make-firmware-overlay.sh` 在重做 rootfs 时也会复制）。**已有系统只跑 `self-update.sh` 时不会自动补装 CDSP 固件**，请从最新设备支持 release 解包一次：
  `sudo tar --no-same-owner --no-overwrite-dir --zstd -xf y900-cdsp-firmware.tar.zst -C /`
  用户态 `y900-npu` / `y900-npu-app` / `npu-run` / `npu-status` 源码在 `npu/`；二进制 artifacts（`htpctl`/`htp-check`、`libcdsprpc.so*`、`libggml-htp-v79.so`、`fastrpc_shell_unsigned_3`）与 activation units 在公开 release 的 `y900-npu-runtime.tar.zst`，解包到 `/`（仅 Y900/TB522FU，哈希由 release `SHA256SUMS` 校验）。验证：
  `sudo /usr/local/libexec/y900-npu/activate.<tag> verify --no-install`（root 运行时显示 `firmware: ok (20 files)`）、`y900-npu status`；`/dev/fastrpc-cdsp` 存在且对用户有 rw ACL、`remoteproc* name=cdsp state=running` 才算真正可用。
- NPU：`/usr/local/libexec/y900-npu/{activate,activate.template,install-npu-bundle.sh}` → `install-npu-bundle.sh --release "$KREL" --dir <下载目录>` → `/var/lib/tb522fu/npu-<tag>/` 与 `activate.<tag>`；
- IRIS/相机/AON/PM3：`activate-iris.sh` → `/usr/local/libexec/tb522fu-iris-activate`；`tb522fu-gaze-awake` → `/usr/local/libexec/tb522fu-gaze-awake`；`y900-pm3-read-pon` + `y900-pm3-pon.service`（诊断按需启用）；`tb522fu-aon-cam.service`、`tb522fu-camera-loom10.service`、`tb522fu-iris-loom10.service` → `/etc/systemd/system/`；`70-tb522fu-aon-cam.rules` → `/etc/udev/rules.d/`；
- 对 camera/IRIS/AON 三个 unit 做 `systemctl enable`（不启动，重启后生效）并 reload systemd/udev。`y900-pm3-pon.service` 保持 disabled，只有写入 `/var/lib/tb522fu/pm3-pon/armed` 才按需运行。

**手动等价清单**（只在无法运行脚本/审计时使用）：从目标 release 下载全部 companion 资产并在板端按上述路径安装；NPU 必须用 `install-npu-bundle.sh` 生成通过哈希校验的 `npu-<tag>`，不要把 `.ko` 单独塞进 `/lib/modules`；IRIS 服务的 `ExecStart=/usr/local/libexec/tb522fu-iris-activate` 必须有可执行文件。检查：

```bash
uname -r
ls /usr/lib/modules/$(uname -r)/extra/
ls -l /usr/local/libexec/y900-npu/activate.* /var/lib/tb522fu/npu-*/cdsp-session.sh
systemctl status tb522fu-camera-loom10.service tb522fu-iris-loom10.service tb522fu-aon-cam.service --no-pager
ls -l /dev/tb522fu-aon-cam 2>/dev/null || true
ls /dev/video* 2>/dev/null | head
```

> **相机服务开机修复（2026-12-26）**：旧 release companion 中 `tb522fu-camera-loom10.service` 在早期 boot 用
> `ExecCondition` 检查 `card1-DSI-1/dpms=On` 与 `enabled=enabled`，显示未就绪时会直接跳过整台相机服务，
> 表现为“重新装完什么驱动都缺”。公开仓库的 `configs/y900/system/etc/systemd/system/tb522fu-camera-loom10.service`
> 和 `flash/arch/overlay/`、`linux/y900/camera/` 已改为 `ExecStartPre` 最多等待 60 秒并保留板型检查；
> 如果当前已安装 release 的 companion 仍是旧单元，直接安装公开 release 资产或仓库模板：
>
> ```bash
> sudo install -Dm644 tb522fu-camera-loom10.service /etc/systemd/system/tb522fu-camera-loom10.service
> # 或从 y900-porting 仓库：
> sudo install -Dm644 configs/y900/system/etc/systemd/system/tb522fu-camera-loom10.service /etc/systemd/system/tb522fu-camera-loom10.service
> sudo systemctl daemon-reload
> sudo systemctl enable --now tb522fu-camera-loom10.service
> ```
>
> `flash/arch/board/zram-swap.service` 的 `Before=swap.target` ordering cycle（曾导致 NetworkManager
> 开机不自启）也已移除；与 `configs/y900/.../zram-swap.service` 和 `[y900-local]` 包保持一致。

> 参考机另有 `y900-npu` / `y900-npu-ready@` 用户 helper；`y900-npu`/`y900-npu-app` 与 runtime 现已公开在 `npu/` 与 release `最新设备支持 release`，`y900-npu-ready@` 仅作可选自动登录便利，不是公开 release 的必要条件。SSC runtime/config 的公开输入见 `firmware/device-inputs/README.md`，逐机 state 不随包分发。

> **边界**：AON 注视使用仓库提供的机型级 SSC runtime/static config；overlay 同时带入固定哈希的 factory sensor-calibration records。运行期 gyro 学习表和日志不复制。装好公开包后，`dux-lenovo-extras` 的 `install.sh --system` 安装 AON daemon 与 user unit；在 Dux 设置页或命令行启用注视不息屏（1/2/3/5/10 秒延迟；与 `[y900-local]` 的 `y900-porting-services` 的 `tb522fu-gaze-awake` 为同一文件，安装后用 `pacman -Qo /usr/local/libexec/tb522fu-gaze-awake` 核对归属，避免版本漂移）：

```bash
lenovo-extras-ctl status
lenovo-extras-ctl attention apply 1 3
lenovo-extras-ctl attention status
```

Gaze 锁屏/人脸（公开分发）：公开 release 提供 `gaze-y900`、`gaze-y900-camera-gui` 和其直接依赖 `tb522fu-camera-isp`（2.9.0 的安装脚本会安装全部包）；源码在 `packages/gaze-y900/`、`packages/gaze-y900-camera-gui/`、`packages/tb522fu-camera-isp/`。内核 `tb522fu_gaze.ko` 随 `linux` release companion 提供。启用与配置：

```bash
sudo systemctl enable --now gazed.service
# 可选：首次密码登录时把 HWKM 会话密钥交给 gazed；先备份 /etc/pam.d/greetd
sudo cp /etc/pam.d/greetd /etc/pam.d/greetd.bak
sudo install -Dm644 packages/gaze-y900/greetd.pam.example /etc/pam.d/greetd
# 如果已有自定义 greetd PAM，改为仅手动加入两行 optional pam_gaze_session.so
```

`gaze-y900` 的 PAM 模块从公开 `packages/gaze-y900/pam_gaze_hwkm.c` 编译；`gaze-y900-camera-gui` 使用 Y900 前摄像素修正。`gaze` 需要按 2.8 创建 UID 1001 的日常用户；参考机已完成真人锁屏验收，其它机器仍需自行录入并验证密码回退。未安装 Gaze 时使用密码登录，不影响相机/音频/NPU/充电。

#### 2.9.2 音频

- 内核 `y900/audio` 已在 Image 中；DTB 六路最大音量 1023，UCM/拓扑在 `flash/arch/overlay`（首启已装）。
- 用户态原厂 Dolby DAP3（公开 release `最新设备支持 release` 已带
  `y900-dolby-dap-1.0.0-7-aarch64.pkg.tar.zst`，2.9.0 安装脚本会安装；也可从
  `packages/y900-dolby-dap/` 和 `audio/dolby-dap/` 查看源码）：10 个动态 profile/方向文件加 3 个 legacy alias
  （共 13 份）、`loud` 后处理链、空闲 SIGHUP 实时热切、原子持久 symlink 与 PipeWire 扬声器 sink `pregain` 同步；
  提供 `y900-dolby.service`，保留 `y900.internal.stockdax` 节点；详见
  [`audio/dolby-dap/README.md`](../audio/dolby-dap/README.md)。参考机当前默认 `loud-landscape` + `post=loud`
  （`y900-dolby.service` enabled，`y900-stockdax.service` disabled 保留回退）。回退：

  ```bash
  systemctl --user disable --now y900-dolby.service
  systemctl --user enable --now y900-stockdax.service
  cp ~/.local/share/y900-dolby/nirirotate-stockdax.rollback \
     ~/.local/bin/y900-niri-rotate-stockdax
  # 可选：pacman -R y900-dolby-dap
  ```

- 用户态 StockDAX（回退，会替换默认内放路由）：

  ```bash
  # 需要私有输入（原厂 DAX XML、IR 等，参见 audio/loom10-stock/README.md）
  export Y900_AUDIO_PRIVATE=/path/to/private/tb522fu-loom7
  cd ~/y900-porting/audio/loom10-stock/stockdax
  ./build-pack.sh
  ./scripts/deploy-stockdax.sh "$PWD/pack"
  systemctl --user enable --now y900-stockdax.service
  ```

  从 DAP 回到 StockDAX 或再恢复 `y900-studio2`，按 `audio/loom10-stock/ROLLBACK-STOCKDAX.md`；`y900-studio2` 的原始 profile 为参考机私有配置。
- 蓝牙耳机 EQ（STAX SPIRIT S3）：按 `configs/y900/easyeffects/README.md` 复制预设、替换 autoload 设备 MAC、合并 `easyeffectsrc.snippet`。

#### 2.9.3 DroidLoom 与 Android 应用

1. 按上游安装预览包（aarch64 Arch 仓库，含 Android 17 cell 镜像）：

   ```bash
   curl -fLO https://denialwm.github.io/droidloom/install.sh
   less install.sh
   sh install.sh --gapps
   ```

2. Y900 fork 预编译包与源码：[`KIDult2226/droidloom` Releases](https://github.com/KIDult2226/droidloom/releases/latest)（`v0.1.0-75`）提供平板身份（`/etc/machine-info` 的 `HARDWARE_MODEL`）、Activity Embedding、presenter 返回键/10-bit、hwrng 修复和 `contrib/y900/` 运行时配套。**优先使用预编译 Release 或 `y900-device-support-20261230` 中的 `droidloom-*` 包，不要在 Y900 平板上编译**。若维护者需修改源码，请在工作站或 GitHub-hosted aarch64 runner 按 fork 的 `docs/BUILDING.md` 构建后发布。
   `/etc/machine-info` 写 `HARDWARE_MODEL=TB522FU`（或由 DroidLoom 包识别）后，cell 自动启用平板属性。
3. 微信分栏 `libinputflinger.so` 4 字节补丁、`androidx.window.extensions.jar` v4 override 见
   [hardware/DROIDLOOM-Y900.md](hardware/DROIDLOOM-Y900.md)（只影响带 ActivityEmbedding 规则的应用；QQ 无规则）。
4. UnifiedPush（可选）：使用 upstream `denialwm/phonewave` 构建 `phonewave-pushd`（参考机 release 67 配套），
   安装用户级 unit 后即可在 DroidLoom 休眠中接收推送；推送后端与设备注册不包含任何账号/密钥在仓库中。

#### 2.9.4 应用（可选）

- 浏览器：Thorium（包/源按当前 Arch ARM64 取得）。
- 截图/OCR：优先 `[y900-local]` 的 `mark-shot-dux`（含 Y900 VAAPI/GIF/尺寸修复；`sudo pacman -S mark-shot-dux`）；上游 release `mark-shot` `dux-v0.2.9-3` 仅作 x86_64/兼容回退。
- 视频：`PiliPlus` 最新 release（`v2.2.2+5826-arm64` 等，以 Releases 页面为准，纯 Wayland + IRIS 硬解）；`mpv-dux-y900` release（mpv 配置 + Dux OSD + 面板 LUT）。
- 参考机本地包：SPlayer-Next 1.2.1 aarch64、WPS、Miyu 等不随公开主仓库强制安装。
- 音频调音：EasyEffects 模板；STAX AutoEq 已在 `configs/y900/easyeffects/`。

#### 2.9.5 快速核对

```bash
uname -r                                   # 7.4.0-rc7-tb522fu-loom10
cat /proc/cmdline | grep -o deferred_probe_timeout=30
systemctl --failed --no-legend
systemctl --user status dms.service niri-rotate.service 2>/dev/null
niri msg outputs                           # 3840x2560@120 / scale / HDR
ls /dev/tb522fu-aon-cam                    # root:video 0660
lenovo-extras-ctl status
lenovo-extras-ctl attention status
y900-npu run --json 2>/dev/null | head     # 若已装 NPU helper
```

### 2.10 板端自更新（Release 直装与回退）

完整的一键脚本（`flash/arch/board/self-update.sh`）、手动等价步骤、重启后验收、回退与给板端会话的请求模板已统一收拢至 **[UPDATE.md](UPDATE.md)**。

```bash
rm -rf /tmp/y900-porting
git clone https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline.git /tmp/y900-porting
cd /tmp/y900-porting
sudo bash flash/arch/board/self-update.sh --plan   # 只预览自动选中的最新完整 release
sudo bash flash/arch/board/self-update.sh          # 校验、备份、安装内核与 companion、回读核验
sudo reboot
```

- 适用于 8+128 / 12+256 / 16+512 等全部 SKU（portable `boot_b`）；**只写 `boot_b`，不写 `boot_a`**。
- 日常软件更新（`pacman -Syu`）与旧系统迁移入口同样见 [UPDATE.md](UPDATE.md) 和 [pacman/MIGRATION.md](pacman/MIGRATION.md)。

### 2.11 恢复原厂 Android

**目的**：需要回 Android、送修或转手时把原厂启动链恢复。此操作只恢复 Android 系统，`userdata` 里的 Android 数据已被 Arch 覆盖，找不回来；解锁标志不会清除。

- 9008 写回本机备份的 LUN4 主/备 GPT、`boot_a`、`boot_b`、`vbmeta_a/b`、`pvmfw_a/b`（至少 `boot_a`/`boot_b`/GPT），再按需刷回原厂 `super`/`vendor_boot` 等。Windows 用刷机匣/LTBox，Linux/WSL 用 2.1 的 `qdl-rs`。
- 清除/重建 `userdata`（已被 Arch ext4 覆盖）。
- 重启进 Android；`fastboot getvar unlocked` 仍为 `yes`，不是失败；UBL 没有回锁步骤。
- 不要拿 2.0.15.026 的 `boot`/`init_boot`/GPT 刷到 2.5.10.076 上。

## 3. 更换其它发行版 / 自选 Rootfs

[返回 Hub](../README.md) · [复现教程](#29-y900-专用功能与模块) · [通用软件线](UNIVERSAL.md) · [子仓库索引](maintainer/BUILD-AND-RELEASE.md)

### 支持边界（先读）

- **默认官方路线**：使用本项目提供的 Arch Linux ARM64 预置联网底包（由 [`.github/workflows/rootfs-base.yml`](../.github/workflows/rootfs-base.yml) 在 GitHub-hosted `ubuntu-24.04-arm` 上基于官方 GPG 验签底包构建，预装 `networkmanager`、`wpa_supplicant`、`iwd`、`wireless-regdb` 并启用 `NetworkManager.service`），配合 `flash/arch/make-rootfs.sh` 与本地 `make-firmware-overlay.sh`。这条路线自 `rootfs-base-20270102-pacman` 起已预置签名源 `[dux-aarch64]` + `[y900-device]`、公钥与首启 keyring 信任服务；也可以从公开 `y900-device-support-*` 或两个 pacman 签名仓库安装预编译包，无需自行编译。旧系统迁移见 [pacman/MIGRATION.md](pacman/MIGRATION.md)。
- **拉取其它发行版或自选 rootfs**：本项目**只提供 Arch Linux（`.pkg.tar.zst`）预编译包**，不提供 `.deb`、`.rpm`、`.apk`、Nix derivation 或其他发行版的二进制源。如果你改用 Debian、Ubuntu、Fedora、Alpine、NixOS 或自建 rootfs，**需要自己从本仓库及对应子仓库的源码解决依赖、编译并打包用户态组件**；本页只提供更换发行版必须对齐的底层接口与源码入口。
- **编译地点提醒**：无论目标发行版是什么，**不要在 Y900 平板上编译**，请在本机工作站或 GitHub-hosted runner 上交叉/原生编译后再推到平板。

### 更换发行版必须对齐的 6 个接口

#### 1. 内核、`boot_b`、DTB 与模块

- 直接复用 [`KIDult2226/linux` Releases](https://github.com/KIDult2226/linux/releases) 的 portable `boot_b-*.img`、`sm8750-lenovo-y900-acm.dtb` 与配套 `modules.tar.gz`（免登录可运行 `bash flash/arch/board/self-update.sh --plan` 查最新 tag 与资产名，再用 `curl -fLO https://github.com/KIDult2226/linux/releases/download/<tag>/<asset>` 下载并按 `SHA256SUMS` 校验）；
- 将 `modules.tar.gz` 解压到目标 rootfs 的 `/usr/lib/modules/`（并注意 `depmod` 版本匹配）；
- 不要让目标发行版自带的内核包（例如 `linux-image-arm64`、`linux-aarch64`）覆盖 `boot_b` 或替换 `/usr/lib/modules/<kver>`。

#### 2. `userdata` 分区布局与启动标记

`boot_b` 内置 initramfs（`y900/check-root`）按以下条件发现并校验根分区，与发行版无关：

- 分区名：`PARTNAME=userdata`（动态发现，兼容 8+128 / 12+256 / 16+512，不要写死 `/dev/sda16` 或起止扇区）；
- 文件系统与卷标：`ext4`，`LABEL=arch`（如要改卷标，需要自行修改 initramfs 并重打 `boot_b`）；
- 根标记文件：`/etc/y900-arch-root` 至少包含以下两行：

```text
board=lenovo-tb522fu
root=arch
```

如果目标发行版自带 `fstab` 生成机制，确保 `/` 挂载项与 `LABEL=arch` 一致（参考 [`flash/arch/overlay/etc/fstab`](../flash/arch/overlay/etc/fstab)）。

#### 3. 设备固件 Overlay

- 使用 [`flash/arch/make-firmware-overlay.sh`](../flash/arch/make-firmware-overlay.sh) 的 `bundled` 输入生成并校验 108 个目标固件文件，合并进目标 rootfs 的 `/usr/lib/firmware/`。同时用 [`flash/arch/make-device-runtime-overlay.sh`](../flash/arch/make-device-runtime-overlay.sh) 落地 SSC daemon/libraries、静态 sensors config、31 项工厂传感器校准与脱敏的三摄 EEPROM/OTP 功能校准快照。仅剔除已识别的 OV13B10 serial 字段；运行期学习 state/logs 不复制。相机硬件 NVMEM 仍由运行时驱动读取。原厂 vendor dump 参数仍可用于维护者验证来源/更新输入，但新用户不需要提供它。
- 注意确认目标发行版的固件查找路径（部分发行版 `/lib/firmware` 是指向 `/usr/lib/firmware` 的软链；非 usrmerge 布局需自行对齐）。

#### 4. 首启串口、内核模块与音频 / 蓝牙配置

首启 USB gadget **只提供 ACM 串口（`1d6b:0104`，`/dev/ttyACM0` / `ttyGS0`），不提供 `usb0` 网卡**。切换发行版时需等价迁移 [`flash/arch/overlay/`](../flash/arch/overlay/) 中的配置：

| 原文件 | 作用 / 迁移要求 |
|---|---|
| `etc/systemd/system/getty.target.wants/serial-getty@ttyGS0.service` | 首启串口登录（非 systemd 发行版请在对应 init 中配置 `ttyGS0` `115200 8N1`） |
| `etc/modules-load.d/tb522fu.conf`、`tb522fu-sd.conf` | 按顺序加载 `i2c_qcom_geni`、`wcd939x_usbss`、`pmic_glink`、`qcom_battmgr` 等依赖，避免 `pmic_glink` 早于依赖加载（见 [TROUBLESHOOTING.md](TROUBLESHOOTING.md) `ISSUE-2`） |
| `etc/modprobe.d/tb522fu.conf`、`tb522fu-panel-retained.conf` | 面板 `keep_panel_on=1` 与驱动参数 |
| `configs/y900/system/etc/systemd/logind.conf.d/90-y900-power.conf`、`etc/UPower/UPower.conf.d/90-y900-lowbat.conf`、`etc/tmpfiles.d/y900-s2idle.conf` | 电源键交由桌面接管、防止插 PC 误触发 HybridSleep 关机、保持 `s2idle` 防一晚掉电（强烈建议等价迁移） |
| `usr/lib/firmware/qcom/sm8750/`、`usr/share/alsa/ucm2/` | SKTune bc25 音频拓扑与 TB522FU ALSA UCM2 配置 |
| 蓝牙地址（**必配**） | 公开 DTS 不写死 `local-bd-address`；需通过 `qca_bdaddr` 或等价服务设置本机独立地址（见 [2.9](#29-y900-专用功能与模块)） |

#### 5. 首启联网组件

由于没有 `usb0` 网卡，建议在制作 rootfs 时直接预装并启用 `NetworkManager`、`wpa_supplicant`、`iwd`、`wireless-regdb`（或发行版等价工具如 `systemd-networkd` + `iwd`），避免首启后只能靠串口手动传包。

#### 6. 用户态包源码入口（需自行编译）

| 类别 | 源码位置 | 说明 |
|---|---|---|
| Y900 硬件与服务包（线 A） | 本仓库 [`packages/`](../packages/README.md)、[`audio/`](../audio/)（固件说明见 [`audio/firmware/README.md`](../audio/firmware/README.md)）、[`npu/`](../npu/README.md)、[`configs/y900/`](../configs/y900/README.md)、[`scripts/`](../scripts/) | `PKGBUILD` 仅作依赖、补丁、安装路径与 systemd unit 的参考配方；非 Arch 需按目标发行版打包规范移植 |
| 通用触摸桌面栈（线 B） | [UNIVERSAL.md](UNIVERSAL.md) 与 `desktop-env-forks/stacks/desktop.json` | 依赖 Rust/Cargo、Qt 6.7+、Go、Wayland 协议、`libdisplay-info`、CMake/Ninja、Fcitx5；按 `smithay` → `niri` → `dux-qt-runtime` + `quickshell` → `DankMaterialShell` / `dux-files` / 插件顺序编译 |
| 跨仓库子项目 | [maintainer/BUILD-AND-RELEASE.md](maintainer/BUILD-AND-RELEASE.md) | 含 `dux-camera`、`dux-lenovo-extras`、`droidloom`、`mark-shot`、`PiliPlus`、`dux-gallery` 等 |
| NPU / 音频二进制运行时 | [hardware/OVERVIEW.md](hardware/OVERVIEW.md) | `htp-check`、`libcdsprpc.so*`、`libggml-htp-v79.so` 等按各自 libc/ABI 兼容性验证；Dolby runtime 涉及闭源/原厂依赖 |

### 社区同板其它发行版参考

以下仓库与本项目无二进制兼容保证，仅供自行构建其它发行版时参考：

- [yeyebbc/tb522fu-debian](https://github.com/yeyebbc/tb522fu-debian)
- [arkylin/y900-linux](https://github.com/arkylin/y900-linux)

## 4. 延伸阅读

- **完整镜像首装（推荐）**：[FULL-ROOTFS.md](FULL-ROOTFS.md)
- **日常更新（软件包 + 内核）**：[UPDATE.md](UPDATE.md)
- **旧系统迁移至签名 pacman 源**：[pacman/MIGRATION.md](pacman/MIGRATION.md)
- **常见踩坑与已知问题**：[TROUBLESHOOTING.md](TROUBLESHOOTING.md)
- **Y900 硬件总览与能力矩阵**：[hardware/OVERVIEW.md](hardware/OVERVIEW.md) · [hardware/MATRIX.md](hardware/MATRIX.md)
- **通用桌面线（非 Y900）**：[UNIVERSAL.md](UNIVERSAL.md)
- **维护者构建、打包与发布**：[maintainer/BUILD-AND-RELEASE.md](maintainer/BUILD-AND-RELEASE.md) · [maintainer/FULL-ROOTFS-BUILD.md](maintainer/FULL-ROOTFS-BUILD.md)

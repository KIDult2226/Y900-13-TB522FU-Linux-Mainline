# Y900 13 / TB522FU 完整桌面首装指南

面向 **Lenovo Y900 13（TB522FU，SM8750）** 的 Arch Linux ARM64、niri 和 Dux Shell 完整首装包，从原厂 Android **2.5.10.076（B 槽，已解锁）** 一步步完成下载、准备镜像、EDL 刷入、首次启动与联网更新。

- 已有 Arch Linux 系统？不要重刷，请走 [UPDATE.md](UPDATE.md)（旧源先按 [pacman/MIGRATION.md](pacman/MIGRATION.md) 迁移）。
- 想用 `rootfs-base` 手工拼装或更换其它发行版？见 [REPRODUCE.md](REPRODUCE.md)。
- 维护者构建流程与冻结输入说明见 [maintainer/FULL-ROOTFS-BUILD.md](maintainer/FULL-ROOTFS-BUILD.md)。

> 这条新装路径仍需在备用机做完整冷启动验收；不要用唯一的日用机做首装测试。写入 `userdata` 会覆盖原有 Android 个人数据，恢复启动镜像无法找回数据。

## 1. 前提条件与准备

1. 确认平板型号与状态：**TB522FU、原厂 ZUI `2.5.10.076`、活动槽 B、`fastboot getvar unlocked` 为 `yes`、电量高于 60%**。尚未解锁请先按 [REPRODUCE.md 2.2](REPRODUCE.md#22-解锁-bootloaderubl-路线) 完成 UBL 解锁并留存原厂分区备份；刷机前建议先在原厂 Android 中记下本机蓝牙 MAC（**设置 → 关于平板电脑 → 状态信息 → 蓝牙地址**，供首启后配置 [TROUBLESHOOTING.md](TROUBLESHOOTING.md) / `ISSUE-5`）。
2. 另存个人数据、原厂分区和校验值，保留可回退的原厂启动文件（如 `TB522_xbl_s_devprg_ns.melf` 获取见 [REPRODUCE.md 1.2](REPRODUCE.md#12-需要准备的文件)）。解锁会清空数据且目前没有公开回锁路径；安装器不会替你解锁、切槽、重启进系统或修改 GPT。如何进入 9008 EDL 模式：关机（长按电源键 15 秒）→ 按住音量加键（部分机器音量加+减）插 USB 数据线 → 主机出现 `05c6:9008`。
3. Linux 工作站（Windows 请用 WSL2 + `usbipd-win` 透传 USB，macOS 请用带 USB 直通的 Linux 虚拟机）需具备：`git`、`curl`、Python 3.11+、`bash`、`coreutils`、`e2fsprogs`、`util-linux`、`zstd`、串口终端（`tio` 或 `screen`），以及 patched `qdl-rs`（Linux `x86_64` glibc ≥ 2.42 可直接下载预编译包，无需装 Rust 工具链；非 `x86_64` 或旧 glibc 需自行编译，见第 4.1 节）。下载分卷 + 组装 tar + 解压 kit + 32 GiB 镜像 + 刷后 32 GiB 读回校验共建议预留 **65 GiB 以上**可用空间（个人数据备份另计）。请使用普通用户准备镜像。
4. 完整 rootfs 内置：
   - 冻结里程碑的 **1,062 个精确软件包**（含 PPD `0.30-18`、Plymouth `1.4.0-1`、DroidLoom v75 与 WowType 模型）、内核 `7.4.0-rc7-tb522fu-loom10`、完整运行模块树；
   - 机型级固件、SSC runtime/config、31 项工厂传感器校准、已清除已知 OV13B10 16 B serial 字段的三摄 EEPROM/OTP 快照与 7 个静态 WowType 模型（正常 `prepare` **不再需要**原厂 `vendor/` 转储；相机运行时仍读取板上 NVMEM）；
   - 强制签名的 `[dux-aarch64]` + `[y900-device]` 源配置（`SigLevel = PackageRequired DatabaseRequired TrustedOnly`，置于官方源之前）、`/etc/pacman.d/{dux-aarch64,y900-device}.mirrors` 与 `/etc/pacman.d/keys/` 公钥，首启自动初始化每机 keyring 并本地签名两把公钥；旧 `[y900]` / `Optional TrustAll` 已移除。
   - **不包含** Android 用户数据、第三方登录、运行期 SSC state/gyro 学习表、已识别的相机模块 serial、人脸模板、蓝牙身份或私有 `[y900-local]`。

## 2. 下载并校验最新完整 rootfs

正式公开发布入口始终见 [最新完整 rootfs (`releases/latest`)](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/latest)（最新 `y900-rootfs-*` 正式 release，当前首版含签名源镜像为 `y900-rootfs-20270102`）。先克隆本仓库（获取下载与校验脚本），再匿名查询最新 tag 并下载（全程**无需登录 GitHub / 无需 `gh` token**；下载目标目录必须尚不存在）：

```bash
git clone https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline.git y900-porting
cd y900-porting
REPO=KIDult2226/Y900-13-TB522FU-Linux-Mainline
TAG=$(curl -fsSL "https://api.github.com/repos/$REPO/releases?per_page=100" | python3 -c '
import json, sys
rels = [r for r in json.load(sys.stdin)
        if not r.get("draft") and not r.get("prerelease") and r.get("tag_name", "").startswith("y900-rootfs-")]
assert rels, "no stable y900-rootfs-* release found"
print(sorted(rels, key=lambda r: r["published_at"])[-1]["tag_name"])
')
echo "selected tag: $TAG"
python3 distribution/y900_full_release.py download \
  --repo "$REPO" --tag "$TAG" \
  --work "$HOME/y900-rootfs-download" \
  --output "$HOME/y900-rootfs-kit"
```

下载器会校验每个分卷、完整 tar 和 kit 内 `SHA256SUMS`，并调用 `flash/arch/install-full.py verify`。请同时通过独立可信渠道核对发布者与源码提交；包内同源 `SHA256SUMS` 只校验一致性。

## 3. 准备每台设备独立的 ext4 镜像

不要直接把下载目录当作成品刷写。在解压后的 kit 目录执行（`verify` 和 `prepare` 均不访问 USB、不写平板）：

```bash
cd "$HOME/y900-rootfs-kit"
python3 flash/arch/install-full.py verify
python3 flash/arch/install-full.py prepare --output "$HOME/y900-new.img"
```

- `prepare` 展开压缩的 32 GiB ext4，生成新的文件系统 UUID，按清单逐件校验镜像内 firmware，并通过 `e2fsck -fn` 后才创建输出。输出路径必须尚不存在。
- 旧版/自定义基础 kit 若仍需从自有 stock `vendor/` 补注入，才传 `--vendor /path/to/vendor`（注入后成品含该设备来源固件，请勿上传）。
- `boot_b.img` 必须与根镜像来自同一次构建，校验清单同时覆盖两者。

## 4. 主机 EDL 刷写与人工门禁

`flash/arch/flash-full.py` 在 Linux 工作站执行，**只写 LUN0 的 `userdata` 与 LUN4 的 `boot_b`**。默认是只读计划；不写 GPT、`boot_a`、vbmeta 或其它分区，也不自动重启。

### 4.1 qdl-rs 补丁与获取

`flash/arch/qdl-rs-patches/0001-verified-gpt-and-bounded-reads.patch` 绑定上游 [`qualcomm/qdlrs`](https://github.com/qualcomm/qdlrs) commit `6f9d0e2435dae819e631b041377ae75073fcb633`，保留原命令并增加：

- `verify-gpt`：读取保护 MBR、primary GPT header + entry array、primary 声明的 backup LBA 处的 backup header + array；核对两端 header/array CRC32、互指 LBA、GUID/usable range/entry 几何、两份 array 一致性、分区范围与重叠；backup LBA 必须实际可读且 header 互相匹配，不额外依赖 UFS 容量 API。
- `dump-gpt -o DIR`：先完成上述校验，再以不覆盖方式保存两端原始 GPT 区块及 `GPT-BACKUP.txt`。
- `dump-prefix NAME --sectors N --output FILE`：流式读取命名分区开头 N 个 4K 扇区，不越过分区边界。
- `read-raw --start-sector N --sectors N --output FILE`：显式 raw 读取，上限 16384 sectors（64 MiB），不越过已验证 backup header。
- USB `--serial-no` 遍历设备列表；同一 serial 匹配多个 EDL 设备时拒绝执行。

`qdl-rs write PART FILE` 以 `ceil(file_len / sector_size)` 计算写入 sector 数并检查不超过 GPT 分区长度；安装器强制镜像大小为 4096 B 对齐，写后用 `dump-prefix` 只读回镜像长度做 SHA-256 校验，不会读回整块 `userdata`。

**方式 A（推荐，Linux `x86_64` 直接下载预编译 `qdl-rs`）**：无需安装 Rust 工具链。要求 Linux `x86_64` 且 **glibc ≥ 2.42**（如 Arch / CachyOS 等滚动发行版；若运行报 `GLIBC_2.42 not found`，请改用下方方式 B 自行编译）：

```bash
mkdir -p "$HOME/y900-tools" && cd "$HOME/y900-tools"
BASE=https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/download/y900-device-support-latest
curl -fLO "$BASE/SHA256SUMS"
curl -fLO "$BASE/qdl-rs-patched-linux-x86_64.tar.gz"
sha256sum --ignore-missing -c SHA256SUMS
tar -xzf qdl-rs-patched-linux-x86_64.tar.gz
"$HOME/y900-tools/qdl-rs" verify-gpt --help
```

解压后二进制位于 `$HOME/y900-tools/qdl-rs`（包内附 `BUILD-INFO.txt` 记录上游 commit、补丁 SHA-256、rustc 版本与 glibc 下限）。

**方式 B（从源码编译，适用于非 `x86_64` / 旧 glibc / 自行审计）**：先确保安装 `git`、`rustup`/Cargo、`rustfmt`、`clippy`、`pkg-config` 及 `libudev` 开发头文件（如 Arch 装 `rustup pkgconf systemd-libs`、Ubuntu 装 `pkg-config libudev-dev` 并执行 `rustup component add rustfmt clippy`；不装到系统目录）：

```bash
git clone https://github.com/qualcomm/qdlrs.git qdl-rs-work
git -C qdl-rs-work checkout 6f9d0e2435dae819e631b041377ae75073fcb633
TMPDIR=/tmp/y900-qdl-patch-tmp \
CARGO_TARGET_DIR=/tmp/y900-qdl-patch-cargo \
  bash flash/arch/build-qdl-rs-patched.sh --online ./qdl-rs-work
```

若工作站已预缓存 `Cargo.lock` 依赖，可去掉 `--online` 走离线可复现构建。脚本核对 source commit、应用 patch，并依次运行 fmt、release build、tests 和 warnings-as-errors clippy，产物位于 `$CARGO_TARGET_DIR/release/qdl-rs`。

### 4.2 人工门禁与调用接口

EDL Sahara/USB serial 只能定位唯一设备，不能自动证明机型、版本、槽位或解锁状态。执行者必须人工确认并通过参数声明：

- TB522FU，ZUI `2.5.10.076`
- 当前槽 B
- `fastboot getvar unlocked` 为 `yes`
- 只连接了一个目标 EDL 设备，且串号与实体平板对应

进入 9008 模式后，在 Linux 工作站查询 `<唯一 USB EDL serial>`（若未配置 `05c6:9008` udev 规则，下面和 `flash-full.py` 均需加 `sudo`）：

```bash
lsusb -d 05c6:9008 -v 2>/dev/null | awk '/iSerial/{print $3}'
# 或直接查看 sysfs：
for d in /sys/bus/usb/devices/*; do
  [ -f "$d/idVendor" ] && [ "$(cat "$d/idVendor")" = "05c6" ] && [ "$(cat "$d/idProduct")" = "9008" ] && cat "$d/serial"
done
```

写前脚本会读取并备份两个 LUN 的 GPT 与整块 `boot_b`，生成 `BACKUP-SHA256SUMS`（拒绝重用已有 `--backup-dir`），并以只读 ext4 superblock + `debugfs` 校验：

```text
TYPE=ext4, LABEL=arch, non-empty UUID
/etc/tb522fu/board   = lenovo-tb522fu
/etc/y900-arch-root  contains board=lenovo-tb522fu and root=arch
```

先运行只读计划（仍会与唯一 EDL 设备建立只读 qdl 会话并验证实际 GPT）：

```bash
python3 flash/arch/flash-full.py \
  --root-image "$HOME/y900-new.img" \
  --boot-image "$HOME/y900-rootfs-kit/boot_b.img" \
  --loader /path/to/TB522_xbl_s_devprg_ns.melf \
  --qdl /path/to/patched/qdl-rs \
  --serial '<唯一 USB EDL serial>' \
  --backup-dir /path/to/new-private-backup-dir \
  --attest-model TB522FU \
  --attest-firmware 2.5.10.076 \
  --attest-slot b \
  --attest-unlocked yes
```

确认计划、设备实体、两端 GPT 与备份位置后，写入需传入明确授权，并在本地交互终端输入 serial 和 `WRITE`：

```bash
python3 flash/arch/flash-full.py \
  --root-image "$HOME/y900-new.img" \
  --boot-image "$HOME/y900-rootfs-kit/boot_b.img" \
  --loader /path/to/TB522_xbl_s_devprg_ns.melf \
  --qdl /path/to/patched/qdl-rs \
  --serial '<唯一 USB EDL serial>' \
  --confirm-serial '<再次输入完全相同的 serial>' \
  --backup-dir /path/to/new-private-backup-dir \
  --attest-model TB522FU \
  --attest-firmware 2.5.10.076 \
  --attest-slot b \
  --attest-unlocked yes \
  --write \
  --authorize WRITE-TB522FU-USERDATA-AND-BOOT_B
```

也可直接用 `install-full.py flash --output /path/to/new.img -- ...`（把除 `--root-image`、`--boot-image` 外的参数放在 `--` 后）；不要把两条路径串起来重复生成同一输出。

事务顺序：再读 GPT 并核验与计划一致 → 备份并校验 GPT 两端与 `boot_b` → 写 `userdata` → 只读回 32 GiB 镜像对应长度并校验 SHA-256 → 仅在成功后写 `boot_b` → 只读回 boot 镜像长度并校验 SHA-256。`userdata` 读回失败时 `boot_b` 绝不写；任一失败均不重启并保留备份。

离线 mock 测试：`python3 -m pytest -q tests/full/test_flash.py`。

## 5. 首次启动、USB ACM 串口与桌面默认值

首次启动前请先接好 **USB ACM 串口控制台**（`1d6b:0104`，Linux 主机为 `/dev/ttyACM0`，115200 8N1；首启无 `usb0` 网卡）。在主机打开串口终端（Linux：`sudo tio /dev/ttyACM0` 或 `sudo screen /dev/ttyACM0 115200`；Windows：设备管理器查看 COM 口后用 PuTTY / Tera Term 以 115200 8N1 连接）。未连接串口时系统停留等待，不退化为共享口令、root shell 或自动登录。

首启服务（`y900-full-firstboot`）在启动桌面、NetworkManager 与 getty 前按序完成：

1. 生成 locale（`/etc/locale.gen` 启用 `en_US.UTF-8`、`zh_CN.UTF-8`）。
2. 动态验证根设备并扩展直接挂载的 `userdata` ext4（dm-crypt、LVM、overlayfs 或根设备身份不符会拒绝）。
3. 初始化每机 pacman keyring，并从 `/etc/pacman.d/keys/` 导入、本地签名 `dux-kidult226-pacman` 与 `y900-pacman` 两把仓库公钥（此时不联网、不跑 `pacman -Sy`）。
4. 通过单一可重开的 `/dev/ttyGS0` FD 引导创建管理员账号（串口断开后重连会重显当前提示）：
   - 账号名先写入 root-only `/var/lib/y900-firstboot/pending-user`，再创建锁定账号；断电/掉线重启后恢复同一 pending 用户，不会重复创建。
   - 密码输入关闭回显、两次一致、至少 12 个 UTF-8 字符（禁冒号），交由 PAM 校验；`root` 始终锁定，没有统一默认密码。
   - 只有用户配置、密码、桌面二进制（`/usr/bin/{niri,niri-session,dms,greetd,dms-greeter}`）与单元（`{dms,niri-rotate}.service`）检查、`greetd` 启用全部成功后才写 `complete` 标记并进入 `graphical.target`。独立的 `serial-getty` drop-in 同样等待 `complete` 标记，避免失败重试时抢占串口。
   - **首启完成后如何重启**：脚本不会自动重启。随后串口会出现登录提示，用刚才创建的账号和密码登录，执行 `sudo reboot`（或直接长按电源键 15 秒重启）即可进入 Dux 登录桌面。
   - **救援通道提示**：首启完成后 `serial-getty@ttyGS0`、`getty@tty1` 与 `sshd` 默认均关闭；若担心二次开机 `greetd` 异常需要远程救援，建议在首启登录串口后先按需 `sudo systemctl enable sshd.service`（或确认串口/tty 救援方案再重启）。
   - **`y900-rootfs-20270102` 已知权限小坑**：该首版镜像构建于 `y900-full-firstboot` 补齐用户组之前；首启创建用户后若无权访问 AON 相机或 `dma_heap`，请在登录后执行一次 `sudo usermod -aG video,render,input,audio "$USER"` 并重新登录（后续新构建的完整镜像已自动加入这些组并优先分配 UID `1001` 以兼容 Gaze）。

### 桌面默认值与安全边界

- 完整镜像在构建期移除 `alarm` 用户与 home，所有模板文件均为 `root:root` 且拒绝符号链接，安装至 `/etc/skel/.config/{niri,dms}`。
- 不预置 `dms/monitors.json`、`icc.json`、剪贴板历史、个人路径、MAC 或私钥样式数据；`settings.json` 中的硬件 `deviceName` 已剔除。`/home/USER` 在建号后通过固定目录 FD 与 `O_NOFOLLOW` 原子替换为新用户 home。
- `dms.service` 与 `niri-rotate.service` 在 `graphical-session.target.wants/` 启用；DMS `virtualKeyboard` 默认开启；`powerUsagePlugin` 仅在 root backend（`y900-bypass-bar` 与 `y900-charge`）实际安装时启用。
- 电源/音量/合盖按键使用 `dux-lenovo-extras` 公开提交 `7a976af9` 中按 SHA-256 核对的 6 个脚本与服务放入 `/etc/skel/.local/libexec/`（`tb522fu-media-key`、`tb522fu-power`）；浏览器快捷键使用 Firefox。截图组合键依赖的 `mark-shot` 未预装；`dux-camera` 暂不预装（配方已修好，待重新发布后纳入）。
- 电源策略由包自带的 `/etc/power-profiles-daemon.conf.d/90-y900-power.conf` 控制（2 W、55°C 启动、60°C 目标、ScxLavd 关闭）。
- **注意蓝牙地址**：公开 DTS 不写死 `local-bd-address`，首启后按 [TROUBLESHOOTING.md](TROUBLESHOOTING.md) / `ISSUE-5` 配置本机 `/etc/modprobe.d/90-tb522fu-bluetooth.conf`（0600）。

## 6. 首次联网更新与后续维护

首启完成并联网后，两个签名仓库已受 `TrustedOnly` 保护，直接执行：

```bash
sudo pacman -Sy
pacman -Qu          # 先查看待更新项
sudo pacman -Syu    # 确认事务后升级
```

- 后续日常软件与内核更新见 [UPDATE.md](UPDATE.md)；**Y900 平板绝不编译**。
- 已知问题与常见坑见 [TROUBLESHOOTING.md](TROUBLESHOOTING.md)。
- 旧的无 pacman 仓库 rootfs Release（`y900-rootfs-20270101`、`rootfs-base-20270102`、`rootfs-base-20261230`）已移除；仍运行旧镜像的设备按 [pacman/MIGRATION.md](pacman/MIGRATION.md) 迁移即可。
- 仍需在真实备用机完成：冷启动、首启账户恢复、触控/软键盘、网络、音频、休眠唤醒、包更新与回退验收。

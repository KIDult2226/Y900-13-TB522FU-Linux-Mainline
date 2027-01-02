# Y900 日常更新指南（软件 + 内核）

适用于**已经安装好 Arch Linux ARM64** 的 Lenovo Y900 13（TB522FU，覆盖 8+128 / 12+256 / 16+512 等全部 SKU）。

- **Y900 平板绝不编译**：只安装签名 pacman 源或 GitHub Release 中的预编译产物，不跑 `makepkg`、`yay` 源码构建或内核编译。
- **旧系统尚未切换签名源？** 先按中英双语 [pacman/MIGRATION.md](pacman/MIGRATION.md) 完成 `plan` → 信任公钥 → `apply` → `verify`，再回到本页。
- **全新刷机**请看 [FULL-ROOTFS.md](FULL-ROOTFS.md)。

## 1. 日常软件包更新（签名 pacman 双仓库）

新 rootfs（`y900-rootfs-20270102` 与 `rootfs-base-20270102-pacman` 起）以及迁移后的旧系统均使用两个强制签名源（`SigLevel = PackageRequired DatabaseRequired TrustedOnly`）：

- `[dux-aarch64]`：通用桌面与触控应用（8 包：`niri-dux-touch`、`dux-shell-touch`、`dux-files-touch`、`dux-qt-runtime-git`、`quickshell-git`、`dux-plugin-zones`、`dux-plugin-virtualkeyboard`、`dux-gallery`）
- `[y900-device]`：Y900 专用驱动、服务与扩展（18 包）

仓库设计、公钥指纹与签名策略见 [pacman/SIGNING.md](pacman/SIGNING.md)。日常更新：

```bash
sudo pacman -Sy
pacman -Qu                    # 先检查待更新项（留意 IgnorePkg 保护的包）
sudo pacman -Syu              # 确认无意外移除/替换后升级
```

按需安装桌面或设备包：

```bash
sudo pacman -S --needed niri-dux-touch dux-shell-touch dux-files-touch \
  dux-qt-runtime-git quickshell-git dux-plugin-zones dux-plugin-virtualkeyboard dux-gallery
sudo pacman -S --needed y900-porting-services y900-audio-firmware y900-dolby-dap \
  dux-camera y900-plymouth-theme
```

- AUR 源码包不要在平板编译；在 GitHub-hosted Action 或维护者工作站编好 `.pkg.tar.zst` 后再 `sudo pacman -U`。
- 若升级遇到 `.pacnew` 文件（如 `/etc/greetd/config.toml.pacnew`、`/etc/pacman.d/mirrorlist.pacnew`），**不要盲目覆盖现有配置**，人工对比后再合并或删除。
- 单一硬件基础 release [`y900-device-support-latest`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-latest) 保留作首装基础资产、直装与回退（见 [REPRODUCE.md 2.9.0](REPRODUCE.md#290-公开硬件服务包安装首选-y900-device-签名源release-直装作回退)）。
- 仅开发者参考机可选保留私有 `[y900-local]`（`/srv/y900-local-repo`），公开设备不需要。

## 2. 内核与驱动配套自更新（`self-update.sh`）

**目的**：平板联网时直接从 [`KIDult2226/linux` Releases](https://github.com/KIDult2226/linux/releases) 安装最新内核、DTB、模块、手写笔/ath12k/内存用户态模板、`boot_b` 与 companion 资产。脚本**自动挑选最新且资产完整的非草稿 release**（不依赖易漏资产的 `releases/latest`）；日期/版本 tag 和 userspace 文件名会随发布变化，不要写死。

| 资产（模式；实际名以 `--plan` 为准） | 用途 |
|---|---|
| `boot_b-*.img` | 96 MiB portable `boot_b`（全 SKU 通用） |
| `Image`、`modules.tar.gz`、`sm8750-lenovo-y900-acm.dtb` | 新内核、模块树（含 `tb522fu_pen_charger.ko`/`nt36536_ts.ko`）、DTB |
| `y900-*userspace-*.tar.gz` | 手写笔 udev/UPower、`pen-charge-status`、ath12k WoWLAN 配置、自适应 `y900-zram-setup`/sysctl、`droidloom-memory-pressure` |
| companion 资产：`activate`、`activate.template`、`install-npu-bundle.sh`、`cdsp-session.sh`、`fw.sha256`、`tb522fu-cdsp-enable.ko/.note`、`activate-iris.sh`、`tb522fu-{iris,camera}-loom10.service`、`tb522fu-aon-cam.service`、`70-tb522fu-aon-cam.rules`、`tb522fu-gaze-awake`、`y900-pm3-{read-pon,pon.service}` | NPU bundle、IRIS 激活、相机/AON 服务与 udev、PM3 诊断 helper |
| `SHA256SUMS` | 所有资产校验 |

> 网络受限时可设 `Y900_UPDATE_API=<url>` 与 `Y900_UPDATE_BASE=<url>` 指向本地/代理镜像（JSON 结构同 GitHub Releases API），无需改脚本。`self-update.sh` **只写 `boot_b`，不写 `boot_a`**（详见 [TROUBLESHOOTING.md](TROUBLESHOOTING.md)）。

### 2.1 一键脚本（推荐，板端 root）

```bash
command -v git >/dev/null || sudo pacman -S --needed git
rm -rf /tmp/y900-porting
git clone https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline.git /tmp/y900-porting
cd /tmp/y900-porting
sudo bash flash/arch/board/self-update.sh --plan   # 只预览将选中的 release 与资产
sudo bash flash/arch/board/self-update.sh          # 校验、备份、安装 companion 与内核、回读核验；默认不自动重启
# 确认输出 SELF-UPDATE STAGED AND VERIFIED 后：
sudo reboot
# 一次完成并重启：sudo bash flash/arch/board/self-update.sh --reboot
# 固定历史版本：sudo RELEASE_TAG=<release-tag> bash flash/arch/board/self-update.sh --plan
# 内核已匹配、只补/更新 companion：sudo bash flash/arch/board/self-update.sh --companions-only
```

脚本流程：解析 Release API 并选出最新完整 release → 下载并校验 `SHA256SUMS` → 备份当前 `boot_b`/`Image`/DTB/旧模块/userspace/companion 到 `/var/lib/tb522fu/self-update-<release-tag>/` → 从 `modules.tar.gz` 识别内核 release 并 `depmod -a` → 安装模块/DTB/Image/userspace → 生成并校验 NPU bundle、安装 IRIS/相机/AON/PM3 helper 与服务 → 写 `boot_b` 并逐字节回读 SHA-256 → 输出 `SELF-UPDATE STAGED AND VERIFIED` 并写入 `$BK/INSTALLED`。

> **自更新后补齐公开硬件包（旧 rootfs 或重装环境）**：`self-update.sh` 只更新内核/companion/userspace，不会自动装 `y900-porting-services`、`y900-fd-3a`、`dux-camera`、`braun`、`power-profiles-daemon`、`y900-dolby-dap`、`dux-greeter-git` 或 NPU runtime。已启用签名源的系统直接用第 1 节 `[y900-device]` 的 `pacman -S --needed ...` 补齐；尚未迁移或需补 `y900-npu-runtime.tar.zst` / `droidloom-*` 的旧设备见 [REPRODUCE.md 2.9.0](REPRODUCE.md#290-公开硬件服务包安装首选-y900-device-签名源release-直装作回退)。

### 2.2 手动等价步骤（仅无法跑脚本时参考）

> 务必同时装 companion。**任何 root 解包必须带 `--no-same-owner --no-overwrite-dir`**，禁止归档 uid/gid 覆盖 `/`、`/usr`、`/etc`（历史上普通用户打包的 tar 曾导致 DroidLoom 拒绝启动）。进入新内核后建议补跑 `sudo RELEASE_TAG="$TAG" bash flash/arch/board/self-update.sh --companions-only`。

```bash
TAG=<release-tag>
BOOT_IMG=<boot_b-asset-name>
USERSPACE=<y900-userspace-asset-name>
REPO=KIDult2226/linux
BASE="https://github.com/$REPO/releases/download/$TAG"
BK="/var/lib/tb522fu/self-update-$TAG"
WORK="/tmp/y900-self-update-$TAG"
sudo install -d -m700 "$BK"
mkdir -p "$WORK" && cd "$WORK"
curl -fLO "$BASE/SHA256SUMS"
for f in Image modules.tar.gz sm8750-lenovo-y900-acm.dtb "$BOOT_IMG" "$USERSPACE"; do
  curl -fLO "$BASE/$f"
done
for f in Image modules.tar.gz sm8750-lenovo-y900-acm.dtb "$BOOT_IMG" "$USERSPACE"; do
  esc=${f//./\\.}
  grep -Eq "  (\\./)?${esc}\$" SHA256SUMS || { echo "missing checksum: $f"; exit 1; }
done
sha256sum --strict --check <(for f in Image modules.tar.gz sm8750-lenovo-y900-acm.dtb "$BOOT_IMG" "$USERSPACE"; do
  esc=${f//./\\.}; grep -E "  (\\./)?${esc}\$" SHA256SUMS
done)

[ -f "$BK/boot_b.old.img" ] || sudo dd if=/dev/disk/by-partlabel/boot_b of="$BK/boot_b.old.img" bs=4M iflag=direct status=none
sudo cp -a /boot/Image "$BK/Image.old"
sudo cp -a /boot/dtbs/qcom/sm8750-lenovo-y900-acm.dtb "$BK/dtb.old"
sudo tar -czf "$BK/modules-old.tar.gz" -C / "usr/lib/modules/$(uname -r)" 2>/dev/null || true

KREL=$(tar -tzf modules.tar.gz | awk -F/ '{i=($1=="."?2:1)} krel=="" && $i=="usr" && $(i+1)=="lib" && $(i+2)=="modules" && $(i+3)!="" {krel=$(i+3)} END{print krel}')
[[ -n $KREL ]] || { echo 'cannot determine kernel release'; exit 1; }
sudo tar --no-same-owner --no-overwrite-dir -xzf modules.tar.gz -C /
sudo depmod -a "$KREL"
sudo install -Dm644 sm8750-lenovo-y900-acm.dtb /boot/dtbs/qcom/sm8750-lenovo-y900-acm.dtb
sudo install -m644 Image /boot/Image
sudo tar --no-same-owner --no-overwrite-dir -xzf "$USERSPACE" -C /
sudo rm -f /etc/udev/hwdb.d/61-y900-nvt-pen.hwdb
sudo systemd-hwdb update
sudo udevadm control --reload-rules
sudo systemctl daemon-reload
sudo systemctl enable zram-swap.service
sudo systemctl try-restart droidloom-memory-pressure.service 2>/dev/null || true

sudo dd if="$BOOT_IMG" of=/dev/disk/by-partlabel/boot_b bs=4M oflag=direct conv=fsync status=none
sudo dd if=/dev/disk/by-partlabel/boot_b bs=4M iflag=direct status=none | sha256sum
sha256sum "$BOOT_IMG"
sudo reboot
```

### 2.3 重启后验收与回退

```bash
uname -a
modinfo tb522fu_pen_charger | grep -E 'alias|parm|vermagic'
cat /sys/module/tb522fu_pen_charger/parameters/*
cat /sys/class/power_supply/tb522fu_stylus/{present,capacity,status,model_name} 2>/dev/null || true
pen-charge-status
upower -e | grep -i stylus || true
grep -A16 NVTCapacitivePen /proc/bus/input/devices || true   # ABS_X/Y res≈140, TILT res=57
grep -iE 'tb522fu|pen|hall|cps' /proc/interrupts | head -20 || true
dmesg | grep -iE 'tb522fu|pen_charger|cps8601|och1909' | tail -80
zramctl; free -h; sysctl vm.min_free_kbytes vm.swappiness vm.page-cluster
systemctl status zram-swap.service droidloom-memory-pressure.service --no-pager
systemctl --failed --no-legend
```

回退（失败时先恢复旧 `boot_b`；不要反复覆盖）：

```bash
TAG=<release-tag>
BK="/var/lib/tb522fu/self-update-$TAG"
sudo dd if="$BK/boot_b.old.img" of=/dev/disk/by-partlabel/boot_b bs=4M oflag=direct conv=fsync status=none
sudo dd if=/dev/disk/by-partlabel/boot_b bs=4M iflag=direct status=none | sha256sum
sudo reboot
```

旧模块/DTB/Image/userspace/companion 备份在 `$BK/modules-old.tar.gz`、`Image.old`、`sm8750-lenovo-y900-acm.dtb.old`、`userspace-old.tar.gz`、`companions-old.tar.gz`，记录见 `$BK/INSTALLED`。若 companion/NPU 也需回退，从 `companions-old.tar.gz` 恢复并 `systemctl daemon-reload`。

## 3. 给板端会话的自更新请求模板

直接把下面整段发给已经连上 Y900（联网）的 agent 会话即可（可追加“同时安装最新公开设备支持包 / 执行 `pacman -Syu`”）：

```text
请在本机（Lenovo Y900 TB522FU，Arch Linux ARM64，联网）执行 y900-porting 仓库
docs/UPDATE.md 的板端自更新流程；不要编译内核，也不要写死日期 tag/资产名：

1. 核对 uname -m=aarch64、/etc/tb522fu/board=lenovo-tb522fu、当前 uname -r 和磁盘空间；
2. 克隆或更新 https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline.git 到 /tmp/y900-porting；
3. 先跑 sudo bash flash/arch/board/self-update.sh --plan，记录自动选中的 release tag、
   boot_b-*.img、y900-*userspace-*.tar.gz 与 companion 资产（仅在用户指定时传 RELEASE_TAG=<tag>）；
4. 确认后跑 sudo bash flash/arch/board/self-update.sh：校验 SHA256SUMS、备份旧
   boot_b/Image/DTB/模块/userspace/companion、安装新内核与 companion/NPU bundle、回读校验 boot_b；
5. 输出 SELF-UPDATE STAGED AND VERIFIED 后重启（或直接加 --reboot）；
6. 若用户要求同时更新系统/桌面/设备包，按 docs/UPDATE.md 第 1 节查看 pacman -Qu 并执行 sudo pacman -Syu；
7. 重启后核对 uname -a、modinfo tb522fu_pen_charger、tb522fu_stylus/UPower、pen-charge-status、
   NVTCapacitivePen 分辨率(140/57)、camera/IRIS/AON/NPU services、zramctl/free/内存压力服务、
   systemctl --failed、dmesg，回报实际 tag、资产名和验证结果；失败按 docs/UPDATE.md 回退。
```

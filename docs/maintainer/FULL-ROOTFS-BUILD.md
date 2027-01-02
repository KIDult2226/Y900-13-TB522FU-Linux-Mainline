# 维护者手册：完整 rootfs 镜像构建流水线

[返回 Hub](../../README.md) · [用户首装指南](../FULL-ROOTFS.md) · [构建与发布总览](BUILD-AND-RELEASE.md)

面向维护者，汇总完整 rootfs 镜像（`y900-full-rootfs` 私有仓库 `rootfs-full.yml` 与本仓库 `scripts/full/`）的内部实现：内核离线 staging、构建隐私门禁、包 staging、config delta 与参考机包清单采集。

---

## 1. 整体流程与正式入口

- 正式完整 rootfs 在私有 `KIDult2226/y900-full-rootfs` 仓库的原生 ARM64 `rootfs-full.yml` 工作流运行，调用 `scripts/full/build-exact.sh` 在经 GPG 验证的 ALARM 容器空目录中安装冻结的 **1,062 个精确软件包**（含 PPD `0.30-18`、Plymouth `1.4.0-1`、DroidLoom v75 与 7 个静态 WowType 模型），叠加匹配内核 release 的完整模块/固件/校准并生成 32 GiB ext4 kit；经草稿回验后转为公开 Release（见 [最新完整 rootfs (`releases/latest`)](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/latest)）。
- 完整镜像与基础镜像（`rootfs-base.yml`）均预置强制签名 `[dux-aarch64]` + `[y900-device]` 管理块、镜像文件与 `/etc/pacman.d/keys/` 公钥；完整镜像在 `y900-full-firstboot` 内完成 keyring 初始化与本地签名，基础镜像由 `y900-pacman-repos-firstboot.service` 完成。
- **不要用基础流程（`make-rootfs.sh`）重设完整版的口令**。完整版构建在 `configure.sh` 后校验 `power-mode.txt`、`ppd.json`、`packages.json`、`kernel.json`、`packages.txt` 与 `revision.txt`。
- 本地离线验证：`fakeroot python3 -m pytest -q tests/full`；控制台 PTY 校验：`python3 -m unittest discover -s tests/full -p 'test_configure.py' -k console_pty -v`。
- `scripts/full/kit.sh` 会自动打包 `docs/FULL-*.md` 进入分发 kit（当前对应唯一顶层文件 `docs/FULL-ROOTFS.md`）。

---

## 2. 全量内核离线准备与构建隐私门禁

`scripts/full/stage_kernel.py` 在普通 Linux 主机下载并校验完整的 `KIDult2226/linux` portable release，**不访问设备、不写分区、不重启**。

```bash
python3 scripts/full/stage_kernel.py --output /tmp/y900-kernel-stage
python3 scripts/full/stage_kernel.py --output /tmp/y900-kernel-stage --kernel-tag <release-tag>
python3 scripts/full/stage_kernel.py --output /tmp/y900-kernel-stage --kernel-tag <release-tag> --offline
```

- 默认选择最新非草稿且资产完整的 release（含 prerelease），缓存于 `~/.cache/y900-porting/full-kernel`（可用 `--cache DIR` 覆盖）。
- 强制校验：`SHA256SUMS`、`boot_b.img` 恰为 96 MiB、Android boot v4 内嵌 `Image` + gzip CPIO initramfs、`portable` root-id、initramfs 内 modules tar 与 release `modules.tar.gz` 一致；必须保留 5 个 Q6APM/PRM 模块、手写笔充电模块与 camera/AON/CDSP/gaze/IRIS/rear-capture/SD/VI companion 模块。
- `kernel-finalize.sh` 在合并后门禁检查 **22 个 runtime-only module paths**（`scripts/full/runtime-modules-required.txt`），漏任一文件即中止：

```bash
sudo bash scripts/full/kernel-finalize.sh /path/to/rootfs <kernel-release>
```

- 隐私扫描：不落盘解包扫描 gzip/zstd tar 成员、ELF/boot 中的私钥/token、`/home/<user>` 路径及非中性 builder `user@host`（仅接受 `y900@y900-build`；显式放行需传 `--allow-build-identity`）。
- 20 个 `cdsp*` 从本仓库 `firmware/npu/` 复制并与 `fw.sha256` 逐项核对；相机 ICP 固件保留在 `/var/lib/tb522fu/kernel-stage/<tag>/` 不盲解入 overlay。同路径仅允许字节完全相同的重叠。

### 内核构建环境包装器（隐私防护）

```bash
bash scripts/full/kernel-build-env.sh \
  --source /path/to/KIDult2226/linux \
  --output /path/to/new-build-output \
  [--work /path/to/new-work-dir]
python3 scripts/full/kernel-check.py --output <build-output> \
  --forbid-prefix /path/to/source --forbid-prefix /path/to/work --forbid-prefix "$HOME"
```

- wrapper 从 git 索引复制已跟踪文件到全新 work 树，设置 `KBUILD_BUILD_USER=y900`、`KBUILD_BUILD_HOST=y900-build`、C file/debug/macro prefix-map、Rust `--remap-path-scope=all` 与隔离 `TMPDIR`，调用 `y900/build-kernel.sh` 后自动运行 `kernel-check.py`。
- 离线测试：`python3 -m unittest discover -s tests/full -p 'test_stage_kernel.py' -v`。

---

## 3. 公共 pacman 包 staging（legacy 选择性构建）

`scripts/full/stage_packages.py`（配合旧 `build.sh`）在 Ubuntu runner 从桌面与设备支持 release 下载校验预编译包并输出 `packages.txt` + `sources.json`；**正式完整 rootfs 已改用 `build-exact.sh` 冻结输入**。

```bash
export TMPDIR="$(mktemp -d)"
python3 scripts/full/stage_packages.py --output "$TMPDIR/packages-live" \
  [--desktop-tag desktop-...] [--support-tag y900-device-support-...]
```

- 校验 `SHA256SUMS`、GitHub asset digest、包后缀 `aarch64`/`any`、成员路径安全、唯一 `.PKGINFO` 与相互 `conflicts`。外部依赖留给 ALARM 官方仓库解决（非完整离线依赖闭包）。
- 注意 `tb522fu-desktop-policy` 声明严格 soname ABI 依赖，若目标 ALARM 仓库版本不匹配会阻塞事务，禁止用 `--nodeps` 绕过。
- 离线测试：`python3 -m pytest -q tests/full/test_stage_packages.py`。

---

## 4. 离线 config-delta 与模块保留

`scripts/full/config-delta/apply-config-delta.py` 为手动离线配置增量工具，不在 build 脚本中强制自动运行；只对含 `/etc/y900-arch-root` 且具备 `tb522fu_sd.ko`、`tb522fu-keyboard-light.service` 的 rootfs 操作，只新增三份 unit/drop-in、两个 wants 链接与可选 pacman 策略项，遇差异即停。

```bash
python3 scripts/full/config-delta/apply-config-delta.py --rootfs "$root" --check
python3 scripts/full/config-delta/apply-config-delta.py --rootfs "$root" --apply
python3 scripts/full/config-delta/apply-config-delta.py --rootfs "$root" --verify
```

- 默认**不修改** pacman sandbox；仅当确认目标 staged 内核未启用 Landlock 时，才在三条命令同时追加 `--target-kernel-no-landlock`。
- `stage_kernel.py` 提取测试锁定保留 5 个音频模块：`snd-q6apm.ko`、`q6apm-dai.ko`、`q6apm-lpass-dais.ko`、`q6prm.ko`、`q6prm-clocks.ko`。
- `configure.sh` 以防符号链接、同目录 root-owned mode `0440` 原子替换方式安装 sudoers 并 `visudo -c`。
- 离线测试：`python3 -m pytest -q distribution/test_y900_full_release.py tests/full`。

---

## 5. 参考机包清单采集与比对（`reference.py`）

`scripts/full/reference.py` 只读取 `pacman -Q`/`-Qqe`、启用源索引与 `.service` 单元名（不读 home/配置/日志；默认输出权限 `0700`/`0600` 位于 `$XDG_STATE_HOME/y900-porting/reference-inventory.json`）：

```bash
# 参考 Y900 上只读采集
python3 scripts/full/reference.py collect --output "$HOME/.local/state/y900-reference.json"
# 构建主机离线对比
python3 scripts/full/reference.py compare reference-inventory.json built-pacman-Q.txt
# 筛选精确匹配官方源的候选包（仅审阅，不自动安装）
python3 scripts/full/reference.py candidates reference-inventory.json --output official-candidates.txt
```

- 仅在启用源中找到**同版本且唯一**匹配时标 `matched`；不确定来源及 `[dux-aarch64]`/`[dux-x86_64]`/`[y900-device]`/`[y900-local]` 包不进入官方候选清单。
- 审核新增包后再写入 `scripts/full/desktop-packages.txt`（注释独占一行）；首启依赖列于 `session-packages.txt`。
- 离线测试：`python3 -m unittest discover -s tests/full -p 'test_reference.py' -v`。

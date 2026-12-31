# 全量内核离线准备

`scripts/full/stage_kernel.py` 在普通 Linux 主机下载并校验完整的 `KIDult2226/linux` portable release，生成可用于 rootfs 组装的目录；**不访问设备、不写分区、不重启**。仅有 `kernel/exact` 之类精简模块集合不满足交付条件。完整 `modules.tar.gz` 必须至少保留只读 TB522FU 实机清单中的五个 Q6APM/PRM 模块、手写笔充电模块及 camera/AON/CDSP/gaze/IRIS/rear-capture/SD/VI companion modules；stager 缺任一项即失败。`kernel-finalize.sh` 在完整 kernel+package overlay 合并后还门禁检查 22 个 runtime-only module paths（清单 `scripts/full/runtime-modules-required.txt`）；漏任一文件即拒绝完成 rootfs。实机当前内核为 `7.4.0-rc7-tb522fu-loom10`，验证时记录其 module tree/`vermagic`，但不把运行中的模块直接冒充新 release 产物。

```bash
python3 scripts/full/stage_kernel.py --output /tmp/y900-kernel-stage
# 固定版本：
python3 scripts/full/stage_kernel.py --output /tmp/y900-kernel-stage --kernel-tag <release-tag>
# 完全离线：先联网运行一次，再用同 tag 和原缓存：
python3 scripts/full/stage_kernel.py --output /tmp/y900-kernel-stage --kernel-tag <release-tag> --offline
```

默认 API 只读 GET GitHub Releases API。自动选择最新非草稿、资产完整的 release（含 prerelease，与 `self-update.sh` 的完整性策略一致）；固定 tag 不存在或资产缺失即失败。默认缓存是 `~/.cache/y900-porting/full-kernel`，可用 `--cache DIR` 改变。校验先取发行物 `SHA256SUMS`，对每个下载/缓存资产逐项比对；`boot_b.img` 必须恰为 96 MiB。工具还核对 Android boot v4 内嵌 `Image`、kernel 内嵌的 gzip CPIO initramfs、`portable` root-id 以及 initramfs 内 modules tar 与 release `modules.tar.gz` 完全相同。它会在不解包写盘的前提下扫描 gzip/zstd tar 成员，也检查 ELF/boot 数据中的私钥/token 标记、`/home/<user>` 路径和 Linux 内核 builder `user@host` 字符串；发现时默认拒绝产出。只有明确接受公开 builder identity/path 泄露时才传 `--allow-build-identity`，审计结果会写入 `sources.json`。`sources.json` 记录仓库、tag、资产名、原始 sha256/尺寸、内核 release。

## 输出与 rootfs 合并

- `boot_b.img`：portable 镜像，仅作为产物交接；本脚本不会写入它对应的设备分区。
- `overlay/`：可由用户以 root:root 合并到目标 rootfs。包含 `/boot/Image`、DTB、经安全校验解开的模块树、userspace tar 中的普通文件，以及 NPU/IRIS/相机/AON/PM3 companion。归档中的绝对路径、`..`、符号链接、硬链接、设备节点等均拒绝。
- `sources.json`：可追溯清单，不含账号、设备身份、凭据或私钥。

NPU/CDSP 固件不在该 Linux kernel release 的下载资产里。stager 会从当前公开仓库 checkout 的 `firmware/npu/` 复制 20 个 `cdsp*` 文件，并逐项与所选 release 的 `fw.sha256` 比对；缺文件或哈希不符会失败。因此 staging 主机必须使用包含该目录的仓库 checkout。该目录 README 标注这些是机型级公开固件副本，不含逐机序列号/用户数据。完整 rootfs build 另从 `firmware/device-inputs/` 核验并加入 Wi-Fi/BT/ADSP/GPU/VPU/touch 固件、SSC runtime/static config、31 项 factory sensor-calibration records，以及清除已知 serial 字段的三摄 EEPROM/OTP 快照。相机运行时仍从 NVMEM 读取 AWB/AF/LSC/PDAF；包内快照保留其余未知/潜在缺陷校准区。`kernel/boot-ready` 尚未接入本 integration tree，候选不得据此宣称最终 kernel/boot package 已完成。

将 overlay 叠加到已经安装基础包的 ARM rootfs 后，在 Linux 主机执行：

```bash
sudo bash scripts/full/kernel-finalize.sh /path/to/rootfs <kernel-release>
```

该脚本只在指定 rootfs 运行 `depmod -b`、按 unit 自带的 `[Install]` target 写 systemd wants 链接（AON→multi-user，camera/IRIS→graphical）；若目标 ARM rootfs 已有 bash/sha256sum，则进入该 rootfs 的 chroot 调用 release 自带 NPU bundle installer。没有触碰主机 systemd，也不要求在平板编译。它不启用 PM3 unit（该服务是按需诊断）。

## companion 与冲突边界

NPU bundle 的内核模块、安装器、激活模板、脚本与哈希清单按同一 release 配套。20 个公开 CDSP 文件随 overlay 落在 `/usr/lib/firmware/qcom/sm8750/lenovo/tb522fu/`。相机 ICP 固件资产（若 release 有）保留在 `/var/lib/tb522fu/kernel-stage/<tag>/`，**不会解包到 overlay**；需要时应单独核查其成员白名单后安装。Stager 会对 kernel overlay 与仓库中基础 overlay/包树的同路径文件做哈希冲突检查；仅允许字节完全相同的重叠，任何不同内容都会中止，碰撞清单记入 `sources.json`。

输出 overlay 可能与既有 rootfs 包管理器拥有的 `/boot/Image`、DTB、模块、服务或配置重叠。它是 rootfs 初建/明确替换内核时的导入层，不是 pacman 安装包；若用于已有系统，不要直接覆盖，应先检查 `pacman -Qo`/包文件清单，并走 release `self-update.sh` 的备份更新路径。脚本只要求输出目录为空，避免误覆盖旧 staging。

新构建产物只有精确的 `y900@y900-build` builder 字符串会被 stager 接受；其他 `user@host` 仍触发隐私门，旧公开 release 也仍会被拒绝。

## 内核构建隐私根因与构建环境

便携内核 release 的真实构建入口是 `KIDult2226/linux` 的 `y900/build-kernel.sh`（GitHub-hosted 工作流 `.github/workflows/loom10-build.yml` 的 “Build kernel, modules and companions” 步骤直接执行它）。之前公开 release 的 `Image` 和模块带有个人 builder `user@host`、`/home/<user>/.rustup/...` 及私有工作目录前缀；这些来自未固定/继承的 `KBUILD_BUILD_USER/HOST`、C/Rust 编译路径未重映射、camera OOT 模块覆盖 `KCFLAGS`、音频临时目录与 Rust sysroot。它们不是私钥，但会暴露构建账户、主机名和目录结构。

在主机侧优先使用：

```bash
bash scripts/full/kernel-build-env.sh \
  --source /path/to/KIDult2226/linux \
  --output /path/to/new-build-output \
  [--work /path/to/new-work-dir]
```

wrapper 只从源的 git 索引复制**已跟踪文件当前内容**到全新 work 树，忽略源树中未跟踪的旧对象/产物，也不修改源工作树；work 必须不存在，output 必须不存在或为空。然后将 `KBUILD_BUILD_USER=y900`、`KBUILD_BUILD_HOST=y900-build`、固定版本号、C 的 file/debug/macro prefix-map、Rust 的 `--remap-path-scope=all` 路径映射和隔离的 `TMPDIR` 传给 `y900/build-kernel.sh`。wrapper 会在新快照里实际调用该构建入口；没有 dry-run 模式，本次没有执行真实编译。

真实入口 `y900/build-kernel.sh` 同步做了最小防护：固定中性 builder、映射源码/临时/Rust sysroot/cargo 路径、所有临时文件收敛到单次 `RUN_TMP` 并退出清理、camera OOT 模块追加而非覆盖 `KCFLAGS`，且复制到输出的 `.config` 把 `INITRAMFS_SOURCE` 写成中性的 `/y900-build/initramfs.cpio.gz`。这样直接运行入口的 GitHub-hosted 构建也不再依赖 wrapper 才能获得这些默认值。wrapper 在构建后自动运行：

```bash
python3 scripts/full/kernel-check.py --output <build-output> \
  --forbid-prefix /path/to/source --forbid-prefix /path/to/work --forbid-prefix "$HOME"
```

检查器只读扫描产物（含 gzip/zstd tar 成员、不落盘解包），拒绝非中性 builder、私钥/token 标记、非通用 `/home/<user>`、调用方指定的本地路径前缀、输出中的非普通文件/不安全归档成员，并要求至少找到中性 builder 字符串；发现即非零退出。wrapper 报告的 JSON 在 work 中，不写进发布输出。

覆盖边界：以上只改变新构建行为和检查；不修补旧二进制/旧 release，不关闭 stager 隐私门，不需要发布/CI/设备。尚需真实构建后验证：LLVM/LTO/BTF/kallsyms/链接器或工具链其它内置字符串、Rust bindgen/cargo 是否还有自定义缓存路径、C 预处理器遇到调用方额外输入的绝对路径、以及上游链接与最终镜像功能。`KBUILD_BUILD_TIMESTAMP`、camera 编译时间和未定义的 bespoke 工具链不保证逐字节可复现；该 wrapper 隔离的是源树缓存/临时文件，不是完整可重现构建系统。wrapper 复制已跟踪工作树内容（包括有意但未提交的改动），发布前仍应先确认提交来源与哈希。

测试：`python3 -m unittest discover -s tests/full -p 'test_stage_kernel.py' -v`。测试仅使用合成归档和假构建脚本，不运行内核编译、不读取或写入设备。

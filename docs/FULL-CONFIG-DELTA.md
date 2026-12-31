# Full-rootfs 配置增量与音频/模块保留

## 目的与边界

`config-delta/apply-config-delta.py` 是 first-stage 离线配置增量工具。它不构建内核或镜像，不访问设备，也不会自动修改 build 流程。rootfs 组负责最终接入时点、ARM64 CI、sanitizer/firstboot 与 staging 验收。

工具只对带 `/etc/y900-arch-root` TB522FU 标记的离线 rootfs 操作；要求目标 root 内已有实际 `tb522fu_sd.ko` 与包提供的 `tb522fu-keyboard-light.service`。只增加三份已审查 unit/drop-in、两个 systemd wants links，以及可选 Pacman 策略项；遇到不同的现有文件或链接即停止，不覆盖。

## 建议接入位置

当前 `scripts/full/build.sh` 的顺序是：导入 kernel overlay、`kernel-finalize.sh`、`configure.sh`、helpers/service setup，随后做 systemd enablement、sanitizer audit、ext4 image creation。由 rootfs 组评估后，可在 `configure.sh` 和 `scripts/full/audit.py` 之间对 `$root` 执行：

```bash
python3 scripts/full/config-delta/apply-config-delta.py --rootfs "$root" --check
python3 scripts/full/config-delta/apply-config-delta.py --rootfs "$root" --apply
python3 scripts/full/config-delta/apply-config-delta.py --rootfs "$root" --verify
```

以上默认**不修改** `/etc/pacman.conf` sandbox policy。只有 rootfs/kernel 组检查实际 staged target kernel config、确认 Landlock 未启用后，才在 `--check`、`--apply`、`--verify` 三条命令上都额外传 `--target-kernel-no-landlock`；未确认或启用 Landlock 时绝不添加 `DisableSandbox`。若目标配置与模板冲突，先人工 review，不绕过拒绝。

工具不会读取/写入账户库、fstab、hosts/resolv、boot、kernel/module 内容、凭据、用户 home、DroidLoom 或设备校准。不要把应用器改成从某台已运行设备复制 `/etc`。

## 扬声器数据与内核模块

- `scripts/full/public-packages.json` 继续选择公开的 `y900-audio-firmware`。该 package 保持当前经实机校准的 TB522FU speaker topology（bc25、1.0.0-10）和原有音频路由行为；本次不改 PKGBUILD、已校验 payload、参数或安装配置。
- config-delta 本身不写 calibration；rootfs input builder 另以固定 SHA-256 引入路径审查过的 31 项实机 factory sensor-calibration records 与脱敏三摄 EEPROM/OTP 快照（只清除已识别的 OV13B10 serial field）。gyro runtime learning state 与日志不混入校准输入；不新增静音步骤或阈值。
- `scripts/full/stage_kernel.py` 对已核验 `modules.tar.gz` 运行通用安全提取；现有代码没有按 Q6APM/PRM 名称过滤 kernel modules。fixture test 锁定五个路径在此提取过程可原样保留：`snd-q6apm.ko`、`q6apm-dai.ko`、`q6apm-lpass-dais.ko`、`q6prm.ko`、`q6prm-clocks.ko`。
- 这个 fixture 只验证本仓库的 staging extractor 不丢弃文件，**不证明任何候选 kernel release 含有这五个模块**。kernel/rootfs 组必须在实际最终 release archive/staging 上核验；缺模块 kernel 候选不进入 rootfs kit。该实物/内核核验独立进行，不阻塞本地代码整合。

## sudoers 与首次启动安全

`configure.sh` 对 marked offline rootfs 安装 `%wheel ALL=(ALL:ALL) ALL`：先拒绝 symlink 的 rootfs 路径组件，再用同目录 root-owned 暂存文件 mode `0440` rename 替换目标，随后 `visudo -c`。fakeroot 下不把宿主 backing-file owner/mode 当真实权限证据；独立 user-namespace test 检查安装过程中的 UID/GID、0440 和 `visudo`。此阶段不执行真实 sudoers 修改到主机，也不创建/启动平板用户。

## 测试

测试使用合成 rootfs/归档，只在临时目录读写：

```bash
TMPDIR="${TMPDIR:-/tmp}" \
  python3 -m pytest -q distribution/test_y900_full_release.py tests/full
```

此命令是主机 fixture/static 验证，不等于 ARM64 workflow、最终 staging、首启或硬件通过。结果以当前集成分支实际输出为准。

# 主机 EDL 首装写入器

`flash/arch/flash-full.py` 在 Linux 工作站执行，只写 LUN0 的 `userdata` 与 LUN4 的 `boot_b`。默认是只读计划；不写 GPT、`boot_a`、vbmeta 或其它分区，也不自动重启。

## qdl-rs 补丁与 GPT 门禁

`flash/arch/qdl-rs-patches/0001-verified-gpt-and-bounded-reads.patch` 绑定 qdl-rs commit `6f9d0e2435dae819e631b041377ae75073fcb633`。它保留原 qdl-rs 命令，增加：

- `verify-gpt`：读取保护 MBR、primary GPT header + entry array、primary 声明的 backup LBA 处的 backup header + array；核对两端 header CRC32 和 array CRC32、互指 LBA、GUID/usable range/entry 几何、两份 array 一致性、分区范围与重叠。backup LBA 必须实际可读且 header 互相匹配，不额外依赖 UFS 容量 API。
- `dump-gpt -o DIR`：先完成上述校验，再以不覆盖方式保存两端原始 GPT 区块及 `GPT-BACKUP.txt`。目录中含 protective MBR、primary/backup headers 和 entry arrays，可按清单记录的 LBA 恢复。
- `dump-prefix NAME --sectors N --output FILE`：流式读取命名分区开头 N 个 4K 扇区，不能越过分区边界。
- `read-raw --start-sector N --sectors N --output FILE`：显式 raw 读取，上限 16384 sectors (64 MiB)，不可越过已验证 backup header。
- USB `--serial-no` 匹配会遍历设备列表，若同一 serial 匹配到多个 EDL 设备则拒绝，不再打开第一个碰到的设备。

qdl-rs `write PART FILE` 原命令保留。源码确认它用 `ceil(file_len / sector_size)` 算写入 sector 数，检查不超过 GPT 分区长度，再从分区起始 LBA 调用 `firehose_program_storage`。安装器强制镜像大小为 4096 字节对齐，因此实际写入长度就是镜像长度，不会铺满 userdata。写后用 `dump-prefix` 只读回同样长度；不会把整块 userdata 读回主机。

## 离线构建 patched qdl-rs

需要工作站已缓存 `Cargo.lock` 所需依赖；脚本使用 Cargo offline，不联网、不安装到系统：

```bash
git clone --no-hardlinks /path/to/local/qdl-rs-source qdl-rs-work
git -C qdl-rs-work checkout 6f9d0e2435dae819e631b041377ae75073fcb633
TMPDIR=/path/to/private/tmp \
CARGO_TARGET_DIR=/path/to/private/cargo-target \
  bash flash/arch/build-qdl-rs-patched.sh /path/to/qdl-rs-work
```

脚本核对 source commit，应用仓库内 patch，然后执行 fmt、release build、tests、warnings-as-errors clippy。产物在 `$CARGO_TARGET_DIR/release/qdl-rs`。构建和测试在本次指定的隔离源码副本中已完成；没有访问 USB。

## 人工门禁

EDL Sahara/USB serial 只能用于选择当前连接的唯一设备，不能自动证明机型、原厂版本、活动槽或解锁状态。执行者须另行核实并通过参数声明：

- TB522FU，ZUI `2.5.10.076`
- 当前槽 B
- `fastboot getvar unlocked` 为 `yes`
- 只有一个目标设备连接；串号与实体平板对应

任一条件无法可靠证明时停止。`userdata` 会覆盖 Android 个人数据，须另外完成个人数据备份。脚本会在写前用 patched qdl-rs 读取并备份两个 LUN 的 GPT 与整块 boot_b，生成 `BACKUP-SHA256SUMS`；拒绝重用已有 backup-dir。root 镜像用只读 ext4 superblock 检查 `TYPE=ext4`、label `arch`、非空 UUID，并用 `debugfs` 只读核验：

```text
/etc/tb522fu/board       = lenovo-tb522fu
/etc/y900-arch-root      contains board=lenovo-tb522fu and root=arch
```

不限制镜像最小容量；16 GiB ext4 镜像可用，设备间随机 UUID 不绑定脚本。

## 最终调用接口

先做只读计划（仍会与唯一指定的 EDL 设备建立只读 qdl 会话并验证实际 GPT）：

```bash
python3 flash/arch/flash-full.py \
  --root-image /path/to/arch-16G.img \
  --boot-image /path/to/boot_b.img \
  --loader /path/to/TB522_xbl_s_devprg_ns.melf \
  --qdl /path/to/patched/qdl-rs \
  --serial '<唯一 USB EDL serial>' \
  --backup-dir /path/to/new-private-backup-dir \
  --attest-model TB522FU \
  --attest-firmware 2.5.10.076 \
  --attest-slot b \
  --attest-unlocked yes
```

确认计划、设备实体、两端 GPT 信息与备份位置后，写入需额外传明确授权，并在本地交互终端输入 serial 和 `WRITE`：

```bash
python3 flash/arch/flash-full.py \
  --root-image /path/to/arch-16G.img \
  --boot-image /path/to/boot_b.img \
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

事务顺序：再读 GPT 并核验与计划一致 → 备份并校验 GPT 两端与 boot_b → 写 userdata → 只读回 16 GiB 镜像对应长度并校验 SHA-256 → 仅在成功后写 boot_b → 只读回 boot 镜像长度并校验 SHA-256。userdata 读回失败时 boot_b 绝不写；任一失败均不重启并保留备份。所有 qdl 子调用显式传同一 serial 和 UFS LUN，patched qdl-rs 会拒绝重复匹配设备。

## 离线测试

```bash
python3 -m pytest -q tests/full/test_flash.py
```

Python mock 测试覆盖只计划、16 GiB root 成功事务次序、只读回镜像长度、写前 GPT 变化、身份/授权错误和 userdata 读回失败门禁。qdl-rs 自带合成 GPT 测试覆盖 reciprocal primary/backup header、CRC、LBA 绑定、usable range 和重叠分区。测试不探测 USB，不读写真实设备，也不使用真实备份。
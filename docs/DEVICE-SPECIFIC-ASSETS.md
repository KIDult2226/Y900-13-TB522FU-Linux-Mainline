# 设备系列专用资产（音频 / NPU）与公开分发

本页登记已纳入公开仓库或公开 release 的设备系列专用资产。**所有条目仅适用于 Lenovo Y900 13（TB522FU，SM8750），不要混用到其他机型。**

## 约束与许可边界

- 板型标记：`/etc/tb522fu/board` 为 `lenovo-tb522fu`；
- 内核后缀：`*-tb522fu-loom10`（`uname -r`）；
- 固件路径：`/usr/lib/firmware/qcom/sm8750/lenovo/tb522fu/` 与 `/usr/lib/firmware/qcom/sm8750/TB522FU-skt-tplg.bin`；
- CDSP 节点：`/dev/fastrpc-cdsp`（非安全域），NPU 激活脚本会校验板型、vermagic、固件哈希及 DT `status=disabled`、`firmware-name` 不存在。

以上均为 TB522FU 机型约束。功能性工厂校准按实机值保留；唯一序列号/MAC、凭据、人脸模板与用户数据不进入 rootfs。原厂固件、算法和库归 Lenovo / Qualcomm / Awinic 等权利人所有，按原厂许可仅用于自有 Y900，不提供担保。

## 资产清单

### Rootfs 首启固件输入

公开仓库 `firmware/device-inputs/tb522fu-firmware-overlay.tar.gz` 现提供
`firmware-manifest.tsv` 中原先要求从本机 stock dump 导出的 86 个非公开源
文件。新 rootfs 可以直接生成完整固件 overlay，无需用户再注入这些输入：

```bash
./flash/arch/make-firmware-overlay.sh bundled /tmp/y900-fw-overlay
```

此归档只含机型级固件，包括 ath12k `board.bin`（驱动选择的板型 BDF），不
含序列号、MAC、raw EEPROM、密钥、人脸模板或用户数据。已审核的工厂校准单独提供。公开 ACF 与
CDSP/NPU 文件继续来自仓库内的 `audio/firmware/`、`firmware/npu/`；最终
overlay 由 `firmware-manifest.tsv` 按大小和 SHA-256 完整校验。官方
`y900-arch-base` CI 仍只生成干净的联网基础包，不塞厂商固件；本仓库的
`make-rootfs.sh` smoke test 也维持这一层边界。整机 rootfs 在 CI/维护者
构建阶段将 base、配置 overlay 和上述 firmware overlay 合并，不需要改写
rootfs-base workflow。

SSC 注视路径也不再要求单独注入：`firmware/device-inputs/tb522fu-ssc-runtime.tar.gz`
含机型级 `tb522fu-hexagonrpcd`、SSC libraries、`sns_reg.conf`、静态传感器
配置与 DSP 插件。`tb522fu-sensor-factory-calibration.tar.gz` 另带实机
`sensors/state/registry/` 中 31 个 `*fac_cal*`/`ads610x_cali.dat` 工厂校准记录；
动态 gyro persistence tables、`parsed_file_list.csv`、目录索引与日志不带入。
通过 `make-device-runtime-overlay.sh` 生成第二个 overlay，再以
`DEVICE_OVERLAY_DIR=... make-rootfs.sh ...` 合入 rootfs。相机硬件调校与
IQ/HWL 数据仍由已跟踪的 `packages/y900-ipe-3a/y900-ipe-assets.tar.zst` 和
`packages/tb522fu-camera-isp/tb522fu-cc14.tar.gz` 包配方提供。OV13B10/SC820ACS
EEPROM 与 OV02B10 OTP 的实机功能数据另存为
`tb522fu-camera-module-calibration.tar.gz`：OV13B10 的 16 B serial 字段清零，
其它 EEPROM/OTP 字节原样保留。`y900-ipe-3a` 仍从板上 NVMEM 读取实时值；
rootfs 内脱敏快照保留校准输入，不替代运行时硬件读数。

| 资产 | 公开位置 | SHA-256 / 说明 |
|---|---|---|
| 音频拓扑 `TB522FU-skt-tplg.bin`（28,280 B） | 仓库 [`audio/firmware/`](../audio/firmware/README.md)；release `y900-audio-firmware.tar.zst` 与 `y900-audio-firmware-1.0.0-10` | `8efa4d5add7b8e9f616320d116f0c7ffa68f3ed1ec786946736674d449541e08`（SKTune bc25341d，subgraphs `0xb00001bb`/`0xb00001c1`，SAL `0x4012` + SP_RX + SPLITTER `0x418e` + vol_ctrl `0x4057`） |
| 音频 ACF `aw88461_acf.bin`（4,112 B） | 仓库 `audio/firmware/`；release `y900-audio-firmware.tar.zst` | `6cfebc681b481343c7b7505b1e956e7a3e1f1fefde57c8beec2e02ff4f3a5986`；`make-firmware-overlay.sh` 优先复制公开副本 |
| 驱动输入 `sp-bank.bin`（32,712 B）、`sp-re.bin`（48 B） | 仓库 `audio/firmware/`、`linux` 的 `y900/audio/private/`；release `y900-audio-driver-inputs.tar.zst` | `b086e43f…` / `c84c1bb5…`；`y900/build-kernel.sh` 默认读取 |
| CDSP（NPU）固件 20 个 `cdsp*` 文件 | 仓库 [`firmware/npu/`](../firmware/npu/README.md)；release `y900-cdsp-firmware.tar.zst` | 与 `linux/y900/npu/fw.sha256` 逐文件一致，已登记进 `flash/arch/firmware-manifest.tsv` |
| NPU 用户态脚本与 unit | 仓库 [`npu/`](../npu/README.md) | MIT；含 `y900-npu`、`y900-npu-app`、`npu-run`、`npu-status`、`activate*` |
| NPU 二进制 artifacts（`htp-check`、`libcdsprpc.so*`、`libggml-htp-v79.so`、`fastrpc_shell_unsigned_3`） | release `y900-npu-runtime.tar.zst` | 解压到 `/usr/local/lib/y900-npu/artifacts/` |
| `wowtype-npu` 源码、补丁与运行时 | 仓库 [`npu/wowtype/`](../npu/wowtype/README.md)；release `wowtype-0.7.18-npu-source.tar.zst`、`wowtype-npu-runtime.tar.zst` | 上游 `Gloridust/WowType`；模型权重不随仓库分发 |
| `dux-gallery` TinyCLIP 模型归档 | `KIDult2226/dux-gallery` release `dux-gallery-models-v1` | `65243a9544ee9c942aa60e24f30b08115ea5dd71d0beb69e4912b1247a8dd9f1`（`labels.json`、`vision.onnx`、`vision4.onnx`），单独放在 `dux-gallery` 仓库 |

## 公开 release

- Tag：`y900-device-support-20261230`（<https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230>）
- 内容：除上述固件与 runtime tar 外，还包括全部 23 个预编译 Y900 硬件/服务/桌面集成/DroidLoom 包（清单见 [`packages/README.md`](../packages/README.md)；独立 `dux-imefocus` 已由 `dux-plugin-virtualkeyboard` 内置新版取代）、`tb522fu-camera-loom10.service`、`install-y900-public-support.sh`、`safe_pacman_install.py` 和 `SHA256SUMS`。
- 校验：`sha256sum -c SHA256SUMS`。其它 Y900 按 [REPRODUCE.md 2.9.0](REPRODUCE.md#290-公开-release-硬件服务包直装推荐无需私有-y900-local) 直接下载安装，不需要私有 `[y900-local]`。

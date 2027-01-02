# Y900 / TB522FU 硬件总览与专用软件

[返回 Hub](../../README.md) · [硬件能力矩阵](MATRIX.md) · [完整首装](../FULL-ROOTFS.md) · [日常更新](../UPDATE.md) · [通用线](../UNIVERSAL.md) · [配置模板](../../configs/y900/README.md)

本页汇总绑定 **Lenovo Y900 13"（TB522FU，SM8750）** 的硬件启用方式、专用软件、设备资产清单与原厂 Android 硬件证据。其它机器通用的桌面栈见 [../UNIVERSAL.md](../UNIVERSAL.md)。

专题深挖：[CHARGING.md](CHARGING.md)（充电/旁路）· [CAMERA-IFE980-FD.md](CAMERA-IFE980-FD.md)（相机 ISP/3A）· [DROIDLOOM-Y900.md](DROIDLOOM-Y900.md)（Android 容器扩展）。

---

## 1. 硬件启用状态与边界

逐项实测判据与待办见 [MATRIX.md](MATRIX.md)；下表汇总“靠什么工作、边界在哪”。

| 模块 | 内核 / 固件 / 用户态 | 结果与边界 |
|---|---|---|
| 双 DSI 面板 BOE NT36536E | `panel-novatek-nt36536`、双 DSI、DSC/PPS、`keep_panel_on=1`、HDR/EDID；niri 退出时 DSI handoff | 3840×2560@120（30/60/90/120/144 模式）；HDR10 信号通（D6 面板实测未全） |
| 触控 / 手写笔 | `nt36536` SPI + `novatek_ts_38_new_fw.bin`、`0x13` 双击唤醒；NVTCapacitivePen 原生 `ABS_X/Y` 140 units/mm、`ABS_TILT_X/Y` 57；CPS8601/OCH1909 充电与 UPower `tb522fu_stylus` | 触摸/四角/120 Hz/双击唤醒通过；手写笔物理分辨率与充电驱动待新镜像复验；旧 `61-y900-nvt-pen.hwdb` 已废弃 |
| 磁吸键盘 / 底座 | `lenovo-yoga-keyboard.c`（UART15，921600 8N1，白灯 + RGB `rgb/mode/speed`）；触控板；`SW_LID`/`SW_TABLET_MODE` | 白灯、RGB 三模式/速度、触控板、合盖通过；独立霍尔 I6 阻塞 |
| 键盘 RGB / 灯环 / 手电筒 | `leds-aw22127`（i2c8 0x6a，GPIO28–29）、`leds-qcom-flash` PM8550 4 通道 torch；[dux-lenovo-extras](https://github.com/KIDult2226/dux-lenovo-extras) | 键盘 RGB、灯环（颜色/亮度/充电/通知自动化）、5 档手电筒（100–500 mA，总限流 500 mA）实机通过 |
| GPU / 显示管线 | Adreno 830 `a8xx`、GPUCC/GMU/SMMU、Turnip/Mesa、UBWC；initramfs 提前 `modprobe gpucc_sm8750` | 2D/3D、Vulkan、EGL 可用；外屏未验；Mesa `26.3.3` 修复 autotune 泄漏（见 `ISSUE-4`） |
| 音频 | AW88461 六路 + `aw88461_acf.bin` + `TB522FU-skt-tplg.bin`（bc25）+ UCM；[`audio/dolby-dap/`](../../audio/dolby-dap/README.md)（`y900-dolby-dap`：13 份 profile、`loud` 后处理链），[`audio/loom10-stock/`](../../audio/loom10-stock/README.md) 保留回退 | 六路发声、1023 上限、bc25 拓扑与 DAP 已实装；双麦 A2 部分；3.5mm 无 |
| 摄像头 | `qcom-jenc` + IFE980 FD + OV13B10 BGGR + OV02B10 + SC820ACS + GT9772B AF；[CAMERA-IFE980-FD.md](CAMERA-IFE980-FD.md) | 三摄枚举/预览/拍照/硬编与 IPE 默认链路可用；逐机色彩/暗场/长稳待补 |
| 原厂 AON 注视不息屏 | `y900/aon-cam/`（`tb522fu_aon_cam`，按需上电 CSIPHY4/CPAS/MCLK4）；`dux-lenovo-extras` `tb522fu-gaze-awake` | 走 SSC `camera_handshake`/`camera_gaze`，锁屏/熄屏即下电；待重启后复测（C4） |
| Wi-Fi | `ath12k` `PEACH/hw2.0`（WCN7861）：`amss/m3/aux_ucode/tmel/regdb/qdss_trace_config/board.bin` | 5 GHz 正常；6 GHz 未验；无蜂窝/GNSS；WoWLAN 默认关闭（见 `ISSUE-1`） |
| 蓝牙 | `qca/brhbtfw20.tlv`、`qca/lenovo/tb522fu/brhbtnv20.bin` 等；`hci_qca` `qca_bdaddr`（必配，见 `ISSUE-5`） | 单次 setup、A2DP aptX HD/重连通过；HFP/休眠恢复未全 |
| 存储 / USB | `userdata`（动态发现 `PARTNAME=userdata`）ext4；microSD `tb522fu_sd.ko` 动态修 FDT phandle；USB gadget ACM `1d6b:0104`（无 `usb0`） | 扩满/SD 自动挂载/串口可用；USB Host/OTG 与 DP 外屏见矩阵 |
| 传感器 | SSC/IIO（加速度、陀螺、ALS、ToF、存在感知）；`configs/y900/ambient/tb522fu-ambient` | 六轴/ALS/ToF/旋转/自动亮度通过；计步/RGB/SAR 部分；无磁力计/气压计 |
| 电源 / 热 / 休眠 | `qcom_battmgr`、UPower drop-in、PD 旁路、s2idle、PPD 三档、EAS `6×1792 / 2×1894`、自适应 ZRAM/MGLRU/UCLAMP/THP | 充电/旁路/热档通过；PM3 长睡仍 P0；TPM/SEC1 阻塞；断电 RTC 回 1970（S8） |
| NPU / CDSP | `tb522fu-cdsp-enable.ko`、FastRPC `nsp1000`、`install-npu-bundle.sh`/`activate.<tag>` | HTP matmul PASS；AI1 断电冷启待补；日用 Gaze 以 CPU 为主 |
| 视频编解码 | IRIS H.264/HEVC/VP9/AV1 硬解、H.264/HEVC 编码；`tb522fu-iris-enable.ko` | 短测通过；Main10 编码无入口；长稳见矩阵 P4/V1 |

---

## 2. Y900 专用软件与配置模板

### 2.1 内核、启动与刷机工具

- 内核仓库：[`KIDult2226/linux`](https://github.com/KIDult2226/linux) 默认分支 `main`（含 AON、Gaze、相机、ath12k、手写笔/CPS8601、DSI s2idle、GPU EM/单核 IPA、USB-C DP/PHY/RTC/HIDRAW、提前加载 `gpucc_sm8750`、EAS `6×1792/2×1894`）。
- 发布与更新：维护者构建流程见 [../maintainer/BUILD-AND-RELEASE.md](../maintainer/BUILD-AND-RELEASE.md)；板端自更新统一用 [`flash/arch/board/self-update.sh`](../../flash/arch/board/self-update.sh)（指南见 [../UPDATE.md](../UPDATE.md)），Release 默认使用 `portable` root-id，兼容 8+128 / 12+256 / 16+512。
- 音频用户态：`y900-dolby-dap` 为日用默认（`y900-dolby.service`，保留 `y900.internal.stockdax`/`.out` 节点名，空闲 SIGHUP 热切与 `pregain` 同步）。回退 StockDAX：`systemctl --user disable --now y900-dolby.service && systemctl --user enable --now y900-stockdax.service` 并恢复 `~/.local/share/y900-dolby/nirirotate-stockdax.rollback` 到 `~/.local/bin/y900-niri-rotate-stockdax`。
- Gaze 锁屏：内核 `tb522fu_gaze.ko`（HWKM）+ `packages/gaze-y900/`、`gaze-y900-camera-gui/`、`tb522fu-camera-isp/`，仅用于 Dux 锁屏（UID 1001），不用于开机/sudo。
- 配置模板（已脱敏）：[`configs/y900/`](../../configs/y900/README.md) 涵盖 `niri/`、`dms/`、`easyeffects/`、`ambient/`、`system/`。

### 2.2 Dux 插件「联想附加功能」（`dux-lenovo-extras`）

独立仓库：[`KIDult2226/dux-lenovo-extras`](https://github.com/KIDult2226/dux-lenovo-extras)（已进入 `[y900-device]` 与公开 `y900-device-support-*` release）。

- **组成**：`lenovo-extras-ctl`（root helper，`/usr/local/bin`）、`70-lenovo-extras.rules`、`70-tb522fu-aon-cam.rules`（`/dev/tb522fu-aon-cam` `root:video 0660`）、设置页 `LenovoExtrasSettings.qml`、手电筒瓦片 `LenovoExtrasWidget.qml`（3×1，row5 col4）、键盘彩灯瓦片 `lenovoKbdLight`（4×1，row6 col0）、灯环总开关瓦片 `lenovoRingLight`（4×1，row6 col4）。快设面板 `AttentionKeepAwake.qml` / `AmbientBrightness.qml` 与插件设置双向同步；旧 `dux-core-toggle-on-tap.patch` 已并入 DMS `main`，不再对 2.2+ 应用。
- **行为**：
  - 键盘彩灯：发送 ZUI 11 字节帧 `6a 09 39 07 <mode> RR GG BB <period> 00 <times>`（补零至 14 字节），先发 `0x34` 开关帧再发颜色帧；`always=1`/`color_pulse=2`/`breathe=3`（全零 RGB），速度 `slow/medium/fast → period 2/4/7`。
  - 灯环自动化（`LenovoExtrasDaemon.qml`）：充电按电量显示颜色（<20% 红、20–49% 橙、50–79% 蓝、≥80% 绿，cycle 慢呼吸）；通知按类别闪 6 秒（来电红、微信绿、QQ 青蓝、Telegram 蓝、短信绿、其他暖白，rotation 120 ms，默认勿扰也闪且可关）。
  - 手电筒：映射 `torchStrengthMaxLevel=5`（51/102/153/204/255，约 100–500 mA，总限流 500 mA）；瓦片用 `Quickshell.execDetached` 防止快控销毁时丢命令。
  - 原厂 AON 注视不息屏：`tb522fu-gaze-awake.service` 仅解锁+亮屏时打开 `/dev/tb522fu-aon-cam` 并订阅 SSC `camera_gaze`，持有 `org.freedesktop.ScreenSaver` inhibitor；无事件超过延迟（默认 3 秒，可选 1/2/3/5/10 秒）释放；锁屏/关屏/停止/崩溃自动下电。
- **启用与扩展**：`sudo ./install.sh --system && ./install.sh`，然后 `dms ipc call plugins enable {lenovoExtras,lenovoKbdLight,lenovoRingLight}`；查询注视状态用 `lenovo-extras-ctl attention status`（或 `apply 1 3`）。新增扩展统一加到 `lenovo-extras-ctl`、`70-lenovo-extras.rules` 与 `LenovoExtrasSettings.qml`。

### 2.3 DroidLoom Y900 运行时

完整修改、superdrag、平行视界、扩展包与边界见 [DROIDLOOM-Y900.md](DROIDLOOM-Y900.md)。

---

## 3. 设备专用固件与运行时资产清单

**所有条目仅适用于 Lenovo Y900 13（TB522FU，SM8750），不得混用于其它机型。** 原厂固件、算法和库归 Lenovo / Qualcomm / Awinic 等权利人所有，仅用于自有设备且不提供担保。

约束门禁：`/etc/tb522fu/board == lenovo-tb522fu`、内核后缀 `*-tb522fu-loom10`、固件路径 `/usr/lib/firmware/qcom/sm8750/lenovo/tb522fu/` 与 `/usr/lib/firmware/qcom/sm8750/TB522FU-skt-tplg.bin`、CDSP 节点 `/dev/fastrpc-cdsp`。

### 3.1 Rootfs 首启固件输入（`firmware/device-inputs/`）

- `tb522fu-firmware-overlay.tar.gz`：提供 `firmware-manifest.tsv` 中 86 个机型级非公开源固件（含 ath12k `board.bin`），无序列号/MAC/密钥/用户数据。生成命令：`./flash/arch/make-firmware-overlay.sh bundled /tmp/y900-fw-overlay`。
- `tb522fu-ssc-runtime.tar.gz`：机型级 `tb522fu-hexagonrpcd`、SSC 库、`sns_reg.conf`、静态传感器配置与 DSP 插件。
- `tb522fu-sensor-factory-calibration.tar.gz`：31 个 `*fac_cal*`/`ads610x_cali.dat` 工厂校准记录（排除动态 gyro persistence table、索引与日志）。
- `tb522fu-camera-module-calibration.tar.gz`：三摄 EEPROM/OTP 实机功能数据，**OV13B10 已知 16 B serial 字段清零**；相机运行时仍读取板上 NVMEM。
- 通过 `make-device-runtime-overlay.sh` 生成第二个 overlay，再经 `DEVICE_OVERLAY_DIR=... make-rootfs.sh` 合入。相机调校与 IQ/HWL 仍由 `packages/y900-ipe-3a/` 与 `packages/tb522fu-camera-isp/` 提供。

### 3.2 公开资产与 SHA-256

| 资产 | 公开位置 | SHA-256 / 说明 |
|---|---|---|
| 音频拓扑 `TB522FU-skt-tplg.bin`（28,280 B） | [`audio/firmware/`](../../audio/firmware/README.md)；`y900-audio-firmware` | `8efa4d5add7b8e9f616320d116f0c7ffa68f3ed1ec786946736674d449541e08`（SKTune bc25341d） |
| 音频 ACF `aw88461_acf.bin`（4,112 B） | `audio/firmware/`；`y900-audio-firmware.tar.zst` | `6cfebc681b481343c7b7505b1e956e7a3e1f1fefde57c8beec2e02ff4f3a5986` |
| 驱动输入 `sp-bank.bin`（32,712 B）、`sp-re.bin`（48 B） | `audio/firmware/`、`linux/y900/audio/private/` | `b086e43f…` / `c84c1bb5…` |
| CDSP（NPU）固件 20 个 `cdsp*` | [`firmware/npu/`](../../firmware/npu/README.md)；`y900-cdsp-firmware.tar.zst` | 与 `linux/y900/npu/fw.sha256` 逐文件一致 |
| NPU 用户态脚本与 unit | [`npu/`](../../npu/README.md) | MIT；`y900-npu`、`y900-npu-app`、`npu-run`、`npu-status`、`activate*` |
| NPU 二进制运行时 | 设备支持 release `y900-npu-runtime.tar.zst` | `htp-check`、`libcdsprpc.so*`、`libggml-htp-v79.so`、`fastrpc_shell_unsigned_3` |
| `wowtype-npu` 源码/补丁/运行时 | [`npu/wowtype/`](../../npu/wowtype/README.md)；release 对应 tar | 上游 `Gloridust/WowType`；模型权重不随公开仓库分发 |
| `dux-gallery` TinyCLIP 模型 | `dux-gallery` release `dux-gallery-models-v1` | `65243a9544ee9c942aa60e24f30b08115ea5dd71d0beb69e4912b1247a8dd9f1` |

公开包与固件归档见 [`y900-device-support-latest`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-latest)（清单见 [`packages/README.md`](../../packages/README.md)），并已同步至签名源 `[y900-device]`。

---

## 4. 原厂 Android 硬件证据与实现跟进

提取来源：原厂 Android `6.6.102-android15-8-maybe-dirty-4k` 的 `vendor_boot_a` ramdisk、`fdt.dtb`、`dtbo_a`、`vendor/firmware/aw22xxx_*.bin`。

| 组件 | 原厂证据（模块 SHA-256 / 关键硬件） | Linux 实现跟进（2026-12-18 后已验收） |
|---|---|---|
| 键盘 RGB 彩灯 | `lenovo_keyboard.ko`（`9c7738a9…`），UART15 921600 8N1；原厂含 `NO`/`ALWAYS_LIGHT`/`BREATHE`/`PULSE`/`FLASH`/`BLINK` 模式，Linux 原驱动仅写死白光 `64 64 64` | 主线 `lenovo-yoga-keyboard.c` 暴露 `rgb`/`mode`/`speed`，先发 `0x34` 开关帧再发 11 B 彩灯帧，接入 `dux-lenovo-extras` 与 `plugin_lenovoKbdLight`，目视通过 |
| 后置闪光灯 / Torch | `leds-qti-flash.ko`（`813693ad…`）/ `leds-qcom-flash.ko`（`9c7cb129…`），PM8550 `qcom,flash_led@ee00` 4 通道、`torchStrengthMaxLevel=5`、对称组与热限流 | 主线 `leds-qcom-flash` 增加 `0x65` master switch（1+4 通道 5 档 torch，约 100–500 mA），接入 `plugin_lenovoExtras`，已确认点亮 |
| 背部 AW22xxx 灯环 | `leds-aw22xxx.ko`（`42ba002b…`），i2c8 `0x6a`，reset GPIO29 / irq GPIO176；原 DTS 误把 GPIO28–29 放进 `gpio-reserved-ranges` 导致 `-ENXIO` | 释放 GPIO28–29 并启用 i2c8；`leds-aw22127` probe 成功（chip ID `0x27`），实现充电/通知自动化与 `plugin_lenovoRingLight` |
| microSD | 原厂 DT phandle 与新 DTB 不一致导致 `tb522fu_sd` 启动失败 | 运行时读 live FDT 修补 TLMM/bob1 phandle 后应用 overlay；exFAT 自动挂载通过 |
| 其它核对 | 无独立物理通知 LED 装配证据；`qcom-hv-haptics` 虽在原厂 `vendor_dlkm` 但用户已确认 TB522FU **无振动马达**（`H1` 不适用，勿加载） | — |

---

## 5. 仍需在私有/硬件侧完成的部分

- 不公开分发：原厂全量包、UBL 镜像、运行期 `sensors/state`、已识别 OV13B10 serial 字段、MAC/序列号、Gaze 人脸模板、Dolby DAP 原厂 runtime、逐机 3D LUT、充电 hold/power-tracker 单元、`tb522fu-bluetooth-address@` helper、`tb522fu-module-index.service`、私有美颜库。
- 未闭合/待验收项统一追踪于 [MATRIX.md](MATRIX.md)（TPM/SEC1、USB Host/DP、无线充电、DroidLoom HDR、HFP、满电 PPS 首触发根因等）。
- `v4l2loopback-y900` 仍标 `build: manual`，换内核后需同树重建。

# Y900 / TB522FU 硬件能力矩阵

[复现教程](REPRODUCE.md) · [Y900 线](Y900.md) · [Universal 线](UNIVERSAL.md) · [子仓库索引](REPOS.md) · [发布清单](RELEASES.md)

**状态**：✅ 通过 · 🟡 部分 · ⏳ 待验 · ⛔ 阻塞 · ⏸️ 延后 · ➖ 不适用

**读法**：按日常可用与核心能力验收，不把实验室仪器（测光仪、SPL 声压计、外接电表）、多轮极端压力或本 SKU 未提供的可选厂商服务算作阻塞：
- ✅ **通过**：核心日常能力已实机验证或获用户确认（次要实验室/极端场景留在「下一步或边界」说明）。
- 🟡 **部分**：主流程已通，但仍有真实的功能/稳定性缺陷或待上板新驱动。
- ⏳ **待验**：已备好实现或包，尚无对应实机验收结果。
- ⛔ **阻塞**：**仅**当核心日常能力完全不可用且无替代路径时才标「阻塞」（当前 **0 项**）。
- ⏸️ **延后**：本 SKU 未提供官方支持、依赖上游长期修复或暂缓的参考项（如 `SEC1` TPM），不阻塞日常 Linux 使用。
- ➖ **不适用**：确认无此独立硬件（如 `H1` 振动马达）。

`CP`、`R`、`E` 分别是作者本机的检查点、原始证据和专项证据编号（不随公开仓库分发）；本页按 2026-12-30 最新板端实测与公开 release 状态整理，未实测项不会虚标为 ✅。

## 当前汇总（2026-12-30）

| 范围 | 纳入分母（✅/分母） | ✅ 通过 | 🟡 部分 | ⏳ 待验 | ⛔ 阻塞 | ⏸️ 延后 | ➖ 不适用 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 硬件 | 33/47（70%） | 33 | 14 | 0 | 0 | 0 | 8 |
| 跨组件 | 37/72（51%） | 37 | 30 | 5 | 0 | 2 | 0 |
| 全部 | 70/119（59%） | 70 | 44 | 5 | 0 | 2 | 8 |

## 硬件 · 显示、触摸与键盘

| ID | 能力 | 设备 | 状态 | 优先 | 实测与边界 | 下一步或重开条件 | 证据 |
|---|---|---|---|---|---|---|---|
| D1 | 双 DSI：开机、注销、重登及异常接管 | 在机 | 🟡 | 等待 | CP105 含异常退出，CP173 桌面→登录页→桌面，CP174 修正亮屏程序与登录前校验；CP227 更新三包并重登后用户确认两半屏正常，未单独确认注销瞬间。 | 补注销到登录页及异常接管的实屏证据（非阻塞）。 | CP227 |
| D2 | 30/60/90/120/144 Hz 多档刷新率 | 在机 | 🟡 | 等待 | NT36536 新模块实测 30/60/89.919/120/143.928 Hz，各两窗无双路欠载，日常 120 Hz。 | 五档补触摸四角、坏帧及高刷长稳和冷启。 | R/cp91/touch/modes.log |
| D3 | 双背光亮度控制 | 在机 | ✅ | — | 两路绑定、4095 级、历史亮度保存与恢复。 | 自动亮度见 SN1；面板或背光驱动升级重验。 | R/receipts/installed-board.log |
| D4 | NT36536 手指触摸 | 在机 | ✅ | — | 实机 `int_trigger_type=2`（下降沿），日常响应正常。 | 风暴恢复见 PM4；高刷长稳见 D2。 | E/touch-wdt/source-audit.txt |
| D5 | NVT 手写笔 | 在机 | 🟡 | P1 | `sm8750-lenovo-y900-acm.dts` 与 `nt36536.c` 已原生化分辨率（`183×275 mm`，约 140 units/mm，`ABS_TILT_X/Y=57`）；CPS8601/OCH1909 充电与 UPower `tb522fu_stylus` 已合入 `y900/loom10`（旧 hwdb 已废弃）。 | 新镜像上板复验压力/倾斜/侧键、吸附充电与 UPower 上下线。 | CP368; `4a16c234f` |
| D6 | HDR10：应用至面板 | 在机 | 🟡 | P1 | EDID 10 bpc、PQ、BT.2020；mpv/Firefox/dux-gallery 有 KMS PQ 信号（1207/604 为声明值，非测光）。 | 核实 REGDMA/DSPP 实载与面板输出（测光不阻塞日常 HDR 播放）。 | CP39 |
| D7 | 逐机出厂色彩 | 在机 | 🟡 | P2 | 三份逐机表已解出；niri 全桌面 SDR 3D LUT + Dux 下拉及四档 profile 实机切换通过（AR30→AB30 10-bit 修正）。 | 区分 SDR 逐机表与 HDR QDCM，避免 mpv/桌面双重套用。 | CP268 |
| I1 | 磁吸键盘 UART | 在机 | ✅ | — | 有键码、触摸及持续心跳。 | 自动弹屏与插拔见 UX3。 | E/cover-installed.log |
| I2 | 实体键盘白色背光 | 在机 | ✅ | — | 白灯开关、跟屏、重复切换与输入功耗变化有记录。 | 仅 0/1；RGB 见 I3。 | R/features/README.md |
| I3 | 键盘彩灯和效果 | 原厂 | ✅ | — | 主线 `lenovo-yoga-keyboard.c` 按原厂 `setRGBBacklight()` 帧发送，支持常亮/彩色律动/白色呼吸及三档速度；Dux 设置与 `plugin_lenovoKbdLight` 已接入，用户目视确认。 | 持续留意不同键盘固件兼容性；见 [DUX-LENOVO-EXTRAS.md](DUX-LENOVO-EXTRAS.md)。 | 用户确认（2026-12-18） |
| I4 | 键盘触控板 | 在机 | ✅ | — | 用户确认原装键盘触控板正常，多指、滚动、触控帧及实体点击均无问题。 | 更换键盘或驱动后复核。 | 用户确认（2026-12-18） |
| I5 | 合盖与底座开关事件 | 在机 | ✅ | — | `SW_LID` 与 `SW_TABLET_MODE` 有独立来源；后者仅处理键盘重扫。 | 策略与整体验收见 PM2。 | E/guest-disp.log |
| I6 | 独立霍尔检测 | 在机 | 🟡 | P1 | OCH1909 `hall@c` 已声明 GPIO54 主霍尔 + GPIO67 辅助霍尔，`tb522fu_pen_charger` 注册两路中断识别手写笔吸附（合盖仍走 GPIO11）。 | 新镜像上板验证边沿/去抖与吸附识别。 | CP368 |
| I7 | 侧边电源键事件与锁定 | 在机 | ✅ | — | 电源键触发锁屏、背光关及恢复已有记录；未触发系统挂起。 | 重复物理回显见 PM1。 | R/HARDWARE-CHECKLIST.md |
| L1 | 背部 AW22xxx 灯环和灯带 | 原厂 | ✅ | — | 释放 GPIO28–29 并启用 i2c8；`leds-aw22127`（0x6a，chip ID 0x27）probe 成功，`LenovoExtrasDaemon` 支持充电电量颜色与通知闪灯，用户确认通过。 | 后续按需细化颜色表与时长。 | 用户确认（2026-12-18）; [DUX-LENOVO-EXTRAS.md](DUX-LENOVO-EXTRAS.md) |
| L2 | 后置补光灯 | 原厂 | ✅ | — | PM8550 4 通道 torch 在 `leds-qcom-flash` 补 `0x65` master switch，Dux 手电筒 5 档映射（约 100–500 mA），用户确认点亮。 | 相机 HAL strobe/闪光拍照后续接入。 | 用户确认（2026-12-18）; [DUX-LENOVO-EXTRAS.md](DUX-LENOVO-EXTRAS.md) |
| L3 | 另设通知 LED | 未见 | ➖ | — | LPG 无独立消费者，背部通知效果归 L1。 | 有独立装配证据再拆项。 | R/factory-gap-audit/inventory.tsv |
| H1 | 线性马达/触觉 | 无 | ➖ | — | 2026-12-30 用户确认 TB522FU 无振动马达；dtbo `qcom,hv-haptics@f000` 与 `aw8697_haptic.bin` 等仅为厂商残留配置/效果固件，继续禁止加载 `qcom-hv-haptics`。 | 确认无硬件，不再跟踪。 | 用户确认（2026-12-30）; CP659 |

## 硬件 · 摄像、音频、网络与存储

| ID | 能力 | 设备 | 状态 | 优先 | 实测与边界 | 下一步或重开条件 | 证据 |
|---|---|---|---|---|---|---|---|
| C1 | 后主摄与 AF | 在机 | ✅ | — | OV13B10 + GT9772B AF；`dux-camera r47`（含 Meishe NV21 4 字节对齐）与 `y900-ipe-3a 0.3.8-1` 已在 `#190` 实机通过：默认开启 `DYN_VBLANK=1`（33.3/50.0/66.7 ms）、拍照等效长曝光降增益（125 ms）、高 ISO IQ、`P2_TUNING=1`/`EEPROM=1`，4204×3120 实拍 `σ_mean(Y)` 降 28.3% 且零 fault；AF 扫描/预览/录像均通。 | 后续可选增强：暗场/色卡/逐机标定与 r47 GUI Meishe 4B 目视复核（非阻塞）。 | CP349/CP361/CP604/CP658/CP661 |
| C2 | 后副摄 OV02B10 | 在机 | ✅ | — | 白平衡与校色矩阵已接，1600×1200 预览/成片/libcamera 有色且方向一致；`#151` 修复 `ov02b10-otp4` 32B 尾块读取，`y900-ipe-3a 0.3.8-1` 首次实机加载 `ov02b10-otp4` 通过（32B，长曝光 100 ms，`σ_mean(Y)` 降 38.3% / `σ_MAD` 降 50%）。 | 后续可选增强：暗场、色卡及逐机标定（非阻塞）。 | CP101/CP597/CP604/CP661 |
| C3 | 前摄 SC820ACS | 在机 | ✅ | — | 3264×2448 实拍、横屏镜像、WebRTC 两轮 60 帧无丢帧通过；SC820ACS 增益修复（`5d909632b`）与 Meishe 原厂美颜 level 45 已接入 broker；`y900-ipe-3a 0.3.8-1` 默认 `DYN_VBLANK=1`/`P2_TUNING=1`/`EEPROM=1` 及拍照 100 ms 长曝光降增益实测 `σ_mean(Y)` 降 41.0%。 | 后续可选增强：亮度/色卡对照、长稳复验与运动模糊上限调参（非阻塞）。 | CP125/CP359/CP361/CP604/CP661 |
| C4 | AON 注视不息屏 | 原厂 | ✅ | — | `tb522fu_aon_cam` 按需上电 + SSC `camera_gaze` 640×480 `type=1 valid=1` 注视事件、Inhibit/超时释放（1/2/3/5/10 s）与 Dux 插件开关均已实测。 | 依赖参考机私有 `tb522fu-hexagonrpcd`/SSC 配置；冷启自启待单独复核。 | CP299–301 |
| CQ1 | SM8750 硬件 JPEG 编码器 (`qcom-jenc`) | 在机 | ✅ | — | `/dev/video0` `qcom-jpeg-enc` M2M 实测 1280×720 250 fps、3264×2448 48.6 fps、4208×3120 36.2 fps；`dux-camera` 已接入 `hw_jpeg_encode`（BT.601 LUT 与 libjpeg-turbo 回退），8MP 12.8 ms / 13MP 14.5 ms。 | 维持随主线内核分发。 | CP441/CP444/CP597 |
| CQ2 | SM8750 IFE980 FD / IPE 3A 硬件 ISP 捕获 | 在机 | 🟡 | P2 | `y900-ipe-3a 0.3.8-1`（CP661）默认启用动态预览 `VBLANK`（33.3/50.0/66.7 ms）、拍照长曝光降增益（125/100 ms）、高 ISO IQ、`P2_TUNING=1`/`EEPROM=1`（三摄实拍 `σ_mean(Y)` 降 28%–41%，`ov02b10-otp4` 首次实机通过，零 fault），并新增 opt-in `DYN_ANR142=0`（硬件安全，但 `4.0×` 锚点低中增益弱化降噪）；`TF241` `0xA000B` 根因定论（`images[11]`=`DS4Out` 需全尺寸，待 CamX 双输入 HWL）；`STOCK_3A=0` 保持关闭（2.2×–3.1× 过曝）。FD 保留为实验后端（`qcom_camss.ife980_fd=0` 可回退），Braun 为默认生产路径。 | 按需校准 `DYN_ANR142` 低中增益锚点、补充 CamX 双输入 HWL 解锁 `TF241`、修复 `STOCK_3A` 过曝。 | CP445–CP604; CP661 |
| A1 | AW88461 六路外放发声 | 在机 | ✅ | — | 两路高频、四路中低频均通过声学响应校验，最低同频余量 20.09 dB。 | 响度与保护见 A3/A6。 | CP102 |
| A2 | WCD939x 双麦与 USB-C 音频 | 在机 | 🟡 | P1 | 用户确认 USB-C 音频可用（已关项）；双麦原始第二路起录前 64 帧满幅，分路解静音 v3 已编译未加载。 | 对比双麦第 0 帧起峰值、快速重开及停流恢复。 | CP182; CP319; CP434 |
| A3 | 原厂六路动态保护及声压 | 在机 | 🟡 | 等待 | `y900-audio-firmware 1.0.0-10` bc25（较 642c `+7.74 dB`，削波 0，6 路 `faulted=0`）与 C `waive_profile_volume`（默认 0）实机通过，静态 VI + SAL `0x4012`/SP_RX 稳定。 | 后续按需补独立音圈热限幅/恢复与声压计标定（非阻塞）。 | CP198; CP436; CP471; CP633 |
| A4 | 3.5 mm 接口 | 未见 | ➖ | — | 本 SKU 无独立耳机孔。 | 外接走 A2。 | R/factory-gap-audit/inventory.tsv |
| N1 | WCN7861 Wi-Fi | 在机 | 🟡 | P1 | 5 GHz 关联/DHCP/SSH/重连正常；CP360 修正 PEACH hw2.0 固件；`ISSUE-1`（长时 `s2idle` WoWLAN RAMDUMP）修复已进入主线内核（`ffd85b64a`）和 `y900-porting-services 1.0.0-26`（仍包含 `ath12k.wowlan_enable=0` + sleep hook）。 | 补一次长时 `s2idle` 复验；不保证 6 GHz 或峰值速率。 | CP360; ISSUE-1; `ffd85b64a` |
| N2 | 蓝牙控制、配对及 A2DP | 在机 | ✅ | — | 实体接收端 aptX HD 双声道 96000 帧，断开后内放效果恢复。 | HFP、休眠后恢复另计。 | CP74 |
| N3 | NFC | 未见 | ➖ | — | 最终覆盖禁用，未见本 SKU 支持。 | 出现新硬件证据再判。 | R/factory-gap-audit/inventory.tsv |
| N4 | 蜂窝与物理 GNSS | 未见 | ➖ | — | 原厂未列。 | 网络定位见 DL6。 | R/factory-gap-audit/inventory.tsv |
| N5 | 指纹 | 未见 | ➖ | — | 未见匹配 DT、HAL、init。 | 不用通用固件名推断。 | R/factory-gap-audit/inventory.tsv |
| S1 | microSD 自动挂载、用户读写 | 在机 | ✅ | — | exFAT，UID/GID 1001 可读写，中文路径读写删有记录。 | 物理热插与长写单列。 | R/loom7/sd/ |
| S2 | UFS 根卷及普通启动 | 在机 | ✅ | — | 根卷 userdata ext4，普通启动检查错误计数 0；portable release 动态发现 `PARTNAME=userdata`，兼容 8+128/12+256/16+512。 | 其它容量 SKU 首启后核对 `resize2fs` 与一致性。 | CP75; CP368/CP370 |
| S3 | USB 外设模式与调试 | 在机 | ✅ | — | UDC configured、high-speed，ACM 传输有回执。 | 改 Type-C 前保留独立回程。 | CP187 |
| S4 | USB Host/OTG | 在机 | ✅ | — | 修复 `qcom,select-utmi-as-pipe-clk` 与 QMP 冷启动竞态后，冷启即枚举 USB3 Hub（5000M）与 1TB 外置盘（5000M）；`CONFIG_HIDRAW=y` 下 `/dev/hidraw0` 识别 Watchdata UKey。 | 后续顺带补普通 USB HID 键鼠与热插拔回退回归（非阻塞）。 | CP322; CP346 |
| S5 | USB-C DP 外屏 | 在机 | ✅ | — | `DP-1` 8.1 Gbps×2 lanes 3840×2160@60 与内置 DSI 120 Hz 同亮，热插拔同 boot 恢复无复位，逐 CRTC 色彩与 `DP-*` GPU gamma shader（`niri 758ee1bb`）均已实测。 | 后续按需补 HDMI 音频与长稳（非阻塞）。 | CP311; CP317; CP322 |
| S6 | 无线充电（磁吸手写笔） | 在机 | 🟡 | P1 | DTS 声明 CPS8601 `charger@41` 与 `CONFIG_CHARGER_TB522FU_PEN=m`，已合入 `y900/loom10`；尚无实笔满电截止复验。 | 新镜像上板复验吸附充电、满电 3 s/低电流截止与 24 h 复检。 | CP368; `e2539e91c` |
| S7 | 电量、充放电方向与有线充电 | 在机 | 🟡 | P1 | 基础有线充放电与 UPower 正常；`battmgr -110` 根因（`&i2c5`/SE5）已由 `#178` 修复；`y900-porting-services 1.0.0-26` 已含 `usb_input_limit()`、重协商 hold 存活与按实测供/电池反馈判断的旁路，配合 Dux 充电上限（50–100%，5 点回差）；`flash/arch/overlay/etc/modules-load.d/tb522fu.conf` 已把 `i2c_qcom_geni`/`wcd939x_usbss`/`pmic_glink*`/`ucsi_glink`/`qcom_battmgr` 移至 `qcom_q6v5_pas` 前（`ISSUE-2` 缓解）；ADSP 满电 PPS 循环重协商根因仍未闭合。 | 补 `1.0.0-26` 非 PD/5 V 与物理拔线、`PD_PPS` 实插回归；内核侧继续跟进 `ISSUE-2` 竞态与 ADSP 满电 PPS 重协商策略（[CHARGING.md](CHARGING.md)）。 | CP187; CP459; CP478; CP626; CP660; CP662; CP674 |
| S8 | 断电后硬件 RTC | 在机 | ✅ | — | PMK8550 SDAM `rtc-offset@60` nvmem offset + `RTC_HCTOSYS/SYSTOHC=rtc0`；`hwclock --systohc` 与跨重启硬件持久读回一致（非 NTP）。 | 变更 RTC DT/驱动后复验。 | CP319 |
| S9 | 温度监测与降频 | 在机 | ✅ | — | 54 个热区；`#190`（`y900-loom10-20261230-ipa4`）接入 16 个单核 80/85 °C `power_allocator` hard cap 与 GPU EM，满载热控正常（旧 102–105 °C 消除）。 | 保留热保护；长烤对比见 PF3。 | CP653 |

## 硬件 · 算力与传感器

| ID | 能力 | 设备 | 状态 | 优先 | 实测与边界 | 下一步或重开条件 | 证据 |
|---|---|---|---|---|---|---|---|
| P1 | Oryon 双簇调度与调频 | 在机 | ✅ | — | 6+2、SCMI schedutil、balanced，上限 3532.8/4089.6 MHz。 | 异构权重见 PF2。 | CP99 |
| P2 | Adreno 830 桌面与 3D | 在机 | ✅ | — | 2026-12-30 参考机已通过 `tb522fu-desktop-policy 20261230-1` 解除 Mesa 三包 `IgnorePkg` 并切至 ALARM `mesa` / `vulkan-freedreno` / `vulkan-mesa-implicit-layers 1:26.3.3-1`（含 A8xx autotune fence 泄漏修复 `MR !47597` / `ISSUE-4`）；`eglinfo`/`vulkaninfo`/`vainfo`/`ife980-fd-hw --gpu-selftest` 均通过。 | 注销/重启后运行中 `niri`/`dms` 完全切换新库；帧时见 UX7。 | CP37; CP662 |
| P3 | CDSP/HTP 普通用户按需计算 | 在机 | ✅ | — | 按需单元启停 15/15、热态 5/5；空闲 NSP 双域 off。 | 跨断电冷启见 AI1。 | CP80 |
| P4 | IRIS H.264/HEVC/VP9/AV1 解码 | 在机 | ✅ | — | 28 个文件、37 次播放通过；AVC High 10 软解后恢复。 | 新崩溃按片源排查。 | CP76 |
| P5 | IRIS H.264 High、HEVC Main 编码 | 在机 | ✅ | — | video16 短编码各 8 帧（256×192）；无 Main10 编码入口。 | 不代表 4K 连续录像已接入。 | CP77 |
| P6 | CAMSS 和 ISP 流生命周期 | 在机 | ✅ | — | 前后依次出帧，停流后 CCI、PHY、ISP 挂起，12 项带宽、LDO、MCLK 归零。 | 更换 DT/ISP 后复验。 | CP37 |
| X1 | 加速度与陀螺六轴 | 在机 | ✅ | — | libssc 各 38 样本，`org.mojito.Sensors` 可读。 | 计步与旋转见 SN2、SN3。 | CP78 |
| X2 | 环境光 ALS | 在机 | ✅ | — | 历史 13–41 lux 实测。 | 自动调光见 SN1。 | R/ssc/receipts/boot-full.log |
| X3 | 光感 RGB 通道 | 在机 | 🟡 | P2 | STK6B9X 独立 `rgb` 已枚举并有 1025 样本回包（非 ALS）。 | 核实 17 值字段定义与消费者。 | CP86 |
| X4 | ToF 接近 | 在机 | ✅ | — | 历史 near/far 返回。 | 不替代 C4。 | R/factory-gap-audit/inventory.tsv |
| X5 | 存在感知与 SAR | 在机 | 🟡 | P2 | ADS610x0 的 presence 1025 与 offbody 772 有回包；单查 sar 返回空。 | 核定原厂语义并单独查 SAR 条件。 | CP86 |
| X6 | 磁力计 | 未见 | ➖ | — | 原厂 sensor list 未列。 | 不做假指南针。 | R/factory-gap-audit/inventory.tsv |
| X7 | 气压计 | 未见 | ➖ | — | 仅通用配置，原厂枚举无。 | 有新实物证据再判。 | R/factory-gap-audit/inventory.tsv |

## 跨组件 · 稳定性、音频和传感器

| ID | 能力 | 设备 | 状态 | 优先 | 实测与边界 | 下一步或重开条件 | 证据 |
|---|---|---|---|---|---|---|---|
| PM1 | 锁屏、低功耗双击与双 DSI 灭亮屏恢复 | 在机 | ✅ | — | CP280/CP281 实指三次、实体侧键后重新布防，登录页与锁屏均验双路停钟、复亮与触控恢复，无需临时模块。 | 显示/触控/DT 变动时复验；整机挂起见 PM3。 | CP281 |
| PM2 | 合盖锁屏、掀盖点亮且保持锁定 | 在机 | ✅ | — | 用户实测确认；亮屏/先灭后合两次开盖均恢复原亮度且保持锁定。 | 不须重复合盖；整机挂起见 PM3。 | CP192 |
| PM3 | 系统挂起及长期唤醒 | 在机 | 🟡 | P0 | CP245 电池 RTC 5 s×20/20 通过；CP297 UnifiedPush 休眠补收通过；CP298 10 分钟 RTC `s2idle`（`success 11→12/fail 0`）仅耗 24 mAh；CP655 `#190`（含 DSI AHB suspend 修复 `fdb2c43d7`）RTC +120 s 唤醒（`121.576 s`、`success 0→1/fail 0`、锁屏与亮度恢复）。 | 补侧键/开盖唤醒及 1 小时/整夜耗电验收；deep 单列。 | CP245; CP298; CP655 |
| PM4 | 坏触摸帧和 IRQ 风暴恢复 | 在机 | 🟡 | 等待 | CP92 五档短测无风暴；CP199 四角工具主机/实机各 35 项通过；CP204 六计数均零。 | 后续可选补 10 轮四角测试与真实坏帧恢复（非阻塞）。 | CP204 |
| PM5 | 旁路供电及断线恢复 | 在机 | ✅ | — | `y900-porting-services 1.0.0-10~25` 实现协议感知手动旁路、PPS 重协商 hold 存活与 `usb_input_limit()`；`y900-charge on 20` 实测持有/自动释放通过，CP660 板端 `doctor` OK。 | 后续顺带补非 PD 实机与自然拔插回归。 | CP176; CP439; CP478; CP660 |
| A5 | 内放原厂五段 MBDRC 常开 | 在机 | ✅ | — | 声学 ABBA、连续换轨与 SKTune 拓扑分频复核通过。 | 改音频拓扑后重验。 | CP198; CP313 |
| A6 | 内放音色、限幅与外放旁路 | 在机 | 🟡 | P1 | `y900-dolby-dap 1.0.0-7`（13 profiles、空闲 SIGHUP 99 ms 热切、可选 `loud` 后处理、`y900-audio-firmware 1.0.0-10` bc25 `+7.74 dB`）与 DMS 控制中心场景瓦片已上线；用户确认当前 `loud-landscape + post=loud` 可用，StockDAX 保留回退。 | 原厂 SPL/独立音圈标定与更多主观听感按需补（非阻塞）。 | CP434; CP475; CP633 |
| A7 | 低功耗人声检测和中文唤醒 | 原厂 | 🟡 | P2 | 已取到原机 `speech.eai`，QC_ACD 图和注册包离线通过；未开启常驻监听。 | 待 PM3 长稳后再接 VA 与 q6apm-lpi。 | CP207 |
| SN1 | 环境光自动亮度 | 在机 | 🟡 | P1 | 用户确认生效；登录自启、手动接管、恢复、退出还原已验。 | 后续补升降光防振荡与锁屏细节。 | CP101 |
| SN2 | 重力旋转及转场 | 在机 | 🟡 | 等待 | 六轴可读，duxZones 软件四向切换通过。 | 补手持四向转动与方向锁逐帧对照。 | CP201 |
| SN3 | 实际步数 | 在机 | ⏳ | 等待 | 已有计数接口，静止 0；尚未做实走测试。 | 补实走、静止对照。 | CP78 |
| SN4 | 机身音量键随横竖屏换向 | 在机 | ✅ | — | 四向短/长按已验，外接键盘不反转。 | 改输入路径后复验。 | CP205 |
| PF1 | niri 内存长稳 | 在机 | 🟡 | P2 | 同一进程 41.5 分钟两段空桌面 PSS `176613→175470 KiB`；旧 Mesa 27 devel（2026-12-13）及 `26.3.2` 受 A8xx autotune fence 堆泄漏影响（`ISSUE-4`），参考机已装 `mesa 1:26.3.3-1`。 | 注销/重启后在 `mesa 1:26.3.3-1` 下补持续亮屏交互长稳复验。 | CP158; CP662 |
| PF2 | 异构容量和能效调度 | 在机 | 🟡 | P2 | `#190` 实载 TEO、RT clamp、EM、PPD `0.30-16` IPA（balanced 2 W、55°C 启动/60°C 目标）；`scx-scheds-y900 1.1.5-2` 无 ordering cycle（默认仍 EEVDF）；保留原厂 1792/1894 capacity 权重。 | 后续补 EAS 选核与功耗对照。 | CP623; CP626; CP653 |
| PF3 | 平衡档 SoC 热点温控 | 在机 | 🟡 | P1 | 撤回与 ADSP 冲突的 `xo-therm` ADC 方案后，`#190` + PPD `0.30-16`（balanced 2 W、55°C 启动/60°C 目标、16 单核 80/85°C `power_allocator`、GPU EM）。旧 `0.30-15` 的 250 mW/45°C 启动在常态 48–50°C 会持续限频，已弃用；`0.30-15` 历史 8 核满载 balanced `59.1/58.1°C`（hot `73.6°C`）、performance hot max `84.9°C`、glmark 150s GPU max `73.8°C`（消除旧 102–105°C）保留为校准记录。 | 补跨启动与充电长烤稳态对比。 | CP622; CP653 |
| IRQ1 | GPU SMMU 中断表 0292 | 在机 | ✅ | — | GPUCC 前整表修正，GIC 706/710/711 分组正常，GLES 通过。 | 变更内核/时钟顺序后重验。 | CP180 |
| IRQ2 | SoundWire 核心触发类型 0280 | 在机 | ✅ | — | GIC 187/793 Edge、817 Level，六路与双麦释放后总线休眠。 | 不代表深睡/起录/保护。 | CP179 |
| DSI1 | 双 DSI 首次上电：PLL 路由上游备查 | 在机 | ⏸️ | P2 | 上游 Y700 Gen4 修复首次启用 PHY 有背光无图像；非 Y900 实测。 | 更新显示内核时对照 `lumag/msm ad98aa1f1119`。 | CP106 |

## 跨组件 · 桌面、安全和媒体

| ID | 能力 | 设备 | 状态 | 优先 | 实测与边界 | 下一步或重开条件 | 证据 |
|---|---|---|---|---|---|---|---|
| UX1 | 四角触摸调宽 | 在机 | ✅ | — | 平铺、无遮挡浮窗、双指取消与两档缩放已验。 | 遮挡与实体鼠标另验。 | CP37 |
| UX2 | 边缘横向滚列不抢焦点、设置简中 | 在机 | ✅ | — | 用户确认；81 项定向测试与设置页核对通过。 | — | CP77 |
| UX3 | 皮套与键盘识别、自动弹收 | 在机 | 🟡 | 等待 | UART 心跳与无实体键盘自动呼出已验；Dock 打开抽屉不抢搜索框。 | 同启动补真键盘插拔切换验证。 | CP194 |
| UX4 | 虚拟键盘双区调整、输入和显示 | 在机 | 🟡 | 等待 | QQ 已由用户确认；niri `-10` + Dux 7.14 + 键盘 `-14` 上板后，Thorium 浏览器 8/8 与自建 Android EditText 均严格零遮挡、首次订阅无 WARN；贴底空格上拖不再误触概览；`dux-plugin-virtualkeyboard` 已内置更新版 `libduximefocus.so`（跳过 `wayland_v2`）。 | 仅余真人手指长稳与逐帧数据（非阻塞）。 | CP226; CP227; CP660 |
| UX5 | Dux 重启首开、Dock 两端点按 | 在机 | ✅ | — | 首次开关成功、两端完整圆环。 | 动画节拍见 UX6/UX7。 | CP79 |
| UX6 | 抽屉同源开合与命中淡入淡出 | 在机 | 🟡 | P1 | 圈尾消退 0–18 ms，开合与回收再开已通；CP492–497 复测 launcher 首帧 92 ms、关闭 186 ms。 | 继续压缩冷开与重算长帧。 | CP183; CP497 |
| UX7 | 120 Hz 抽屉滑动与桌面帧调度 | 在机 | 🟡 | P0 | 3× 日用：收键盘 113–120 fps、开键盘 82–94 fps、半宽 100–102 fps；CP634–643 持续排查监视器首滑与全宽帧率。 | 分开验局部模糊与全宽窗口调度。 | CP208; CP643 |
| UX8 | Dux 顶栏亮度菜单：自动亮度 + 注视不息屏 | 在机 | ✅ | — | 亮度开关/间隔/曲线/暂停与注视不息屏开关及释放延迟已合入源码并实测。 | 改布局后复核触摸。 | CP125; `cae001ca7` |
| UX9 | PowerUsageMonitor 弹窗内的旁路供电 | 在机 | ✅ | — | 仅合格连接可开，触摸启停与失联撤销已实测。 | 实拔边界见 PM5。 | CP176 |
| UX10 | 交互负载下的特效、调度与热约束 | 在机 | 🟡 | P1 | niri 模糊缓存、半分辨率中间层与限时加速已上机，持续比对帧时与功耗。 | 分开决定常开项。 | CP118; CP639 |
| UX11 | 过渡动画动态分辨率与原生还原 | 在机 | 🟡 | P2 | 250 帧回归通过，超预算降 2× 静止回 3×。 | 补充减弱动画与常开收益对照。 | CP138 |
| UX12 | Dux 设置平铺与触摸首开 | 在机 | ✅ | — | 主设置窗改为平铺，首开免加载不可见页；点击/搜索/切换已验。 | 列表长帧见 UX7。 | CP202 |
| UX13 | 全屏手势独占热区与主色预览 | 在机 | ✅ | — | niri `-10` 独占已绑定边角，Dux 7.15 拖动按实际宽度着色；3× 各档像素与透传通过。 | 改绑定规则后复测。 | CP233 |
| UX14 | 控制中心部件触摸选中与调大小 | 在机 | ✅ | — | 用户实指确认已修好并关闭；点选、缩放、保存与两指操作均验。 | — | CP233 |
| UX15 | 中转站与 X11、Wayland 跨应用拖放 | 在机 | 🟡 | P1 | niri `-11` 原生 ghost、Dux Files 长按拖出→peek→落卡及 QML 26/26 通过；shelf→外部 Qt/X11 已验。 | 补外部 X11→shelf 实机双向。 | CP242; CP419 |
| UX16 | 桌面与锁屏空白双击锁定熄屏 | 在机 | ✅ | — | 实机触摸注入：桌面先锁后灭，锁屏空白可灭，唤醒仍锁定，控件/多指不误触。 | 改输入层后复验。 | CP282 |
| UX17 | 向双击落点收拢的熄屏渐隐 | 在机 | ✅ | — | 正常/减少动效分别 30/0 次帧缓冲切换，取消与复亮通过。 | 换渲染后端后复验。 | CP282 |
| UX18 | 锁屏重力旋转过渡 | 在机 | ✅ | — | 四向变换与两次中途反向连续合成，静止停止；EGL 回归通过。 | 改锁面路径后复验。 | CP282 |
| UX19 | Plymouth 开机动画与原厂 Lenovo banner | 在机 | 🟡 | P2 | `y900-plymouth-theme 1.0.0-1`（纯黑 OLED 底、545×680 逻辑/DeviceScale=2 + 原厂红底白字 banner）单次重启通过（9.44 s 启动、14.03 s 退出、无报错）；`1.0.2` 改为原生 3840×2560 1:1 帧（DeviceScale=1）并含 1.0.1 无 splash 参数图形启动修复，已构建待上板目视复验。 | 待用户目视确认 `1.0.2` 动画与 banner 尺寸。 | CP648; `y900-local-2026-12-31.1` |
| AI1 | HTP 跨冷启动可用 | 在机 | 🟡 | 等待 | 两次系统重启各 20 项通过。 | 补完全断电冷启同组复验（非阻塞）。 | CP92 |
| AI2 | Gaze 真实推理链调用 HTP | 在机 | 🟡 | P1 | 三模型 HTP 合成样本对照通过；日用认证仍走 CPU。 | 实机对比识别精度、冷启与功耗后再切。 | CP125 |
| AI3 | 唤醒后按需使用 NPU 中文转写 | 在机 | ⏳ | P2 | WowType NPU 源码与 runtime 已公开，尚未完成系统级定量评测。 | 用公开普通话短句对照 HTP 与 CPU 时延/功耗。 | CP206 |
| SEC1 | 原生 TPM 2.0 与可信启动度量 | 在机 | ⏸️ | 等待 | **非阻塞项**（已从旧「阻塞」调为「延后」）：QTEE 有响应但 UID 81 无对象、QSEECOM 查名 `-2`、无 `/dev/tpm*` 节点；本 SKU 未提供官方 TPM 服务。HWKM 与 Gaze 刷脸已独立可用。 | 仅在本 SKU 出现官方 TPM 服务或独立 TPM 硬件后重启验收。 | CP209 |
| SEC2 | Gaze GTK 设置与授权 | 在机 | ✅ | — | `gaze-y900 0.6.2-6` 已通过 `pacman -U` 安装校验（`Qkk` 45/0）；前摄预览与转头方向正确。 | — | CP188; CP658 |
| SEC3 | 首次密码登录，随后仅 Dux 锁屏刷脸 | 在机 | ✅ | — | 用户已完成真人识别验收，HWKM 封存、`pam_gaze_session.so` 挂接 `/etc/pam.d/greetd` 第 6/9 行；`dux-greeter-git 2.2.0.r19.gba31180c-1` 已上板并通过 `guard verify`。 | 不用于开机/sudo；下次 greetd 密码登录自动解锁 `gazed` 模板。 | CP204; CP658; CP660 |
| HDR1 | mpv 全屏 PQ 视频 | 在机 | ✅ | — | PQ 触发 10 bpc、BT.2020、EOTF 2 与 IPC；SDR 退窗还原。 | 面板测光见 D6。 | CP39 |
| HDR2 | Chrome（Thorium）原生静图 HDR | 在机 | ⏳ | P1 | 验收对象已由 Firefox 切至平板 Thorium（已装），旧 Firefox/AVIF SDR 仅作参考。 | 在 Thorium 实开 HDR 静图核对 10 位纹理与 KMS 输出。 | CP316 |
| HDR3 | 独立查看器 Ultra HDR | 在机 | ✅ | — | 6 张增益图与 PQ AVIF 经 hdrview 实测 PQ，退出回 SDR。 | 默认应用见 G5/G6。 | CP150 |
| V1 | PiliPlus 日常入口与硬解换源 | 在机 | ✅ | — | 多片源换源、1080p H.264 弹幕跟随与硬解零丢帧已验。 | 4K/长期负载另计。 | CP158; CP628 |
| V2 | Firefox 音乐前台占用 | 在机 | 🟡 | P2 | 可见/隐藏/恢复三段单核占用 93.43/14.05/107.87%，IRIS 无增量。 | 分离页面脚本与重绘开销。 | CP77 |
| V3 | PiliPlus 左侧亮度、右侧音量 | 在机 | ✅ | — | 合成触摸验左侧背光、右侧音量、中区全屏与手动接管通过。 | 升级播放器后复核手势。 | CP201; CP628 |
| APP1 | Miyu ARM64 安装及 OMP 模型接入 | 在机 | ✅ | — | 用户级核心与 TUI、托盘和默认模型单轮通过。 | 增减模型后重映射。 | CP201 |
| APP2 | 时钟闹钟与休眠 RTC 唤醒（GNOME Clocks fork） | 在机 | ✅ | — | 工作日节假日跳过、响铃窗口/音频与真实 `s2idle` `pm8xxx_rtc_alarm` IRQ 250 唤醒（109.85 s，无重启）均已实测通过。 | 2028+ 节假日按需更新；锁屏前后台行为另核。 | CP348 |
| APP3 | kitty 触控标题栏标签页（Y900 fork） | 在机 | 🟡 | P1 | `kitty 0.51.1-4`（`KIDult2226/kitty`）已装，`tab_bar_min_tabs 999` 标题栏内绘制标签页、长按/双击改名/新建可用。 | 待用户实指验收窄窗/浅色主题与 quickterminal。 | CP353–355 |

## 跨组件 · DroidLoom 和图库

| ID | 能力 | 设备 | 状态 | 优先 | 实测与边界 | 下一步或重开条件 | 证据 |
|---|---|---|---|---|---|---|---|
| DL1 | 登录后运行、代理与微信平板模式 | 在机 | ✅ | — | 平板登录、400 dpi、GMS 与专用代理运行正常；框架 480 dpi / 微信资源 585 dpi。 | 重装后核对启动时点与路由。 | CP215 |
| DL2 | 微信公众号加载 | 在机 | ✅ | — | 应用级兼容路径实测重进、滚动与返回，用户确认。 | 不外推全部小程序。 | CP53 |
| DL3 | 窗口返回键贴边和触控 | 在机 | ✅ | — | 3×/2.5× 触控、边缘与取消通过；中文标题栏与 dark palette 实拍匹配，inotify 监听已就绪。 | 改标题栏布局或缩放后复验。 | CP154; CP225 |
| DL4 | 主目录五类文件双向可见 | 在机 | ✅ | — | 图片/下载/文档/视频/音乐双向读写改删通过。 | 不扩大应用权限。 | CP86 |
| DL5 | Linux 与 Android 双向分享 | 在机 | ✅ | — | 两向单图、文本、多件实收且 URI 权限回收正常。 | — | CP94 |
| DL6 | 应用按需网络定位 | 在机 | ✅ | — | 实收非模拟位置，撤权后线程归零。 | 非卫星定位。 | CP93 |
| DL7 | Android 原生 HDR | 在机 | 🟡 | P1 | 显式 PQ 静图/动态序列贯通 Android→DMA-BUF→niri→KMS 并退回 SDR。 | 补普通应用自动协商与 HEVC Main10。 | CP154 |
| DL8 | 原神阴影方块闪烁排查 | 在机 | ✅ | — | `droidloom v0.1.0-69`（Mesa 26.3.3 IR3 gen>=8 FP32 MAD→ALU delay +1）上板修复，正式检查 59.792 FPS（noise -0.044%）；上游跟踪 Mesa MR `!47871` / DroidLoom `#220`。 | 跟踪上游合并后撤销本地补丁。 | CP645–652 |
| DL9 | Android Activity Embedding 与 Settings 双栏 | 在机 | ✅ | — | Settings 同 task `isEmbedded=true` 实屏双栏通过。 | 仅对自带规则/属性应用生效。 | CP220 |
| DL10 | DroidLoom 合成稳定性与 Monet 取色 | 在机 | ✅ | — | 恢复 SkiaGL 后 RenderEngine crash=0；CP658（`droidloom 5e7ffa9`）修复 `droidloom-monet-overlay.path` 双监听撞限频问题，连发 7 次启动 PASS、Android `[x] com.android.shell:DroidloomMonet` / `#ff9d6e1a`、`0 failed units`。 | 真实换壁纸自然复验。 | CP362; CP593; CP658 |
| DL11 | adaptive 图标 `config_icon_mask` 与 `droidloom-gui` | 在机 | ⏳ | 等待 | `droidloom-y900-icon-overlay 1.0.0-1` 与 `droidloom-gui 0.1.0-71` 已纳入 `y900-device-support-20261230`。 | 重启 DroidLoom 后目视核对图标与管理窗口。 | CP372 |
| DL12 | DroidLoom 输入与 `system_server` 稳定性 | 在机 | ⏳ | 等待 | `droidloom-y900-inputflinger 1.0.0-1` 已纳入 `y900-device-support-20261230`。 | 重启 DroidLoom 后验证 cell 映射新库及长稳无 `RefCell already borrowed`。 | CP378 |
| DL13 | DroidLoom 通知铃声与本地铃声同步 | 在机 | ✅ | — | `droidloom-y900-notification-sound 1.0.0-3` 自动恢复 `cell.json` override 并同步宿主铃声，恢复默认 `Information_dialog` 后用户确认正常。 | 手动改 Android 系统默认音会同步影响“跟随系统”应用。 | CP605 |
| DL14 | DroidLoom 内存控制与原厂机制对照 | 在机 | 🟡 | P1 | `MemoryLimiter 768/512` 与真实 LMKD、`ebpf-freezer` 后台冻结回收已验证。 | 待合并 `0017` MicroG 补丁与 FTRACE/BPF 内核配置进主线。 | CP588–592 |
| DL15 | DroidLoom 音频直通宿主桌面音效 | 在机 | 🟡 | P1 | 宿主侧 DAP `1.0.0-7` 用户确认可用（StockDAX 回退保留）。 | 补 DroidLoom Android 实播听感、旋转联动与麦克风路径验证。 | CP420; CP434; CP633 |
| DL16 | DroidLoom 剪贴板中文路径与 superdrag 精确内容 | 在机 | 🟡 | P2 | `droidloom-superdrag 1.0.0-20` 已修 UTF-8 中文路径（无 `%E4...`）与图片 `exact=image` 回归。 | 按需补 QQ/微信 `TextView` exact 回归（不阻塞发布）。 | CP454; CP469 |
| G1 | 图库默认拍摄日期时间线 | 在机 | 🟡 | P1 | gThumb EXIF 优先、按日期倒序与打开返回已验。 | 补无 EXIF 时间回退与异常文件。 | CP155 |
| G2 | 仅非空图册、封面与计数 | 在机 | 🟡 | P1 | 目录增删与刷新后非空图册和计数更新。 | 补最新封面、重名与失联恢复。 | CP155 |
| G3 | 本地人物分组 | 在机 | ✅ | — | 公开测试照片前台分组、拆分、撤销、删除通过。 | 仅认分组链路。 | CP155 |
| G4 | 场景分类、后台按需与批处理 | 在机 | 🟡 | 等待 | 53 图 CPU/HTP 首选一致（命中 40、前五 52），HTP 提速约 4–5×，退出归零 cDSP 休眠。 | 整机能耗待独立电表（非阻塞）。 | CP204 |
| G5 | gThumb 内原生 Ultra HDR | 在机 | 🟡 | P1 | 增益图 JPEG 与 PQ AVIF 窗口/全屏/退出回 SDR 已通。 | 面板测光按需补（非阻塞）。 | CP153 |
| G6 | dux-gallery 原生 HDR/触控/NPU | 在机 | 🟡 | P1 | `0.1.1-1` 已实机 14/14 PASS（`npu:qnn-htp`、`DSI-1` Auto/On/Off、`pq_hdr.avif` `hdr_active=true` + AB4H dmabuf）；公开 `dux-wayland-v0.1.2` 已发布。 | 板端待从 `0.1.1-1` 升 `0.1.2-1`，另留真实手指连续横滑与测光。 | CP425; CP523; CP614 |

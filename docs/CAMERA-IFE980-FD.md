# Y900 IFE980 FD 硬件 ISP 与三摄 3A 工具

[返回 Y900 线](Y900.md) · [硬件能力矩阵](HARDWARE-MATRIX.md)

SM8750 的 IFE0/1/2 Full 路径（`qcom_camss` IFE980 FD）已合入 `KIDult2226/linux` 分支 `y900/loom10`，配套用户态 3A/标定工具与三摄切换 smoke 位于公开仓库 [`packages/y900-fd-3a/`](../packages/y900-fd-3a/README.md)（`0.1.11-1`，与公开 release [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) 一致）。Qualcomm IPE 常驻预览与全分辨率 still 前端源码位于 [`packages/y900-ipe-3a/`](../packages/y900-ipe-3a/README.md)（源码已同步至 `0.3.8-1`，安装后默认启用 IPE 预览 Mode1，`disable-preview` 一键回退 FD；公开 release `y900-device-support-20261230` 当前仍附带 `0.3.7-6`，待下次 release 刷新）。

## 内核侧（`y900/loom10`）

- **`qcom-jenc`**：SM8750 硬件 JPEG M2M 编码器驱动（`CONFIG_VIDEO_QCOM_JENC=m`，`/dev/video0` `qcom-jpeg-enc`），独立于 IFE980 FD，不打开时无副作用。
- **IFE980 FD 捕获路径**（`camss-vfe-gen4.c` / `camss-vfe-980-fd.c`）：VFE0/1/2 的 PIX 输出经 CSID IPP pad、动态 NV12 写主；前端支持 LSC502、ABF451、CC131、GLUT160、CST120（BT.601 full-range）。没有 ASF/GTM/LTM（属于 IPE），锐化需 provider/GPU 后处理或未来 IPE 路径。
- **OV13B10 原厂 BGGR 相位**：驱动通过 `V_WIN_OFFSET+1` 暴露 `SBGGR10`，匹配原厂标定与 FD 固定 BGGR 前端；可回退到原 GRBG。

### 实验开关与安全默认

合并后的 `y900/loom10` 模块参数默认值仍为 `ife980_fd=0` / `y900_bggr=0`，保持单独装内核时与 Braun RDI 兼容；`y900-fd-3a 0.1.2-1` 包会安装 `/etc/modprobe.d/90-y900-camera-fd.conf` 和 `/etc/systemd/system/y900-camera-broker.service.d/10-fd.conf`，重启后把 IFE980 FD 设为 broker 默认后端。模块参数仍可用 `ife980_fd=0` / `y900_bggr=0` 覆盖调试。

| 模块参数 | 内核默认 | FD 后端启用值 |
|---|---|---|
| `qcom_camss.ife980_fd` | `0`（关闭） | `1` |
| `ov13b10.y900_bggr` | `0`（GRBG） | `1`（SBGGR10 + 行偏移） |

手工启用方式（或由 0.1.2 包提供，重启生效）：

```sh
printf '%s\n' \
  'options qcom_camss ife980_fd=1' \
  'options ov13b10 y900_bggr=1' \
  | sudo tee /etc/modprobe.d/90-y900-camera-fd.conf
sudo reboot

cat /sys/module/qcom_camss/parameters/ife980_fd   # Y
cat /sys/module/ov13b10/parameters/y900_bggr      # Y
```

回退 Braun：删除 `/etc/systemd/system/y900-camera-broker.service.d/10-fd.conf` 与 `/etc/modprobe.d/90-y900-camera-fd.conf`，`systemctl daemon-reload` 后重启。

三摄路由（媒体链接由 `run_fd_calib.sh` 按需建立，退出时恢复默认禁用）：

| 摄像头 | 角色 | CSIPHY → CSID → VFE | 输入 → 输出 |
|---|---|---|---|
| `sc820acs` | 前摄 | CSIPHY3 → CSID1 → VFE1 (`/dev/video8`) | 3264×2448 → 1632×1224 |
| `ov13b10` | 后主（`tb522fu_rear_capture`） | CSIPHY2 → CSID0 → VFE0 (`/dev/video4`) | 4208×3120 → 1402×1040，GT9772B VCM AF 0..512 |
| `ov02b10` | 后副 / 微距 | CSIPHY5 → CSID2 → VFE2 (`/dev/video12`) | 1600×1200 → 800×600，物理倒装默认 `ROTATE=180` |

## 用户态工具（公开 `packages/y900-fd-3a/`；预编译包见公开 release）

源码/开发包 `y900-fd-3a 0.1.11-1`（`local-source`，配方内直接 vendor C 源码、推导的标定头文件、脚本和文档，无 vendor `.so`/模型；`fd_route.sh`/`run_fd_calib.sh` 通过 `media-ctl` 发现 `qcom-camss` 媒体设备以兼容静态相机 DT；0.1.11 起 `qcom-jpeg-enc` 通过 `/sys/class/video4linux` 名称查找，不再盲扫打开 `/dev/videoN`）：

- `ife980_fd_3a.c` + `y900_fd_calib.h` → `/usr/bin/ife980-fd-3a`
  - 原厂 tuned 推导的 AWB locus、8 档 CCM、4 档 17×13 LSC mesh（150 K LSC 滞回）
  - AE + AWB 闭环、`V4L2_CID_VBLANK` 低光曝光扩展（默认上限 50 ms）、10 ms 半周期对齐
  - GT9772B CDAF 粗/细扫描，逐点 FOM 日志
  - NV12 输出、`--rotate 180`（Y 与交织 UV 都正确旋转）
- `run_fd_calib.sh` → `/usr/lib/y900-fd-3a/run_fd_calib.sh`
  - 单摄媒体路由、格式/链接建立与退出清理；检查两个模块参数已启用，未启用时明确报错
  - 环境变量：`FRAMES`、`AF`、`MAX_EXP_MS`、`Y_TARGET`、`LIFT`、`CONTRAST`、`ABF`、`ROTATE`、`IN_W/IN_H/OUT_W/OUT_H` 等
- `run_fd_multicam_smoke.sh` → `/usr/lib/y900-fd-3a/run_fd_multicam_smoke.sh`
  - `sc820acs → ov13b10(AF) → ov02b10 → sc820acs` 四段各自新进程，校验输出与每段退出后无动态 `[ENABLED]` 媒体链接
- `compare_frames.py` → `/usr/lib/y900-fd-3a/compare_frames.py`
  - 主机侧 padded NV12 自动 bpl（1664/1408/832）与 YUYV 对比、full/limited range、`--rotate 180`、离线 `--sharpen/--sigma` 评估；需要 Python `numpy`/`Pillow`
- `test_host.sh`（源码树）：host 编译 + `--selftest` + aarch64 交叉编译 + padded NV12 回归
- `ife980_fd_hw.c` + `fd_gpu.c` + `fd_route.sh` → `/usr/lib/y900-fd-3a/ife980-fd-hw`（0.1.6 default provider）
  - 通过继承的 `SOCK_SEQPACKET` fd 实现 Braun session 协议（Open/Focus/Shoot/Release/Controls/Close），复用 `ife980_fd_3a.c` 的 3A/标定核心，把 NV12 转 BGRA（前摄镜像、OV02B10 旋转 180°）写入 4 槽共享帧环；0.1.6 预览默认优先通过可选 `libgbm` 打开 `/dev/dri/renderD128..135` 走 EGL GBM，失败再退回 Mesa surfaceless，最后回退 CPU（EGL/GLES2/GBM 均 `dlopen` 加载，软件渲染器拒绝），在 GPU 上同时做 luma coring unsharp + 8-tap 局部基色 LTM-like 局部对比 + GTM-like 影调曲线
  - `Shoot`：停预览 → `fd_route.sh fmt` 切 VFE PIX 到 native-4 全分辨率 → `a3_reapply` → 多帧 3A → MNDS 4px 填充到 16 对齐 native 宽度 → **0.1.6 Freedreno GPU 全分辨率 still 后处理**（5×5 双边 Y 降噪 + 3×3 UV 色度降噪 + LTM-like/GTM 影调 + coring unsharp；shader 输出 Y/U/V 通道，CPU 只拷入 NV12，不再做空间滤波）→ qcom-jenc 硬件 JPEG（失败回退 libjpeg-turbo）→ 恢复预览；实测输出 ov13b10 4208×3120、sc820acs 3264×2448、ov02b10 1600×1200
  - 0.1.2/0.1.3 包安装默认 broker drop-in（`Y900_BROKER_HW_CMD=/usr/lib/y900-fd-3a/ife980-fd-hw`）与 modprobe 文件；可删两文件重启回退 Braun。`Y900_FD_SHARPEN/LTM/TONE/GPU/LIFT/CONTRAST/ABF/Y_TARGET` 可调；0.1.3 修 `run_fd_calib.sh` 对 `tb522fu_rear_capture` 固定 SBGGR10 的检查；0.1.6 把缺少的 ASF/GTM/LTM 以用户态 GPU 预览 + GPU still 等价阶段补齐（`Y900_FD_GPU=0` 同时禁用 preview/still GPU 仅作调试回退；`Y900_FD_GPU_FORCE=1` 允许软件 EGL 仅调试）。
  - 0.1.1 曾在 `.23` 通过 Dux CLI/GUI、v4l2loopback `/dev/video42`、DroidLoom 共享路径与 Braun 回退验证（CP477）；0.1.2 `.25` 已安装，CP481/CP483 完成默认 FD boot、全分辨率 still、v4l2loopback、Braun 回退与 r46 动态 Iris record 验证；0.1.5 在 CP513/CP514 完成板端 Freedreno 预览（Adreno 830/GBM 20fps/CPU1.6%）与亮场三摄/同场 Braun 基线（FD still 偏软低对比）；0.1.6 host 回归通过：`HW_SELFTEST_PASS`、`FD_GPU_SELFTEST_PASS`（host radeonsi，含 still NV12 自测）、`AARCH64_BUILD_OK`、`HOST_TEST_PASS`，全分辨率 4208×3120 host GPU 单测 63ms；0.1.7 增加 dmabuf EGL API；0.1.8 常驻 provider 接入 VFE dma-buf→EGL 预览（失败回退 mmap CPU 上传）；0.1.9 修复多 EGL context 切换，板端连续两 session 验证 dma-buf 预览无 fallback（CP544/CP545）。

### 板端命令

```sh
# 所有相机客户端空闲后：
sudo /usr/lib/y900-fd-3a/run_fd_multicam_smoke.sh
sudo /usr/lib/y900-fd-3a/run_fd_calib.sh sc820acs
sudo env AF=1 /usr/lib/y900-fd-3a/run_fd_calib.sh ov13b10
sudo /usr/lib/y900-fd-3a/run_fd_calib.sh ov02b10
```

每份输出包含 `<sensor>.nv12`、`run.log`、`media-after-cleanup.txt`。测试结束应确认 `media-after-cleanup.txt` 内无动态 `[ENABLED]` 行，且 `braun`、`y900-camera-broker`、`tb522fu-camera-loom10` 均 active。

## Qualcomm IPE 预览与 still（公开 `packages/y900-ipe-3a/`，默认启用）

`y900-ipe-3a 0.3.8-1` 将 IFE980 FD 前端升级到 Qualcomm IPE 680 常驻 provider（`ife980-ipe-hw`）与全分辨率 still（累计 0.3.5 P0-A、0.3.6-2 默认参数、0.3.7 opt-in Stock 3A/P2/EEPROM/CAF_SEQ、0.3.7-5 冷启动预热、0.3.7-6 `ov13b10` 1400 宽/route 顺序修复，以及 0.3.8-1 动态预览 `VBLANK`、拍照等效长曝光降增益、高 ISO IQ、`P2_TUNING=1`/`EEPROM=1` 默认开启与 opt-in `DYN_ANR142=0`；当前公开 release `y900-device-support-20261230` 预编译包仍为 `0.3.7-6`，待下次 release 刷新）：

- **内核前置**：静态相机 DT 内核 `y900-loom10-20261226-ipe-phase1f`+（`qcom,camera` 静态节点、`camera_qcs9100` 自动加载、无需 `cam_ovl`）；`y900-loom10-20261227-ipe-phase4` 额外提供 `71-y900-cam-icp-no-uaccess.rules`（subdev `0600 root:root` 无 ACL）、`cam-icp1`/`cam-ofe` 绑定与 CPAS NRT 修复（`CPAS_START qstat 0x0=0`）。旧内核仍可用包内动态 overlay 路径，但需手动 `y900-ipe load`，安装钩子不会自动切 IPE。
- **默认启用与回退**：`.INSTALL` 在安装/升级时先检查静态相机 DT 且 `y900-ipe load` 成功，才写入 `/etc/systemd/system/y900-camera-broker.service.d/20-ipe.conf`（默认 Mode1：`Y900_IPE_DYN_IQ=1`、`Y900_IPE_TF241=0`）并重启 broker；`enable-preview` 失败会自动删除 drop-in 并重启回 FD。`sudo y900-ipe disable-preview` 一键回退 FD 并写 `/var/lib/y900-ipe/preview-disabled`，后续升级尊重该 opt-out 不再重新启用。`sudo y900-ipe status` 显示当前后端。
- **预览**：三摄常驻 IPE 预览约 19.5–20.6 fps（ov13b10 1402×1040/stride 1408、sc820acs 1632×1224/stride 1664、ov02b10 800×600/stride 832）；VFE dma-buf→EGL 零拷贝进 Freedreno GLES2，Freedreno 831 渲染。切摄、对焦（GT9772B VCM）与 still 后自动恢复预览均板端通过。
- **still**：`sudo y900-ipe still <ov13b10|sc820acs|ov02b10> <out.jpg>`（或 broker `Shoot`）走 3A 标定 → VFE 全分辨率零拷贝 → tuned HWL IPE → `qcom-jenc` DMABUF 硬编 JPEG，并按 VFE active 宽无损裁掉 padding：ov13b10 4204×3120、sc820acs 3260×2448、ov02b10 1596×1200（180° 正立）。still 默认同样为 Mode1，`--no-dyn-iq` 可回 Mode0。
- **动态 IQ**：`Y900_IPE_DYN_IQ=1`（默认）为色度中性化 + sc820acs 偏绿修复 + 首帧亮度护栏（mean luma 相对 Mode0 下降 >20% 自动回退 Mode0），`--no-dyn-iq` 选择冻结 HWL 的 Mode0；TF241 降噪默认关闭（当前单输入 HWL 自动禁用，待双输入 HWL）。
- **板端状态**（CP575–CP589，CP661）：0.3.3 安装自动启用 IPE 预览、三摄预览 20.41/19.51/20.65 fps、三摄 still 全 `rc=0`、护栏 6 次 83.2–105.7% 未回退；0.3.4-2（stable `y900-local-2026-12-27.2`）前摄 sc820acs still 镜像修复（NCC normal 0.4408→0.9975）、尺寸/方向正确（`rot=0 mir=1`），HNR/ASF/ABF 锐度提升且亮度护栏约 98–101%，ov13b10 自动 CDAF/ROI/AE hold 与提前打断位置恢复通过，三摄预览 ~19.6–20.6 fps、record `dropped=0`。**CP589 历史限制已闭环**：FD 回退时 `qcom-jenc` 在 `cam_cpas` 非活跃场景的 DMA 滞留（`SID=0x18a0`）已由内核 `phase4e-jenc-nrt`（#147）修复并回归（46/46 + P0-2 共 63/63，27/27 FD 硬编 8–46 ms，0 timeout/fallback），并包含在后续内核 release（如 `y900-loom10-20261227-ipe-p2-ofe-v2`）；`y900-ipe-3a 0.3.7-6` 另在 `ov13b10` 将预览活跃宽改为 1400 修复 Meishe 4 字节对齐斜切（CP604 板端验证）。`y900-ipe-3a 0.3.8-1`（CP661）默认开启 `DYN_VBLANK=1`（33.3/50.0/66.7 ms）、拍照等效长曝光降增益（`ov13b10` 125 ms / `sc820acs,ov02b10` 100 ms）、高 ISO IQ、`P2_TUNING=1`/`EEPROM=1`：同场景三摄实拍 `σ_mean(Y)` 降 28.3% / 41.0% / 38.3%（`ov02b10` `σ_MAD` 降 50%），`ov02b10-otp4` 首次实机加载通过（32B），零 fault。
- **仍待办**：`DYN_ANR142=0` 低中增益锚点重标定与高增益实测、`TF241` 双输入 HWL（`0xA000B` 根因已定论为 `images[11]`=`DS4Out` 需全尺寸，待 CamX 双输入 HWL）、`STOCK_3A=0` 2.2×–3.1× 过曝修复、OFE runtime probe 固件错误（`OFE_DM: Request based flush unsupported` / `Error status 0x000a0001`，不在当前成像主路径，pending）、sc820acs 高增益 AWB/噪声标定、`BAYER_WB=1` 下 sc820 顶灯高光比例观察（0.17%→4.23%）、2–3px 边缘微绿边 cosmetic pending。

## 验证状态

### 已完成（合并内核 `y900-loom10-20261225-batch` / `cda53d2e4` + `y900-fd-3a 0.1.0-1`；CP474）

- 单次 batch：release `y900-loom10-20261225-batch` 经 `self-update.sh` staging + 单次重启落板（Image `838942d2…`、boot `4eada02f…`）；`y900-local-2026-12-25.21` 经 `sync_release_repo.py --from-dir` + pacman 安装 `y900-fd-3a 0.1.0-1`、`droidloom-gui 0.1.0-71`（Qkk 0 altered）。
- 临时 `90-y900-camera-fd.conf` 开启 `ife980_fd=1`/`y900_bggr=1` 后：`run_fd_multicam_smoke.sh` 四段全 PASS（front sc820acs / rear_main ov13b10 / rear_sub ov02b10 rotate180 / front2 sc820acs，每段动态 media link=0，三服务 active）。
- `ov13b10 AF=1 FRAMES=130`：AF 单峰 `best=360`（coarse 720.55 / fine 722.76）；FINAL y=1983.1、exp=4762、gain=422、awb 1.607/1.751、ct=4211、lsc=1。
- `sc820acs` 负 lift/对比度/ABF 扫描（20 帧）：A(default) grad 6.40、B(-0.1/0.5/32) 5.19、C(-0.1/0.5/0) 5.87、D(0/1.0/16) 6.64 最优。
- 清理：删除 `/tmp/fd-*`、`/tmp/rel21`、临时 modprobe 配置；动态 link=0，三服务 active。证据 `private/build/tb522fu-loom7/cp91/camera-multicam/merged-batch/`。

### 已完成（候选内核 `y900-loom10-20261225-camera-multicam`；CP455-CP472）

- **明亮场景实拍（CP472）**：后主 OV13B10 4208×3120→1402×1040 `AF=1` 130 帧：AF 曲线单峰 `best=368`（coarse 343.69 / fine 351.81），Y mean/std 112.8/13.8，RGB 110.7/113.0/113.1，CCT 4192/lsc1，画面明亮清晰、色彩自然；前摄 SC820ACS 45 帧 Y 105.4/43.6、RGB 105.6/105.1/102.6、CCT 4315/lsc2，画面正常；后副 OV02B10 45 帧 `rotate=180` Y 105.3/12.3、RGB 105.3/105.1/102.4、CCT 3865/lsc1，画面明亮但约 30 cm 处仍散焦（固定微距，需 5–15 cm 复验）。同场景 Braun `duxcamera photo ov13b10` 仍欠曝（RGB mean≈50，p99 73），排除 FD media link 残留，需后续复测 Braun AE。
- 三摄 CSIPHY/CSID/VFE 路由与出帧：前摄 45 帧、后主全分辨率 130 帧 + GT9772B AF 曲线单峰、后副 45 帧。
- 前摄抬机/暗光实拍：LSC502 `G_EXT_CTRLS` 尺寸探测警告修复，S_EXT_CTRLS + mesh 启用成功，AWB/CCT 收敛。
- 低光 VBLANK 曝光扩展（SC820ACS `exp_max` 2496→3864，OV13B10 4762，OV02B10 1843）。
- OV02B10 物理倒装 180° 旋转输出正确。
- 四段三摄切换 smoke 全 PASS，每段退出后无动态 media link 残留；修复 `ov02b10` 视频节点为 `msm_vfe2_video3`。
- 前摄固定曲线扫描：`lift=-0.1/contrast=0.5` 对比度约 +10%；ABF clamp 0..100 修正；离线评估 `unsharp sigma=1.2 amt=0.8` 中心梯度 +42%（仅 provider 锐化参数候选）。
- 主机单测：`SELFTEST PASS` / `AARCH64_BUILD_OK` / `NV12_BPL_FULLRANGE_OK` / `HOST_TEST_PASS`。

### pending-board / pending-user

- **已完成的默认 FD boot（CP481/CP483）**：CHG 恢复重启 boot `08a91bcf…`；`.26` 安装 `dux-camera 0.1.0.r46.gcd138e8-1` + `y900-fd-3a 0.1.3-1`，Qkk 409/0 与 26/0 altered；broker `hardware y900-fd-hw`；三摄 full-res still 均 rc=0（ov13 4208×3120、sc 3264×2448、ov02 1600×1200，qcom-jenc capture~1.0–1.1s + encode 8–55ms）；v4l2loopback 20 帧 rc=0；`duxcamera record` 自动发现 `/dev/video20`（R46 修复 `/dev/video16` 漂移），H264 1632×1224/2033ms 与 1402×1040/1033ms 均 rc=0；Braun 回退实测成功并恢复 FD。
- **用户对光后补验**：暗场（Y≈5–18）下无法判定 luma unsharp 0.45 的真实观感/色彩与 `Y900_FD_SHARPEN` FPS/CPU；OV02B10 5–15 cm 固定微距近摄未复验。
- **登录态补验**：当前 greeter 无桌面 niri、`droidloomd` inactive；Dux GUI、WeMeet `/dev/video42` 真实通话、DroidLoom Camera2 及带音频录像待用户登录后补验。
- **0.1.5 板端画质基线（已完成，CP513/CP514）**：Freedreno 预览（GBM/Adreno 830/20fps/provider CPU 1.6%）与亮场三摄/同场 Braun 基线完成；FD 当前 CPU still 后处理偏软、低对比（ov13 梯度 1.58 vs Braun 3.46）。
- **0.1.6 GPU still 后处理（主机侧已完成，pending-board）**：`fd_gpu.c` 新增 Freedreno still shader（5×5 双边 Y + 3×3 色度 + LTM/GTM + unsharp，输出 NV12 通道供 qcom-jenc），`ife980_fd_hw.c` 默认走 GPU、CPU 仅作无 EGL/调试回退；host `FD_GPU_SELFTEST_PASS`（含 still 自测）、全分辨率 4208×3120 host GPU 63ms、`HOST_TEST_PASS`/`AARCH64_BUILD_OK` 通过；待板端确认 Adreno 830 全分辨率 still shader 编译/耗时/亮场视觉与 Braun 对比。
- **IPE 帧路径（已打通，opt-in；CP533–CP578）**：IPCLite TOC 消除 SYNX/DJManager；CONFIG_IO（14252B/73×112B 固件 ABI）+ ACQUIRE_DEV + HWL 生成 striping/IQ/CDM 后 `FRAME_PROCESS` 通过；三摄 tuned HWL still 与常驻预览已在板端验证（见上节 `packages/y900-ipe-3a/`）。仍待办：默认启用 IPE 预览、Phase 4 ICP1+OFE、subdev 权限规则与 CPAS_STOP 诊断。
- **按用户 2026-12-25 决策**：不再做 Braun 明亮外景 AE 复测；生产路线直接采用 IFE980 FD 硬件 ISP（降低 CPU/GPU 占用），最终目标取代 Braun。

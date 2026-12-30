# Y900 / TB522FU 音频固件与驱动输入

> 仅适用于 **Lenovo Y900 13（TB522FU，SM8750）**。这些文件来自该机型的原厂音频链，不是通用 Linux 固件，不含单机序列号、校准或用户数据。版权归 Lenovo / Qualcomm / Awinic 等原权利人所有，按原厂许可使用，不提供担保。

当前 `main` 与板端实装均为 **SKTune bc25 全 companion 拓扑**（`y900-audio-firmware 1.0.0-10`，`TB522FU-skt-tplg.bin` SHA-256 `8efa4d5a…`）。公开 release [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) 已同步该拓扑（包与 `y900-audio-firmware.tar.zst` 一致）。

## 文件清单

| 文件 | 大小 | SHA-256 | 用途 / 安装路径 |
|---|---:|---|---|
| `TB522FU-skt-tplg.bin` | 28,280 B | `8efa4d5add7b8e9f616320d116f0c7ffa68f3ed1ec786946736674d449541e08` | 板端选用拓扑（bc25341d，subgraphs `0xb00001bb`/`0xb00001c1`，DevicePP_Rx `ac000037`/`35`，SAL `0x4012` + SP_RX `0x49fb` + SPLITTER `0x418e` + vol_ctrl `0x4057`）；装到 `/usr/lib/firmware/qcom/sm8750/TB522FU-skt-tplg.bin` |
| `aw88461_acf.bin` | 4,112 B | `6cfebc681b481343c7b7505b1e956e7a3e1f1fefde57c8beec2e02ff4f3a5986` | AW88461 ACF（6 组 HDR_REG 与 6 组 MONITOR）；装到 `/usr/lib/firmware/qcom/sm8750/lenovo/tb522fu/aw88461_acf.bin` |
| `sp-bank.bin` | 32,712 B | `b086e43ffa631ab826640383a1f4a6b90f78f3511e46a53e107ce69bd235b3c4` | `q6apm` 驱动 `aw_bank.S` 的 SP bank 构建输入 |
| `sp-re.bin` | 48 B | `c84c1bb5a5804e55d32d8d9b52490903c85e72cbaeea8a01560b1f14ca568ed9` | `q6apm` 驱动 `aw_bank.S` 的 SP RE 构建输入 |

## 构建与安装

内核构建（`KIDult2226/linux` 已包含 `y900/audio/private/{sp-bank.bin,sp-re.bin}`，无需私有输入）：

```bash
Y900_AUDIO_INPUTS="$PWD/y900/audio/private" bash y900/build-kernel.sh
```

板端安装优先用公开 release 的 `y900-audio-firmware-1.0.0-10-aarch64.pkg.tar.zst`（或 `y900-audio-firmware.tar.zst`）；手动复制时：

```bash
sudo install -Dm644 audio/firmware/TB522FU-skt-tplg.bin /usr/lib/firmware/qcom/sm8750/TB522FU-skt-tplg.bin
sudo install -Dm644 audio/firmware/aw88461_acf.bin /usr/lib/firmware/qcom/sm8750/lenovo/tb522fu/aw88461_acf.bin
```

制作 rootfs 时，`flash/arch/make-firmware-overlay.sh` 会自动从本目录复制 `aw88461_acf.bin`。拓扑的 m4 源码在 `KIDult2226/linux` 的 `y900/audio/topology/`。

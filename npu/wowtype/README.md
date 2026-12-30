# `wowtype-npu` 源码、补丁与公开运行时

> 仅适用于 **Lenovo Y900 13（TB522FU，SM8750）** 的 QNN HTP NPU 与原厂 vendor 运行时。上游为 [Gloridust/WowType](https://github.com/Gloridust/WowType)（基线提交见 `UPSTREAM_COMMIT.txt`）；本地 NPU 补丁在 `patches/`。本目录不含用户数据、序列号或官方模型权重（模型需自行按原厂方式取得）。QNN/DSP/ORT 二进制遵循原权利人许可，仅供自有 Y900 使用，不提供担保。

公开交付拆成两部分：

- 本目录：`BUILD.md`、`PKGBUILD`、`patches/`（含 `tracked-changes-vs-de0aa926.patch`）、`UPSTREAM_COMMIT.txt`、`source-SHA256SUMS.txt`。
- 公开 release [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230)：
  - `wowtype-0.7.18-npu-source.tar.zst`（完整源码快照）
  - `wowtype-npu-runtime.tar.zst`（板端 `/usr/local/lib/wowtype-npu/{qnn,dsp,ort}` 运行时树）

当前 `wowtype-npu` 在分发清单中仍是 `manual`（没有自动构建的 `.pkg.tar.zst`），按 [`BUILD.md`](BUILD.md) 在工作站或 GitHub-hosted `ubuntu-24.04-arm` 容器构建；**禁止在 Y900 平板上编译**。模型 `wowtype_asr_masked.onnx` 不随仓库分发，按 `BUILD.md` 放进用户目录。

## 哈希

`wowtype-0.7.18-npu-source.tar.zst`：
`bb09b701b0ea604b9b313c2d89d42a1e04ef9a1b07c126c26d08781e7e0becd7`

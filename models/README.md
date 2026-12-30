# Dux Gallery TinyCLIP 模型

Dux Gallery 的 TinyCLIP 模型归档放在 [`KIDult2226/dux-gallery`](https://github.com/KIDult2226/dux-gallery) 自己的公开 release 里，不放进 `y900-porting` 的设备支持 release：

- Release：[`dux-gallery-models-v1`](https://github.com/KIDult2226/dux-gallery/releases/tag/dux-gallery-models-v1)
- 资产：`dux-gallery-models.tar.zst`（包含 `models/labels.json`、`models/vision.onnx`、`models/vision4.onnx`）
- SHA-256：`65243a9544ee9c942aa60e24f30b08115ea5dd71d0beb69e4912b1247a8dd9f1`

在 `dux-gallery` 仓库检出目录运行：

```bash
./scripts/install-models.sh --from-release
```

模型权重不提交进 git，也不塞进 pacman 包；许可与第三方声明见 `dux-gallery` 的 `THIRD_PARTY_NOTICES.md`。Y900 专用的 QNN HTP 运行时仍在 `npu/` 和公开 release `y900-device-support-20261230` 的 `y900-npu-runtime.tar.zst` 中。

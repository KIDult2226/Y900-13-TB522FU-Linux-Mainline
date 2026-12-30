# Y900 / TB522FU NPU（CDSP / HTP）脚本与运行时

> 仅适用于 **Lenovo Y900 13（TB522FU，SM8750）**。脚本检查 `/etc/tb522fu/board == lenovo-tb522fu`、`uname -r` 的 `*-tb522fu-loom10` 后缀与 `/dev/fastrpc-cdsp`，不含单机序列号。脚本采用 MIT 许可；二进制运行时和原厂库归原权利人所有，按原厂许可分发，不提供担保。

本目录与公开 release 一起交付 NPU 用户态链：

- 脚本与 unit（本仓库 `npu/`）：`y900-npu`、`y900-npu-app`、`npu-run`、`npu-status`、`activate`、`activate.template`、`install-npu-bundle.sh`、`systemd/y900-npu-{activate,revoke}@.service`。
- 二进制 artifacts（公开 release [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) 的 `y900-npu-runtime.tar.zst`）：`htp-check`、`libcdsprpc.so(.1)`、`libggml-htp-v79.so`、`fastrpc_shell_unsigned_3`，解压到 `/usr/local/lib/y900-npu/artifacts`。
- CDSP 固件：20 个 `cdsp*` 文件，在 [`firmware/npu/`](../firmware/npu/README.md) 及同 release 的 `y900-cdsp-firmware.tar.zst`。
- WowType NPU 源码与运行时：见 [`npu/wowtype/`](wowtype/README.md) 和同 release 里的 `wowtype-0.7.18-npu-source.tar.zst`、`wowtype-npu-runtime.tar.zst`。
- Dux Gallery 模型归档：归 `KIDult2226/dux-gallery` 的 `dux-gallery-models-v1`，不在此重复分发。

## 安装（仅 Y900）

```bash
# 1) CDSP 固件
sudo cp -a firmware/npu/cdsp* /usr/lib/firmware/qcom/sm8750/lenovo/tb522fu/

# 2) NPU 用户态运行时
curl -fLO https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/download/y900-device-support-20261230/y900-npu-runtime.tar.zst
sudo tar --no-same-owner --no-overwrite-dir --zstd -xf y900-npu-runtime.tar.zst -C /

# 3) 按 docs/REPRODUCE.md 2.9.1 安装与当前内核匹配的 NPU bundle（self-update.sh 会自动做这一步）

# 4) 验证
/usr/local/bin/y900-npu status --json
/usr/local/bin/y900-npu enable
/usr/local/bin/y900-npu run
```

`y900-npu-app` 只给子进程注入 HTP 环境变量，不污染全局环境。`activate.template` 和 `install-npu-bundle.sh` 与 `linux` 仓库 `y900/npu/` 同源，升级内核时优先用内核 release 自带的 companion 版本。

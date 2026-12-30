# Y900 / TB522FU CDSP（NPU）固件

> 仅适用于 **Lenovo Y900 13（TB522FU，SM8750）**。这些文件取自原厂 `firmware_mnt`，不是通用 Linux 固件，不含单机序列号或用户数据。版权归 Qualcomm / Lenovo 所有，按原厂许可使用，不提供担保。

本目录存放 20 个 `cdsp.*` / `cdsp_dtb.*` 文件，与 `linux` 仓库 `y900/npu/fw.sha256` 逐文件对应，也已登记进 [`flash/arch/firmware-manifest.tsv`](../../flash/arch/firmware-manifest.tsv)。生成 rootfs 时 `flash/arch/make-firmware-overlay.sh` 会自动把它们复制到：

```text
/usr/lib/firmware/qcom/sm8750/lenovo/tb522fu/
```

同内容打包在公开 release [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) 的 `y900-cdsp-firmware.tar.zst`。

## 校验

```bash
cd /usr/lib/firmware/qcom/sm8750/lenovo/tb522fu
sudo sha256sum --strict --quiet -c /var/lib/tb522fu/npu-<kernel-tag>/fw.sha256
```

激活脚本还会检查 `/etc/tb522fu/board == lenovo-tb522fu`、`uname -r` 后缀 `*-tb522fu-loom10` 和 `/dev/fastrpc-cdsp`。这些都是机型级检查，不含逐机字段。

用户态脚本和二进制 artifacts 见 [`npu/README.md`](../../npu/README.md)。

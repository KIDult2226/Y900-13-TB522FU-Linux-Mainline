# TB522FU firmware inputs for a complete first rootfs

`tb522fu-firmware-overlay.tar.gz` contains the 86 non-public-source entries in
`flash/arch/firmware-manifest.tsv`, captured read-only from the running
TB522FU's installed firmware tree. It is a deterministic device-family input
for the rootfs overlay builder; use it with:

```sh
./flash/arch/make-firmware-overlay.sh bundled /path/to/firmware-overlay
```

The archive is limited to manifest-listed firmware paths (ADSP, Qualcomm GPU,
Wi-Fi/Bluetooth, VPU and touch firmware). The board-family Wi-Fi `board.bin`
is included because the Y900 ath12k driver selects it; it is not a device
serial, MAC address, or user profile. Public audio ACF and CDSP/NPU files are
still sourced from `audio/firmware/` and `firmware/npu/` and are verified with
the same size/SHA-256 manifest. The archive does not include `/etc` settings,
per-unit calibration/EEPROM dumps, keys, face templates, identity values, or
user data.

The archive consists of vendor firmware whose copyright remains with its
respective rightsholders. Its inclusion makes the existing owner-dump workflow
reproducible for this board family; it does not grant rights beyond the
rightsholders' terms. The original extracted-vendor-directory input remains
supported.

`tb522fu-ssc-runtime.tar.gz` carries the TB522FU-family SSC daemon and shared
libraries, `sns_reg.conf`, static sensor registry/configuration, and ADSP
sensor plug-ins. It deliberately excludes the entire `sensors/state/` tree,
which contains live gyro calibration/persistence data. Build the rootfs
runtime overlay with:

```sh
./flash/arch/make-device-runtime-overlay.sh /path/to/runtime-overlay
DEVICE_OVERLAY_DIR=/path/to/runtime-overlay \
  ./flash/arch/make-rootfs.sh BASE OVERLAY FIRMWARE_OVERLAY IMAGE
```

SHA-256 of the SSC runtime source archive:

```text
7124b67a15f3eeb1b09faf9a4c5cc9ff4ce027628c3f9ebee67193f26ca00a01  tb522fu-ssc-runtime.tar.gz
```

SHA-256 of the source archive:

```text
2f284f87ab968909131bb6913f8636d66decc4293c7f61a24342548f52ea4e10  tb522fu-firmware-overlay.tar.gz
```

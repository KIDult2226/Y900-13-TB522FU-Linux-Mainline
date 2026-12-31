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
raw camera EEPROM/OTP, keys, face templates, identity values, or user data.
Verified functional factory sensor calibration is handled separately below.

The archive consists of vendor firmware whose copyright remains with its
respective rightsholders. Its inclusion makes the existing owner-dump workflow
reproducible for this board family; it does not grant rights beyond the
rightsholders' terms. The original extracted-vendor-directory input remains
supported.

`tb522fu-ssc-runtime.tar.gz` carries the TB522FU-family SSC daemon and shared
libraries, `sns_reg.conf`, static sensor registry/configuration, and ADSP
sensor plug-ins. The separate `tb522fu-sensor-factory-calibration.tar.gz`
contains 31 read-only inventoried factory-calibration records from
`sensors/state/registry`: all `*fac_cal*` entries and `ads610x_cali.dat`.
These are copied byte-for-byte and archive-hash pinned. The builder does not
copy the entire state tree: learned gyro bias/temperature tables
(`sns_gyro_cal_persist_s0*`, `sns_gyro_cal_table_s0*`), registry bookkeeping,
`parsed_file_list.csv`, and vendor logs remain runtime state.

Camera module EEPROM/OTP remains on the tablet and is read by the existing
`y900-ipe-3a` code at runtime (`7-00502`, `8-00503`, and `ov02b10-otp4`). The
parser consumes AWB/AF/LSC/PDAF calibration, zeroes its temporary buffer, and
does not log or package serial bytes. Raw camera EEPROM/OTP is not copied into
rootfs artifacts. Existing camera IQ/HWL and CC14 inputs remain unchanged.

Build the rootfs runtime/calibration overlay with:

```sh
./flash/arch/make-device-runtime-overlay.sh /path/to/runtime-overlay
DEVICE_OVERLAY_DIR=/path/to/runtime-overlay \
  ./flash/arch/make-rootfs.sh BASE OVERLAY FIRMWARE_OVERLAY IMAGE
```

SHA-256 of the SSC runtime source archive:

```text
7124b67a15f3eeb1b09faf9a4c5cc9ff4ce027628c3f9ebee67193f26ca00a01  tb522fu-ssc-runtime.tar.gz
```

SHA-256 of the factory sensor-calibration source archive:

```text
8e6f7bb8ce2a318369e9b6affab1d39add29ca02b720fe3cb767fe3c2d070d3a  tb522fu-sensor-factory-calibration.tar.gz
```

SHA-256 of the source archive:

```text
2f284f87ab968909131bb6913f8636d66decc4293c7f61a24342548f52ea4e10  tb522fu-firmware-overlay.tar.gz
```

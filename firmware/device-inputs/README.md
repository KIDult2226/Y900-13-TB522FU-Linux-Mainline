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
keys, face templates, identity values, or user data. Functional camera module
calibration is handled separately below with its known serial field redacted.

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

`tb522fu-camera-module-calibration.tar.gz` preserves the actual read-only
NVMEM/OTP bytes from `7-00502` (OV13B10, 8192 B), `8-00503` (SC820ACS,
4096 B), and `ov02b10-otp4` (32 B). The OV13B10 serial field at `0x1840..0x184f`
is zeroed; every other byte is retained, including opaque tails that may hold
defect or additional calibration tables. The existing `y900-ipe-3a` continues
to read physical NVMEM at runtime, parse AWB/AF/LSC/PDAF where defined, and
zero its temporary buffer without logging raw bytes or serials. Camera IQ/HWL
and CC14 inputs remain unchanged.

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

SHA-256 of the redacted camera module-calibration archive:

```text
2ccf7c5e2140f21ff4206e8fdce1771b96653c956f1e4f1b0106a3f4e4791736  tb522fu-camera-module-calibration.tar.gz
```

SHA-256 of the source archive:

```text
2f284f87ab968909131bb6913f8636d66decc4293c7f61a24342548f52ea4e10  tb522fu-firmware-overlay.tar.gz
```

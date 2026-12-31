#!/usr/bin/env bash
# Build TB522FU SSC runtime/config and verified factory calibration overlay.
set -euo pipefail

out=${1:?usage: make-device-runtime-overlay.sh OUTPUT_DIR}
repo_root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
bundle="$repo_root/firmware/device-inputs/tb522fu-ssc-runtime.tar.gz"
cal_bundle="$repo_root/firmware/device-inputs/tb522fu-sensor-factory-calibration.tar.gz"
camera_bundle="$repo_root/firmware/device-inputs/tb522fu-camera-module-calibration.tar.gz"
[[ -f $bundle ]] || { echo "missing SSC runtime input: $bundle" >&2; exit 1; }
[[ -f $cal_bundle ]] || { echo "missing sensor factory-calibration input: $cal_bundle" >&2; exit 1; }
[[ -f $camera_bundle ]] || { echo "missing camera module-calibration input: $camera_bundle" >&2; exit 1; }

if tar -tzf "$bundle" | grep -Eq '(^/|(^|/)\.\.(/|$)|(^|/)sensors/state(/|$))'; then
    echo "unsafe or per-unit state path in SSC runtime archive" >&2
    exit 1
fi

mkdir -p "$out"
tar -xzf "$bundle" --no-same-owner --no-same-permissions -C "$out"

# Import only factory-calibrated registry properties. Runtime-learned gyro
# tables, registry bookkeeping, parsed_file_list.csv and vendor logs stay out.
cal_sha=8e6f7bb8ce2a318369e9b6affab1d39add29ca02b720fe3cb767fe3c2d070d3a
actual_sha=$(sha256sum "$cal_bundle" | awk '{print $1}')
[[ $actual_sha == "$cal_sha" ]] || { echo "sensor calibration archive hash mismatch" >&2; exit 1; }
mapfile -t cal_members < <(tar -tzf "$cal_bundle")
[[ ${#cal_members[@]} -eq 31 ]] || { echo "unexpected sensor factory-calibration member count" >&2; exit 1; }
if ! tar -tvzf "$cal_bundle" | awk 'substr($0, 1, 1) != "-" { bad=1 } END { exit bad }'; then
    echo "non-regular member in sensor calibration archive" >&2
    exit 1
fi
for member in "${cal_members[@]}"; do
    case "$member" in
        registry/ads610x_cali.dat|registry/*fac_cal*) ;;
        *) echo "unexpected sensor calibration member: $member" >&2; exit 1 ;;
    esac
done
cal_root="$out/usr/share/qcom/sm8750/Lenovo/TB522FU/sensors/state"
install -d -m700 "$cal_root" "$cal_root/registry"
tar -xzf "$cal_bundle" --no-same-owner --no-same-permissions -C "$cal_root"

# Preserve the physical camera modules' real functional EEPROM/OTP payloads.
# The known OV13B10 serial field has already been zeroed in this hash-pinned
# source; all other bytes, including opaque possible defect/IQ tables, remain.
camera_sha=2ccf7c5e2140f21ff4206e8fdce1771b96653c956f1e4f1b0106a3f4e4791736
actual_camera_sha=$(sha256sum "$camera_bundle" | awk '{print $1}')
[[ $actual_camera_sha == "$camera_sha" ]] || { echo "camera calibration archive hash mismatch" >&2; exit 1; }
mapfile -t camera_members < <(tar -tzf "$camera_bundle")
[[ ${#camera_members[@]} -eq 3 ]] || { echo "unexpected camera calibration member count" >&2; exit 1; }
if ! tar -tvzf "$camera_bundle" | awk 'substr($0, 1, 1) != "-" { bad=1 } END { exit bad }'; then
    echo "non-regular member in camera calibration archive" >&2
    exit 1
fi
for member in "${camera_members[@]}"; do
    case "$member" in
        ov02b10-otp.bin|ov13b10-eeprom.bin|sc820acs-eeprom.bin) ;;
        *) echo "unexpected camera calibration member: $member" >&2; exit 1 ;;
    esac
done
camera_root="$out/usr/share/qcom/sm8750/Lenovo/TB522FU/camera-calibration"
install -d -m700 "$camera_root"
tar -xzf "$camera_bundle" --no-same-owner --no-same-permissions -C "$camera_root"
[[ $(stat -c %s "$camera_root/ov13b10-eeprom.bin") -eq 8192 && \
   $(stat -c %s "$camera_root/sc820acs-eeprom.bin") -eq 4096 && \
   $(stat -c %s "$camera_root/ov02b10-otp.bin") -eq 32 ]] || {
    echo "camera calibration member size mismatch" >&2
    exit 1
}

for req in \
    usr/local/libexec/tb522fu-hexagonrpcd \
    usr/local/lib/tb522fu/libssc.so.2 \
    usr/local/lib/tb522fu/libhexagonrpc.so.0.5 \
    usr/share/qcom/sm8750/Lenovo/TB522FU/sensors/sns_reg.conf \
    usr/share/qcom/sm8750/Lenovo/TB522FU/sensors/config/json.lst; do
    [[ -s $out/$req ]] || { echo "missing SSC runtime path: $out/$req" >&2; exit 1; }
done

count=$(find "$out/usr/share/qcom/sm8750/Lenovo/TB522FU" -type f \
    ! -path "$cal_root/registry/*" ! -path "$camera_root/*" | wc -l)
cal_count=$(find "$cal_root/registry" -type f | wc -l)
[[ $cal_count -eq 31 ]] || { echo "sensor factory-calibration extraction count mismatch" >&2; exit 1; }
camera_count=$(find "$camera_root" -type f | wc -l)
[[ $camera_count -eq 3 ]] || { echo "camera factory-calibration extraction count mismatch" >&2; exit 1; }
echo "TB522FU SSC runtime overlay: $out ($count runtime/config + $cal_count sensor-factory + $camera_count camera-calibration files; learned state/logs excluded)"

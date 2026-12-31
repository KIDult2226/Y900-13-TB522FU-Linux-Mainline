#!/usr/bin/env bash
# Build the non-firmware, TB522FU-specific SSC runtime/config overlay.
set -euo pipefail

out=${1:?usage: make-device-runtime-overlay.sh OUTPUT_DIR}
repo_root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
bundle="$repo_root/firmware/device-inputs/tb522fu-ssc-runtime.tar.gz"
cal_bundle="$repo_root/firmware/device-inputs/tb522fu-sensor-factory-calibration.tar.gz"
[[ -f $bundle ]] || { echo "missing SSC runtime input: $bundle" >&2; exit 1; }
[[ -f $cal_bundle ]] || { echo "missing sensor factory-calibration input: $cal_bundle" >&2; exit 1; }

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

for req in \
    usr/local/libexec/tb522fu-hexagonrpcd \
    usr/local/lib/tb522fu/libssc.so.2 \
    usr/local/lib/tb522fu/libhexagonrpc.so.0.5 \
    usr/share/qcom/sm8750/Lenovo/TB522FU/sensors/sns_reg.conf \
    usr/share/qcom/sm8750/Lenovo/TB522FU/sensors/config/json.lst; do
    [[ -s $out/$req ]] || { echo "missing SSC runtime path: $out/$req" >&2; exit 1; }
done

count=$(find "$out/usr/share/qcom/sm8750/Lenovo/TB522FU" -type f ! -path "$cal_root/registry/*" | wc -l)
cal_count=$(find "$cal_root/registry" -type f | wc -l)
[[ $cal_count -eq 31 ]] || { echo "sensor factory-calibration extraction count mismatch" >&2; exit 1; }
echo "TB522FU SSC runtime overlay: $out ($count runtime/config + $cal_count verified factory-calibration files; learned state/logs excluded)"

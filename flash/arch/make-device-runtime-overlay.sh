#!/usr/bin/env bash
# Build the non-firmware, TB522FU-specific SSC runtime/config overlay.
set -euo pipefail

out=${1:?usage: make-device-runtime-overlay.sh OUTPUT_DIR}
repo_root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
bundle="$repo_root/firmware/device-inputs/tb522fu-ssc-runtime.tar.gz"
[[ -f $bundle ]] || { echo "missing SSC runtime input: $bundle" >&2; exit 1; }

if tar -tzf "$bundle" | grep -Eq '(^/|(^|/)\.\.(/|$)|(^|/)sensors/state(/|$))'; then
    echo "unsafe or per-unit state path in SSC runtime archive" >&2
    exit 1
fi

mkdir -p "$out"
tar -xzf "$bundle" --no-same-owner --no-same-permissions -C "$out"

for req in \
    usr/local/libexec/tb522fu-hexagonrpcd \
    usr/local/lib/tb522fu/libssc.so.2 \
    usr/local/lib/tb522fu/libhexagonrpc.so.0.5 \
    usr/share/qcom/sm8750/Lenovo/TB522FU/sensors/sns_reg.conf \
    usr/share/qcom/sm8750/Lenovo/TB522FU/sensors/config/json.lst; do
    [[ -s $out/$req ]] || { echo "missing SSC runtime path: $out/$req" >&2; exit 1; }
done

count=$(find "$out/usr/share/qcom/sm8750/Lenovo/TB522FU" -type f | wc -l)
echo "TB522FU SSC runtime overlay: $out ($count files; no sensor state directory)"

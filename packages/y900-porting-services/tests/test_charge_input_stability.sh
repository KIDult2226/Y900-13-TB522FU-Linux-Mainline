#!/usr/bin/env bash
# Host regression for protocol-agnostic VBUS admission and multi-point proof.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
BYPASS="$ROOT/usr/local/libexec/y900-charge/y900-bypass"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP/typec" "$TMP/usb" "$TMP/bat" "$TMP/glink" "$TMP/state" "$TMP/bin"
PARTNER="$TMP/typec-partner"
mkdir "$PARTNER"

printf 'source [sink]\n' > "$TMP/typec/power_role"
printf '1\n' > "$TMP/usb/online"
printf '5000000\n' > "$TMP/usb/voltage_now"
printf '0\n' > "$TMP/usb/current_now"
printf '0\n' > "$TMP/usb/input_current_limit"
printf '80\n' > "$TMP/bat/capacity"
printf '220\n' > "$TMP/bat/temp"
printf 'Full\n' > "$TMP/bat/status"
printf '0\n' > "$TMP/bat/current_now"
printf 'auto [inhibit-charge]\n' > "$TMP/glink/lenovo_charge_behaviour"
printf 'ack inhibit-charge input_suspend=0\n' > "$TMP/glink/lenovo_probe"
printf 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n' > "$TMP/cycle"

cat > "$TMP/bin/systemctl" <<'SH'
#!/bin/sh
printf 'ActiveState=active\nInvocationID=%s\n' "$(cat "$FAKE_CYCLE")"
SH
chmod 755 "$TMP/bin/systemctl"

export PATH="$TMP/bin:$PATH"
export FAKE_CYCLE="$TMP/cycle"
export Y900_CHARGE_TYPEC="$TMP/typec"
export USB="$TMP/usb"
export BAT="$TMP/bat"
export BYPASS_BEHAVIOUR="$TMP/glink/lenovo_charge_behaviour"
export BYPASS_PROBE="$TMP/glink/lenovo_probe"
export Y900_CHARGE_SYSTEMCTL="$TMP/bin/systemctl"
export Y900_CHARGE_STATE_DIR="$TMP/state"
export Y900_CHARGE_ALLOW_NONROOT=1
export BYPASS_ALLOW_NONROOT=1
export Y900_CHARGE_POWER_ID=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa

cat > "$TMP/state/active" <<'EOF'
id=0123456789abcdef0123456789abcdef
unit=y900-charge-hold@connected-test.service
phase=held
duration=0
started=1
deadline=0
EOF

run_observe() {
    local samples=$1 interval=$2 rc=0
    set +e
    (
        exec 7<"$PARTNER"
        export BYPASS_SETTLE_SAMPLES=1 BYPASS_OBSERVE_SAMPLES="$samples" BYPASS_SAMPLE_SEC="$interval"
        "$BYPASS" observe 20 0123456789abcdef0123456789abcdef 0
    ) >"$TMP/observe.out" 2>&1
    rc=$?
    set -e
    return "$rc"
}

# 5 V, zero instantaneous USB current and no usable current-limit claim are
# valid; the observed pack and voltage samples, not a watt estimate, decide.
run_observe 4 0.01 || { cat "$TMP/observe.out" >&2; echo 'FAIL: stable 5 V input was rejected' >&2; exit 1; }
grep -q 'vbus_min=5000000 uV vbus_max=5000000 uV spread=0 uV' "$TMP/observe.out" || {
    cat "$TMP/observe.out" >&2; echo 'FAIL: stable-window voltage summary missing' >&2; exit 1;
}

# A sustained 800 mV drop inside the five-point observation window is not
# accepted as stable even though both endpoints are above the 4.5 V floor.
printf '5000000\n' > "$TMP/usb/voltage_now"
(
    sleep 0.25
    printf '5800000\n' > "$TMP/usb/voltage_now"
) &
drop_pid=$!
if run_observe 4 0.1; then
    wait "$drop_pid" || true
    echo 'FAIL: unstable multi-point input voltage was accepted' >&2
    exit 1
fi
wait "$drop_pid" || true
grep -q 'unstable input voltage' "$TMP/observe.out" || {
    cat "$TMP/observe.out" >&2; echo 'FAIL: voltage instability was not reported' >&2; exit 1;
}

echo 'PASS: stable 5 V/0 A input passes; >500 mV multi-point spread fails'

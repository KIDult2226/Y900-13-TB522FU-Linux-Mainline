#!/usr/bin/env bash
# Host regression: brief recoveries must not reset accumulated input fault time,
# while a genuine stable five-point recovery clears the accumulated debt.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
HOLD="$ROOT/usr/local/libexec/y900-charge/hold-run"
TMP=$(mktemp -d)
HOLD_PID=

cleanup() {
    if [[ -n ${HOLD_PID:-} ]] && kill -0 "$HOLD_PID" 2>/dev/null; then
        kill "$HOLD_PID" 2>/dev/null || true
        wait "$HOLD_PID" 2>/dev/null || true
    fi
    rm -rf "$TMP"
}
trap cleanup EXIT

mkdir -p "$TMP/typec" "$TMP/usb" "$TMP/glink" "$TMP/bat" "$TMP/bin" "$TMP/state"
PARTNER="$TMP/typec-partner"
mkdir "$PARTNER"

printf 'source [sink]\n' > "$TMP/typec/power_role"
printf '1\n' > "$TMP/usb/online"
printf '9000000\n' > "$TMP/usb/voltage_now"
printf 'auto [inhibit-charge]\n' > "$TMP/glink/lenovo_charge_behaviour"
printf 'ack inhibit-charge input_suspend=0\n' > "$TMP/glink/lenovo_probe"
printf '100\n' > "$TMP/bat/capacity"
printf '200\n' > "$TMP/bat/temp"
printf '0\n' > "$TMP/bat/current_now"
printf 'Full\n' > "$TMP/bat/status"
printf 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n' > "$TMP/cycle"

cat > "$TMP/bin/systemctl" <<'SH'
#!/bin/sh
if [ "$1" = show ] && printf '%s' "$*" | grep -q 'ActiveState,InvocationID'; then
    printf 'ActiveState=active\nInvocationID=%s\n' "$(cat "$FAKE_CYCLE")"
fi
exit 0
SH

cat > "$TMP/bin/y900-bypass" <<'SH'
#!/bin/sh
case "${1:-}" in
    probe)
        echo 'lenovo_charge_behaviour: auto [inhibit-charge] (rc=0)'
        echo 'lenovo_probe:           ack auto input_suspend=0'
        exit 0
        ;;
    acquire|reacquire)
        printf 'auto [inhibit-charge]\n' > "$BYPASS_BEHAVIOUR"
        printf 'ack inhibit-charge input_suspend=0\n' > "$BYPASS_PROBE"
        exit 0
        ;;
    observe) exit 0 ;;
esac
exit 1
SH

cat > "$TMP/bin/release-owned" <<'SH'
#!/bin/sh
printf '[auto] inhibit-charge\n' > "$BYPASS_BEHAVIOUR"
printf 'ack auto input_suspend=0\n' > "$BYPASS_PROBE"
exit 0
SH
chmod 755 "$TMP/bin/systemctl" "$TMP/bin/y900-bypass" "$TMP/bin/release-owned"

export FAKE_CYCLE="$TMP/cycle"
export Y900_CHARGE_TYPEC="$TMP/typec"
export USB="$TMP/usb"
export BAT="$TMP/bat"
export BYPASS_BEHAVIOUR="$TMP/glink/lenovo_charge_behaviour"
export BYPASS_PROBE="$TMP/glink/lenovo_probe"
export Y900_CHARGE_STATE_DIR="$TMP/state"
export Y900_CHARGE_ALLOW_NONROOT=1
export BYPASS_ALLOW_NONROOT=1
export Y900_CHARGE_Y900_BYPASS="$TMP/bin/y900-bypass"
export Y900_CHARGE_RELEASE_HELPER="$TMP/bin/release-owned"
export Y900_CHARGE_SYSTEMCTL="$TMP/bin/systemctl"
export Y900_CHARGE_RELEASE_LOG="$TMP/release.log"
export BYPASS_TIMEOUT=2
export Y900_CHARGE_POLL_SEC=0.1
export Y900_CHARGE_OFFLINE_GRACE_SEC=2

up=$(cut -d' ' -f1 /proc/uptime)
ticks=$((10#${up/./}))
cutoff=$((ticks + 230))
ino=$(stat -Lc %i "$PARTNER")
cycle=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa
instance="connected-$ino-$cycle-$cutoff"

"$HOLD" "$instance" "y900-charge-hold@$instance.service" >"$TMP/hold.out" 2>&1 &
HOLD_PID=$!
for _ in $(seq 1 50); do
    if [[ -f "$TMP/state/active" ]] && grep -q '^phase=held$' "$TMP/state/active"; then break; fi
    kill -0 "$HOLD_PID" 2>/dev/null || { cat "$TMP/hold.out" >&2; echo 'FAIL: hold-run exited before held state' >&2; exit 1; }
    sleep 0.1
done
grep -q '^phase=held$' "$TMP/state/active" || { cat "$TMP/hold.out" >&2; echo 'FAIL: no held state' >&2; exit 1; }

# Two 1.2 s dips separated by a genuine 1.2 s stable recovery: the stable
# recovery must clear the first episode's debt, so the hold stays active
# even though the raw sum of bad time (2.4 s) exceeds the 2 s grace.
printf '4400000\n' > "$TMP/usb/voltage_now"
sleep 1.2
printf '9000000\n' > "$TMP/usb/voltage_now"
sleep 1.2
printf '4400000\n' > "$TMP/usb/voltage_now"
sleep 1.2
kill -0 "$HOLD_PID" 2>/dev/null || {
    cat "$TMP/hold.out" >&2
    echo 'FAIL: stable recovery did not clear accumulated fault debt' >&2
    exit 1
}
printf '9000000\n' > "$TMP/usb/voltage_now"
sleep 1.2

# Rapid <4.5 V dips with 0.2 s recoveries never complete the five-point
# stable window. Fault time must accumulate across those short recoveries
# and release the hold instead of keeping it indefinitely.
released=0
for _ in $(seq 1 60); do
    printf '4400000\n' > "$TMP/usb/voltage_now"
    sleep 0.2
    printf '9000000\n' > "$TMP/usb/voltage_now"
    sleep 0.2
    if ! kill -0 "$HOLD_PID" 2>/dev/null; then
        released=1
        break
    fi
done
if (( !released )); then
    cat "$TMP/hold.out" >&2
    echo 'FAIL: repeated short input dips kept bypass active indefinitely' >&2
    exit 1
fi
wait "$HOLD_PID" || true
HOLD_PID=
grep -q 'releasing: USB-C charger offline or ineligible' "$TMP/hold.out" || {
    cat "$TMP/hold.out" >&2
    echo 'FAIL: cumulative instability did not release as offline/ineligible' >&2
    exit 1
}
grep -q '\[auto\]' "$TMP/glink/lenovo_charge_behaviour" || {
    cat "$TMP/hold.out" >&2
    echo 'FAIL: behaviour not auto after cumulative instability release' >&2
    exit 1
}
[[ ! -e "$TMP/state/active" ]] || { echo 'FAIL: active state left after release' >&2; exit 1; }

echo 'PASS: stable recovery clears debt; repeated short input dips accumulate and release'

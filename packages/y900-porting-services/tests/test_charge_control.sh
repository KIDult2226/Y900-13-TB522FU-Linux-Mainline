#!/usr/bin/env bash
# Host tests for y900-charge limit dispatch and automatic hold ownership.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
CHARGE="$ROOT/usr/local/bin/y900-charge"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

fail() { echo "FAIL: $*" >&2; exit 1; }
cutoff_now() {
    local up rest
    read -r up rest < /proc/uptime
    printf '%d' "$((10#${up/./}))"
}

new_env() {
    ENVROOT=$(mktemp -d "$TMP/env.XXXXXX")
    export Y900_CHARGE_STATE_DIR="$ENVROOT/state"
    mkdir -p "$Y900_CHARGE_STATE_DIR" "$ENVROOT/typec" "$ENVROOT/usb" \
        "$ENVROOT/bat" "$ENVROOT/glink" "$ENVROOT/bin"
    mkdir "$ENVROOT/typec-partner"
    printf 'source [sink]\n' > "$ENVROOT/typec/power_role"
    printf '1\n' > "$ENVROOT/usb/online"
    printf '5000000\n' > "$ENVROOT/usb/voltage_now"
    printf '0\n' > "$ENVROOT/usb/current_now"
    printf '80\n' > "$ENVROOT/bat/capacity"
    printf '220\n' > "$ENVROOT/bat/temp"
    printf 'Full\n' > "$ENVROOT/bat/status"
    printf '0\n' > "$ENVROOT/bat/current_now"
    printf 'auto [inhibit-charge]\n' > "$ENVROOT/glink/behaviour"
    printf 'ack inhibit-charge input_suspend=0\n' > "$ENVROOT/glink/probe"
    printf 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n' > "$ENVROOT/cycle"
    export FAKE_CYCLE="$ENVROOT/cycle"
    export FAKE_LOG="$ENVROOT/log"
    : > "$FAKE_LOG"
    export FAKE_STATE_DIR="$Y900_CHARGE_STATE_DIR"
    export FAKE_ID="cccccccccccccccccccccccccccccccc"
    export FAKE_IDENTITY="cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc"
    export FAKE_STOP_CLEARS=0
    export Y900_CHARGE_TYPEC="$ENVROOT/typec"
    export USB="$ENVROOT/usb"
    export BAT="$ENVROOT/bat"
    export BYPASS_BEHAVIOUR="$ENVROOT/glink/behaviour"
    export BYPASS_PROBE="$ENVROOT/glink/probe"
    export Y900_CHARGE_SYSTEMCTL="$ENVROOT/bin/systemctl"
    export Y900_CHARGE_ALLOW_NONROOT=1
    export BYPASS_ALLOW_NONROOT=1
    export Y900_CHARGE_PM5_MARKER="$ENVROOT/pm5"
    export Y900_CHARGE_BAR_BACKEND="$ENVROOT/bin/bar"
    printf 'lenovo-tb522fu:connected:%s\n' "$FAKE_IDENTITY" > "$Y900_CHARGE_PM5_MARKER"
    chmod 600 "$Y900_CHARGE_PM5_MARKER"
    cat > "$ENVROOT/bin/bar" <<'BAR'
#!/bin/sh
[ "${1:-}" = identity ] || exit 64
printf '%s\n' "$FAKE_IDENTITY"
BAR
    cat > "$Y900_CHARGE_SYSTEMCTL" <<'SYSCTL'
#!/bin/sh
printf '%s\n' "$*" >> "$FAKE_LOG"
case ${1:-} in
  show)
    printf 'ActiveState=active\nInvocationID=%s\n' "$(cat "$FAKE_CYCLE")"
    ;;
  start)
    printf 'id=%s\nunit=%s\nphase=held\nduration=0\nstarted=1\ndeadline=0\n' \
      "$FAKE_ID" "$2" > "$FAKE_STATE_DIR/active"
    ;;
  stop)
    if [ "${FAKE_STOP_CLEARS:-0}" = 1 ]; then rm -f "$FAKE_STATE_DIR/active"; fi
    ;;
esac
exit 0
SYSCTL
    chmod 755 "$ENVROOT/bin/bar" "$Y900_CHARGE_SYSTEMCTL"
    ATT=$(printf '%s-%s' "$(stat -Lc %i "$Y900_CHARGE_TYPEC-partner")" "$(<"$FAKE_CYCLE")")
}

prepare_auto() {
    local cut
    cut=$(($(cutoff_now) + 200))
    Y900_CHARGE_CUTOFF=$cut "$CHARGE" auto-on 80 "$ATT" >/dev/null
    UNIT="y900-charge-hold@connected-$ATT-$cut.service"
}

test_limit_dispatch() {
    local log="$TMP/dispatch.log" helper="$TMP/limit-helper" pkexec="$TMP/fake-pkexec" out rc
    : > "$log"
    cat > "$helper" <<'HELPER'
#!/bin/sh
printf 'HELPER %s\n' "$*" >> "$DISPATCH_LOG"
if [ "${1:-}" = get ]; then printf '80\n'; fi
HELPER
    cat > "$pkexec" <<'PKEXEC'
#!/bin/sh
printf 'PKEXEC %s\n' "$*" >> "$DISPATCH_LOG"
PKEXEC
    chmod 755 "$helper" "$pkexec"
    export DISPATCH_LOG="$log"
    out=$(Y900_CHARGE_LIMIT_HELPER="$helper" Y900_CHARGE_PKEXEC="$pkexec" \
        "$CHARGE" limit get)
    [[ $out == 80 ]] || fail "limit get output '$out'"
    grep -qx 'HELPER get' "$log" || fail 'limit get did not call helper'
    : > "$log"
    Y900_CHARGE_LIMIT_HELPER="$helper" Y900_CHARGE_PKEXEC="$pkexec" \
        "$CHARGE" limit set 50
    grep -qx "PKEXEC $helper set 50" "$log" || fail 'limit set 50 dispatch'
    : > "$log"
    Y900_CHARGE_LIMIT_HELPER="$helper" Y900_CHARGE_PKEXEC="$pkexec" \
        "$CHARGE" limit set 100
    grep -qx "PKEXEC $helper set 100" "$log" || fail 'limit set 100 dispatch'
    : > "$log"
    for bad in 49 101 050 80.0 -80 '' ; do
        set +e
        Y900_CHARGE_LIMIT_HELPER="$helper" Y900_CHARGE_PKEXEC="$pkexec" \
            "$CHARGE" limit set "$bad" >/dev/null 2>&1
        rc=$?
        set -e
        (( rc == 2 )) || fail "limit set '$bad' returned $rc, expected 2"
    done
    set +e
    Y900_CHARGE_LIMIT_HELPER="$helper" Y900_CHARGE_PKEXEC="$pkexec" \
        "$CHARGE" limit set 80 90 >/dev/null 2>&1
    rc=$?
    set -e
    (( rc == 2 )) || fail 'limit set extra args not rejected'
    [[ ! -s $log ]] || fail 'invalid limit set reached pkexec'
}

test_auto_on_and_cutoffs() {
    local cut out rc
    new_env
    cut=$(($(cutoff_now) + 200))
    Y900_CHARGE_CUTOFF=$cut "$CHARGE" auto-on 80 "$ATT" > "$TMP/auto.out"
    UNIT="y900-charge-hold@connected-$ATT-$cut.service"
    grep -qx 'version=1' "$Y900_CHARGE_STATE_DIR/auto-owned" || fail 'missing version'
    grep -qx "id=$FAKE_ID" "$Y900_CHARGE_STATE_DIR/auto-owned" || fail 'missing id'
    grep -qx "unit=$UNIT" "$Y900_CHARGE_STATE_DIR/auto-owned" || fail 'missing unit'
    grep -qx "attachment=$ATT" "$Y900_CHARGE_STATE_DIR/auto-owned" || fail 'missing attachment'
    grep -qx 'limit=80' "$Y900_CHARGE_STATE_DIR/auto-owned" || fail 'missing limit'
    [[ $(stat -c %a "$Y900_CHARGE_STATE_DIR/auto-owned") == 600 ]] || fail 'owner marker mode'
    grep -qx "start $UNIT" "$FAKE_LOG" || fail 'holder unit was not started'

    # No cutoff / expired / too far: refused before start.
    new_env
    set +e
    out=$(env -u Y900_CHARGE_CUTOFF "$CHARGE" auto-on 80 "$ATT" 2>&1)
    rc=$?
    set -e
    (( rc != 0 )) || fail 'auto-on not refused for missing cutoff'
    ! grep -q ' start ' "$FAKE_LOG" || fail 'auto-on started holder without cutoff'

    new_env
    set +e
    out=$(Y900_CHARGE_CUTOFF=$(($(cutoff_now) - 5)) "$CHARGE" auto-on 80 "$ATT" 2>&1)
    rc=$?
    set -e
    (( rc != 0 )) || fail 'auto-on not refused for expired cutoff'

    new_env
    set +e
    out=$(Y900_CHARGE_CUTOFF=$(($(cutoff_now) + 300)) "$CHARGE" auto-on 80 "$ATT" 2>&1)
    rc=$?
    set -e
    (( rc != 0 )) || fail 'auto-on not refused for far cutoff'

    # Manual off suppression blocks automatic takeover (exit 65).
    new_env
    printf 'version=1\nreason=manual-off\n' > "$Y900_CHARGE_STATE_DIR/auto-suppressed"
    cut=$(($(cutoff_now) + 200))
    set +e
    Y900_CHARGE_CUTOFF=$cut "$CHARGE" auto-on 80 "$ATT" >/dev/null 2>&1
    rc=$?
    set -e
    (( rc == 65 )) || fail "suppressed auto-on returned $rc, expected 65"
    ! grep -q ' start ' "$FAKE_LOG" || fail 'suppressed auto-on started holder'

    # Existing active hold or stale owner marker refuses automatic takeover.
    new_env
    cut=$(($(cutoff_now) + 200))
    printf 'id=dddddddddddddddddddddddddddddddd\nunit=y900-charge-hold@connected-%s-99.service\nphase=held\nduration=0\nstarted=1\ndeadline=0\n' "$ATT" > "$Y900_CHARGE_STATE_DIR/active"
    set +e
    Y900_CHARGE_CUTOFF=$cut "$CHARGE" auto-on 80 "$ATT" >/dev/null 2>&1
    rc=$?
    set -e
    (( rc != 0 )) || fail 'auto-on took over an existing active hold'
    grep -q 'id=dddddddddddddddddddddddddddddddd' "$Y900_CHARGE_STATE_DIR/active" || fail 'auto-on changed active hold'
    ! grep -q ' start ' "$FAKE_LOG" || fail 'auto-on started holder over active hold'

    new_env
    cut=$(($(cutoff_now) + 200))
    printf 'version=1\nid=%s\nunit=y900-charge-hold@connected-%s-99.service\nattachment=%s\nlimit=80\n' \
        "$FAKE_ID" "$ATT" "$ATT" > "$Y900_CHARGE_STATE_DIR/auto-owned"
    set +e
    Y900_CHARGE_CUTOFF=$cut "$CHARGE" auto-on 80 "$ATT" >/dev/null 2>&1
    rc=$?
    set -e
    (( rc != 0 )) || fail 'auto-on overwrote existing owner marker'
    ! grep -q ' start ' "$FAKE_LOG" || fail 'auto-on started over owner marker'

    # Attachment mismatch refuses before start.
    new_env
    cut=$(($(cutoff_now) + 200))
    set +e
    Y900_CHARGE_CUTOFF=$cut "$CHARGE" auto-on 80 "1-bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb" >/dev/null 2>&1
    rc=$?
    set -e
    (( rc != 0 )) || fail 'auto-on accepted mismatched attachment'
    ! grep -q ' start ' "$FAKE_LOG" || fail 'auto-on started with mismatched attachment'
}

test_auto_on_pm5() {
    local cut rc
    new_env
    cut=$(($(cutoff_now) + 200))
    printf 'lenovo-tb522fu:connected:%s\n' "$(printf 'e%.0s' {1..64})" > "$Y900_CHARGE_PM5_MARKER"
    set +e
    Y900_CHARGE_CUTOFF=$cut "$CHARGE" auto-on 80 "$ATT" >/dev/null 2>&1
    rc=$?
    set -e
    (( rc != 0 )) || fail 'auto-on accepted wrong PM5 marker'

    new_env
    cut=$(($(cutoff_now) + 200))
    rm -f "$Y900_CHARGE_PM5_MARKER"
    set +e
    Y900_CHARGE_CUTOFF=$cut "$CHARGE" auto-on 80 "$ATT" >/dev/null 2>&1
    rc=$?
    set -e
    (( rc != 0 )) || fail 'auto-on accepted missing PM5 marker'

    new_env
    cut=$(($(cutoff_now) + 200))
    mv "$Y900_CHARGE_PM5_MARKER" "$Y900_CHARGE_PM5_MARKER.real"
    ln -s "$Y900_CHARGE_PM5_MARKER.real" "$Y900_CHARGE_PM5_MARKER"
    set +e
    Y900_CHARGE_CUTOFF=$cut "$CHARGE" auto-on 80 "$ATT" >/dev/null 2>&1
    rc=$?
    set -e
    (( rc != 0 )) || fail 'auto-on accepted symlink PM5 marker'

    new_env
    cut=$(($(cutoff_now) + 200))
    chmod 660 "$Y900_CHARGE_PM5_MARKER"
    set +e
    Y900_CHARGE_CUTOFF=$cut "$CHARGE" auto-on 80 "$ATT" >/dev/null 2>&1
    rc=$?
    set -e
    (( rc != 0 )) || fail 'auto-on accepted writable PM5 marker'

    new_env
    cut=$(($(cutoff_now) + 200))
    printf '#!/bin/sh\nexit 1\n' > "$Y900_CHARGE_BAR_BACKEND"
    chmod 755 "$Y900_CHARGE_BAR_BACKEND"
    set +e
    Y900_CHARGE_CUTOFF=$cut "$CHARGE" auto-on 80 "$ATT" >/dev/null 2>&1
    rc=$?
    set -e
    (( rc != 0 )) || fail 'auto-on accepted failed identity helper'
    ! grep -q ' start ' "$FAKE_LOG" || fail 'auto-on started with invalid PM5'
}

test_auto_off_exact() {
    local rc wrong_id token manual_id manual_unit
    new_env
    prepare_auto
    wrong_id='dddddddddddddddddddddddddddddddd'
    "$CHARGE" auto-off "$wrong_id" "$UNIT" >/dev/null
    [[ -f $Y900_CHARGE_STATE_DIR/auto-owned ]] || fail 'mismatch removed owner marker'
    [[ -f $Y900_CHARGE_STATE_DIR/active ]] || fail 'mismatch removed active hold'
    ! grep -q "stop $UNIT" "$FAKE_LOG" || fail 'mismatch stopped holder unit'

    export FAKE_STOP_CLEARS=1
    "$CHARGE" auto-off "$FAKE_ID" "$UNIT" >/dev/null
    [[ ! -e $Y900_CHARGE_STATE_DIR/auto-owned ]] || fail 'owner not removed after release'
    [[ ! -e $Y900_CHARGE_STATE_DIR/active ]] || fail 'active not cleared after release'
    grep -q "stop $UNIT" "$FAKE_LOG" || fail 'exact unit was not stopped'

    # If stop leaves active state, fallback hold-release uses exact ID/token.
    new_env
    prepare_auto
    token="$Y900_CHARGE_STATE_DIR/hold-$FAKE_ID.token"
    printf '%064d\n' 0 | tr '0' 'a' > "$token"
    chmod 600 "$token"
    printf '[auto] inhibit-charge\n' > "$BYPASS_BEHAVIOUR"
    printf 'ack auto input_suspend=0\n' > "$BYPASS_PROBE"
    export FAKE_STOP_CLEARS=0
    "$CHARGE" auto-off "$FAKE_ID" "$UNIT" >/dev/null
    [[ ! -e $Y900_CHARGE_STATE_DIR/active ]] || fail 'fallback hold-release did not clear active'
    [[ ! -e $token ]] || fail 'fallback hold-release did not clear token'
    [[ ! -e $Y900_CHARGE_STATE_DIR/auto-owned ]] || fail 'fallback did not retire owner'

    # A different manual hold active is never stopped or released.
    new_env
    prepare_auto
    manual_id='eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee'
    manual_unit="y900-charge-hold@connected-$ATT-999.service"
    printf 'id=%s\nunit=%s\nphase=held\nduration=0\nstarted=1\ndeadline=0\n' \
        "$manual_id" "$manual_unit" > "$Y900_CHARGE_STATE_DIR/active"
    printf 'manual-token\n' > "$Y900_CHARGE_STATE_DIR/hold-$manual_id.token"
    chmod 600 "$Y900_CHARGE_STATE_DIR/hold-$manual_id.token"
    : > "$FAKE_LOG"
    "$CHARGE" auto-off "$FAKE_ID" "$UNIT" >/dev/null
    [[ ! -e $Y900_CHARGE_STATE_DIR/auto-owned ]] || fail 'stale auto owner not retired'
    grep -q "id=$manual_id" "$Y900_CHARGE_STATE_DIR/active" || fail 'manual active changed'
    [[ -f $Y900_CHARGE_STATE_DIR/hold-$manual_id.token ]] || fail 'manual token removed'
    [[ ! -s $FAKE_LOG ]] || fail 'auto-off touched another hold unit'

    # Malformed ownership/active state fails closed.
    new_env
    prepare_auto
    printf 'garbage\n' > "$Y900_CHARGE_STATE_DIR/auto-owned"
    set +e
    "$CHARGE" auto-off "$FAKE_ID" "$UNIT" >/dev/null 2>&1
    rc=$?
    set -e
    (( rc != 0 )) || fail 'malformed owner was accepted'
    [[ -f $Y900_CHARGE_STATE_DIR/auto-owned ]] || fail 'malformed owner removed'
    [[ -f $Y900_CHARGE_STATE_DIR/active ]] || fail 'malformed owner released active'

    new_env
    prepare_auto
    printf 'broken\n' > "$Y900_CHARGE_STATE_DIR/active"
    set +e
    "$CHARGE" auto-off "$FAKE_ID" "$UNIT" >/dev/null 2>&1
    rc=$?
    set -e
    (( rc != 0 )) || fail 'malformed active was accepted'
    [[ -f $Y900_CHARGE_STATE_DIR/auto-owned ]] || fail 'marker removed with malformed active'
}

test_auto_cleanup() {
    local rc manual_id manual_unit
    new_env
    prepare_auto
    export FAKE_STOP_CLEARS=1
    "$CHARGE" auto-cleanup >/dev/null
    [[ ! -e $Y900_CHARGE_STATE_DIR/auto-owned ]] || fail 'cleanup left owner'
    [[ ! -e $Y900_CHARGE_STATE_DIR/active ]] || fail 'cleanup left active'
    [[ ! -e $Y900_CHARGE_STATE_DIR/auto-suppressed ]] || fail 'cleanup latched suppression'

    new_env
    prepare_auto
    manual_id='eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee'
    manual_unit="y900-charge-hold@connected-$ATT-999.service"
    printf 'id=%s\nunit=%s\nphase=held\nduration=0\nstarted=1\ndeadline=0\n' \
        "$manual_id" "$manual_unit" > "$Y900_CHARGE_STATE_DIR/active"
    printf '%064d\n' 0 | tr '0' 'a' > "$Y900_CHARGE_STATE_DIR/hold-$manual_id.token"
    : > "$FAKE_LOG"
    "$CHARGE" auto-cleanup >/dev/null
    [[ ! -e $Y900_CHARGE_STATE_DIR/auto-owned ]] || fail 'cleanup did not retire owner'
    grep -q "id=$manual_id" "$Y900_CHARGE_STATE_DIR/active" || fail 'cleanup changed manual active'
    [[ -f $Y900_CHARGE_STATE_DIR/hold-$manual_id.token ]] || fail 'cleanup removed manual token'
    [[ ! -s $FAKE_LOG ]] || fail 'cleanup touched manual unit'

    printf 'broken\n' > "$Y900_CHARGE_STATE_DIR/auto-owned"
    set +e
    "$CHARGE" auto-cleanup >/dev/null 2>&1
    rc=$?
    set -e
    (( rc != 0 )) || fail 'cleanup accepted malformed owner'
    [[ -f $Y900_CHARGE_STATE_DIR/auto-owned ]] || fail 'cleanup removed malformed owner'
}

test_off_and_suppression() {
    local rc manual_id manual_unit
    new_env
    manual_id='eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee'
    manual_unit="y900-charge-hold@connected-$ATT-999.service"
    printf 'id=%s\nunit=%s\nphase=held\nduration=0\nstarted=1\ndeadline=0\n' \
        "$manual_id" "$manual_unit" > "$Y900_CHARGE_STATE_DIR/active"
    export FAKE_STOP_CLEARS=1
    "$CHARGE" off >/dev/null
    [[ ! -e $Y900_CHARGE_STATE_DIR/active ]] || fail 'off left active'
    grep -qx 'version=1' "$Y900_CHARGE_STATE_DIR/auto-suppressed" || fail 'off did not latch'
    grep -qx 'reason=manual-off' "$Y900_CHARGE_STATE_DIR/auto-suppressed" || fail 'wrong latch reason'
    [[ $(stat -c %a "$Y900_CHARGE_STATE_DIR/auto-suppressed") == 600 ]] || fail 'latch mode'

    new_env
    printf 'id=%s\nunit=%s\nphase=held\nduration=0\nstarted=1\ndeadline=0\n' \
        "$manual_id" "$manual_unit" > "$Y900_CHARGE_STATE_DIR/active"
    export FAKE_STOP_CLEARS=1
    Y900_CHARGE_AUTO_RELEASE=1 "$CHARGE" off >/dev/null
    [[ ! -e $Y900_CHARGE_STATE_DIR/auto-suppressed ]] || fail 'legacy release latched suppression'
    [[ ! -e $Y900_CHARGE_STATE_DIR/active ]] || fail 'legacy release left active'

    new_env
    prepare_auto
    export FAKE_STOP_CLEARS=1
    "$CHARGE" off >/dev/null
    [[ ! -e $Y900_CHARGE_STATE_DIR/auto-owned ]] || fail 'off did not release auto owner'
    [[ ! -e $Y900_CHARGE_STATE_DIR/active ]] || fail 'off did not release auto active'
    grep -qx 'reason=manual-off' "$Y900_CHARGE_STATE_DIR/auto-suppressed" || fail 'off auto did not latch'

    new_env
    printf '[auto] inhibit-charge\n' > "$BYPASS_BEHAVIOUR"
    "$CHARGE" off >/dev/null
    grep -qx 'reason=manual-off' "$Y900_CHARGE_STATE_DIR/auto-suppressed" || fail 'idle off did not latch'

    new_env
    printf 'auto [inhibit-charge]\n' > "$BYPASS_BEHAVIOUR"
    set +e
    "$CHARGE" off >/dev/null 2>&1
    rc=$?
    set -e
    (( rc != 0 )) || fail 'off succeeded with no owned hold and firmware held'
    [[ ! -e $Y900_CHARGE_STATE_DIR/auto-suppressed ]] || fail 'failed off latched suppression'

    new_env
    printf 'broken\n' > "$Y900_CHARGE_STATE_DIR/auto-owned"
    printf 'id=%s\nunit=%s\nphase=held\nduration=0\nstarted=1\ndeadline=0\n' \
        "$manual_id" "$manual_unit" > "$Y900_CHARGE_STATE_DIR/active"
    set +e
    "$CHARGE" off >/dev/null 2>&1
    rc=$?
    set -e
    (( rc != 0 )) || fail 'off accepted malformed owner marker'
    [[ ! -e $Y900_CHARGE_STATE_DIR/auto-suppressed ]] || fail 'malformed off latched suppression'
    [[ -f $Y900_CHARGE_STATE_DIR/active ]] || fail 'malformed off touched active'

    new_env
    printf 'broken\n' > "$Y900_CHARGE_STATE_DIR/active"
    set +e
    "$CHARGE" off >/dev/null 2>&1
    rc=$?
    set -e
    (( rc != 0 )) || fail 'off accepted malformed active'
    [[ ! -e $Y900_CHARGE_STATE_DIR/auto-suppressed ]] || fail 'malformed active off latched suppression'
}

test_limit_dispatch
test_auto_on_and_cutoffs
test_auto_on_pm5
test_auto_off_exact
test_auto_cleanup
test_off_and_suppression
echo 'PASS: y900-charge limit dispatch, auto ownership, cleanup and manual-off suppression'

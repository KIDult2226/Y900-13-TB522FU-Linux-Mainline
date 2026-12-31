#!/usr/bin/env bash
# Stage the Y900 full-rootfs desktop and secure first-boot defaults.
# Build contract: the empty pacstrap root already has flash/arch/overlay and
# the matching kernel layer applied. This runs in the ARM64 build container;
# /workspace is read-only and ROOTFS_DIR is the only modified tree.
set -euo pipefail

die() { printf 'configure-full-rootfs: %s\n' "$*" >&2; exit 1; }
[[ $# == 1 ]] || die "usage: $0 ROOTFS_DIR"
rootfs_arg=$1
[[ $rootfs_arg == /* ]] || die 'ROOTFS_DIR must be an absolute path'
[[ $rootfs_arg != / ]] || die 'refusing ROOTFS_DIR=/'
[[ -d $rootfs_arg && ! -L $rootfs_arg ]] || die 'ROOTFS_DIR must be an existing, non-symlink directory'
rootfs=$(realpath -e -- "$rootfs_arg")
[[ $rootfs != / ]] || die 'refusing resolved ROOTFS_DIR=/'
[[ -f "$rootfs/etc/y900-arch-root" ]] || die 'missing /etc/y900-arch-root; refusing an unverified rootfs'
grep -qx 'board=lenovo-tb522fu' "$rootfs/etc/y900-arch-root" || die 'wrong/missing Y900 board marker'
grep -qx 'root=arch' "$rootfs/etc/y900-arch-root" || die 'wrong/missing Arch root marker'
[[ -f "$rootfs/etc/passwd" && -f "$rootfs/etc/shadow" && -f "$rootfs/etc/group" ]] \
  || die 'rootfs account databases are incomplete'
[[ -x "$rootfs/usr/bin/pacman" ]] || die 'pacman is not installed in ROOTFS_DIR'
[[ ! -e "$rootfs/.dockerenv" ]] || die 'container marker found inside target rootfs'

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd -P)
overlay="$repo/flash/arch/full-overlay"
[[ -f "$overlay/usr/local/libexec/y900-full-firstboot" && -f "$overlay/usr/lib/systemd/system/y900-full-firstboot.service" ]] \
  || die 'full overlay is incomplete'

# Verify the actual package destinations before producing an image which could
# boot to a greeter but have no usable desktop session.
for rel in usr/bin/niri usr/bin/niri-session usr/bin/dms usr/bin/greetd usr/bin/dms-greeter; do
  p="$rootfs/$rel"
  [[ -f $p && ! -L $p && -x $p ]] || die "required installed executable missing or not a regular package file: /$rel"
done
for rel in usr/lib/systemd/user/dms.service usr/lib/systemd/user/niri-rotate.service; do
  p="$rootfs/$rel"
  [[ -f $p && ! -L $p ]] || die "required desktop user unit missing: /$rel"
done
printf 'verified greeter executable: /usr/bin/dms-greeter (regular executable)\n'

# Protect every path component under the image from symlink traversal. Existing
# directory owners/modes are deliberately left untouched; only newly created
# directories and files get root:root ownership.
ensure_dir() {
  local target=$1 rel part cur=$rootfs
  local -a parts
  [[ $target == "$rootfs"/* ]] || die "internal path escapes rootfs: $target"
  rel=${target#"$rootfs"/}
  IFS=/ read -r -a parts <<< "$rel"
  for part in "${parts[@]}"; do
    [[ -n $part && $part != . && $part != .. ]] || die "unsafe directory component: $target"
    cur="$cur/$part"
    [[ ! -L $cur ]] || die "refusing symlinked rootfs directory: $cur"
    if [[ -e $cur ]]; then
      [[ -d $cur ]] || die "expected directory in rootfs: $cur"
    else
      mkdir -m 0755 -- "$cur"
      chown 0:0 -- "$cur"
    fi
  done
}

install_root_file() {
  local source=$1 destination=$2 mode=$3 parent temp
  [[ -f $source && ! -L $source ]] || die "source is not a regular file: $source"
  parent=${destination%/*}
  ensure_dir "$parent"
  # Install beside the destination and rename over it. A pre-existing link is
  # replaced, never followed; source uid/gid are never preserved.
  temp="$destination.y900-new.$$"
  [[ ! -e $temp && ! -L $temp ]] || die "temporary destination exists: $temp"
  install -o 0 -g 0 -m "$mode" -- "$source" "$temp"
  mv -Tf -- "$temp" "$destination"
}

# Delete stock ALARM's shared account and every supplementary group reference.
for db in passwd shadow group gshadow; do
  f="$rootfs/etc/$db"
  [[ -f $f && ! -L $f ]] || continue
  tmp="$f.y900-new.$$"
  if [[ $db == group || $db == gshadow ]]; then
    awk -F: 'BEGIN { OFS=":" } $1 != "alarm" { n=split($4, members, ","); out=""; for (i=1; i<=n; i++) if (members[i] != "" && members[i] != "alarm") out=out (out ? "," : "") members[i]; $4=out; print }' \
      "$f" > "$tmp"
  else
    awk -F: 'BEGIN { OFS=":" } $1 != "alarm" { print }' "$f" > "$tmp"
  fi
  chown 0:0 "$tmp"
  chmod --reference="$f" "$tmp"
  mv -Tf -- "$tmp" "$f"
done
rm -rf -- "$rootfs/home/alarm"

# No image-provided password is useful: lock the root password and defer the
# only regular administrator account until it is set on the local serial port.
shadow="$rootfs/etc/shadow"
[[ -f $shadow && ! -L $shadow ]] || die 'unsafe or missing /etc/shadow'
awk -F: 'BEGIN { OFS=":" } $1 == "root" { $2="!" } { print }' "$shadow" > "$shadow.y900-new.$$"
chown 0:0 "$shadow.y900-new.$$"
chmod 0600 "$shadow.y900-new.$$"
mv -Tf -- "$shadow.y900-new.$$" "$shadow"

# Root-owned system first-boot service. Do not cp -a an overlay from a runner:
# each file is installed with normalized owner/mode instead.
install_root_file "$overlay/usr/lib/systemd/system/y900-full-firstboot.service" \
  "$rootfs/usr/lib/systemd/system/y900-full-firstboot.service" 0644
install_root_file "$overlay/usr/local/libexec/y900-full-firstboot" \
  "$rootfs/usr/local/libexec/y900-full-firstboot" 0755
install_root_file "$overlay/usr/lib/systemd/system/serial-getty@ttyGS0.service.d/10-y900-firstboot.conf" \
  "$rootfs/etc/systemd/system/serial-getty@ttyGS0.service.d/10-y900-firstboot.conf" 0644
install_root_file "$repo/configs/y900/system/etc/greetd/config.toml.example" \
  "$rootfs/etc/greetd/config.toml" 0644
install_root_file "$repo/configs/y900/system/etc/greetd/niri/config.kdl" \
  "$rootfs/etc/greetd/niri/config.kdl" 0644
install_root_file "$repo/configs/y900/system/etc/greetd/niri/dms.kdl" \
  "$rootfs/etc/greetd/niri/dms.kdl" 0644
install_root_file "$repo/configs/y900/system/etc/greetd/niri_overrides.kdl" \
  "$rootfs/etc/greetd/niri_overrides.kdl" 0644
for rel in 80-tb522fu-upower.conf 85-tb522fu-drm.conf; do
  install_root_file "$repo/configs/y900/system/etc/systemd/system/greetd.service.d/$rel" \
    "$rootfs/etc/systemd/system/greetd.service.d/$rel" 0644
done
install_root_file "$repo/configs/y900/system/etc/locale.conf" "$rootfs/etc/locale.conf" 0644

# Keep an existing locale.gen file but enable the two UTF-8 locales required by
# the Dux/Niri baseline. Generation itself runs on the device at first boot.
locale_gen="$rootfs/etc/locale.gen"
[[ ! -L $locale_gen ]] || die 'refusing symlinked /etc/locale.gen'
if [[ ! -e $locale_gen ]]; then
  ensure_dir "$rootfs/etc"
  : > "$locale_gen"
fi
[[ -f $locale_gen ]] || die 'unsafe /etc/locale.gen'
for locale in 'en_US.UTF-8 UTF-8' 'zh_CN.UTF-8 UTF-8'; do
  grep -qxF "$locale" "$locale_gen" || printf '%s\n' "$locale" >> "$locale_gen"
done
chown 0:0 "$locale_gen"
chmod 0644 "$locale_gen"

# A deliberately narrow desktop template allowlist. Machine-specific DMS
# monitors.json/icc.json, clipboard history content and arbitrary plugin data
# are never copied. All include targets of niri/config.kdl are present below.
skel="$rootfs/etc/skel/.config"
ensure_dir "$skel/niri/cfg"
ensure_dir "$skel/niri/dms"
ensure_dir "$skel/niri/clavis"
ensure_dir "$skel/niri/scripts"
ensure_dir "$skel/dms/plugins/powerUsagePlugin"
ensure_dir "$skel/systemd/user/graphical-session.target.wants"

niri_files=(
  config.kdl layout.kdl animations.kdl blur.kdl fcitx.kdl dms-theme-sync.kdl
  cfg/gestures.kdl cfg/no-kitty-ssd.kdl cfg/y900-grips.kdl
  clavis/layer-rules.kdl
  dms/alttab.kdl dms/animations.kdl dms/binds.kdl dms/colors.kdl dms/cursor.kdl
  dms/input.kdl dms/layout.kdl dms/supertab.kdl dms/windowrules.kdl dms/wpblur.kdl
  scripts/edit-screenshot.sh scripts/niri-binds scripts/niri-force-kill-window
  scripts/niri-pick scripts/screenshot-sound.sh scripts/toggle-half-full.sh
)
for rel in "${niri_files[@]}"; do
  mode=0644
  [[ $rel == scripts/* ]] && mode=0755
  install_root_file "$repo/configs/y900/niri/$rel" "$skel/niri/$rel" "$mode"
done
# Never ship the reference monitor output name. DMS will regenerate this file
# for the actual screen after login; an empty include is valid KDL meanwhile.
ensure_dir "$skel/niri/dms"
tmp="$skel/niri/dms/outputs.kdl.y900-new.$$"
printf '%s\n' '// DMS writes machine-local outputs here after the first session.' > "$tmp"
chown 0:0 "$tmp"; chmod 0644 "$tmp"; mv -Tf "$tmp" "$skel/niri/dms/outputs.kdl"

# Sanitize static DMS settings: omit device identifiers, monitor/calibration,
# local history/recent items and path-bearing fields before writing root-owned
# JSON. The active Y900 backlight is intentionally left to runtime discovery.
power_ready=0
if [[ -x "$rootfs/usr/local/libexec/y900-bypass-bar" && ! -L "$rootfs/usr/local/libexec/y900-bypass-bar" &&
      -x "$rootfs/usr/local/bin/y900-charge" && ! -L "$rootfs/usr/local/bin/y900-charge" ]]; then
  power_ready=1
fi
python3 - "$repo/configs/y900/dms/settings.json" "$skel/dms/settings.json" "$power_ready" <<'PY'
import json, os, re, sys, tempfile
source, destination, power_ready = sys.argv[1:]
data = json.load(open(source, encoding='utf-8'))
blocked = re.compile(r'^(?:deviceName|monitor(?:Id|Name|Profile)?|output(?:Id|Name|Profile)?|icc|history(?:Data)?|recent(?:Files|Apps|Items)?|lastSession|serial(?:Number)?|uuid|machineId|token|secret|apiKey)$', re.I)
private = re.compile(r'(?:/home/|/run/user/|-----BEGIN (?:[A-Z0-9]+ )*PRIVATE KEY-----|(?:[0-9a-f]{2}[:-]){5}[0-9a-f]{2})', re.I)
def clean(value):
    if isinstance(value, dict):
        result = {k: clean(v) for k, v in value.items() if not blocked.fullmatch(k)}
        if result.get('id') == 'powerUsagePlugin' and power_ready != '1':
            result['enabled'] = False
        return result
    if isinstance(value, list):
        return [clean(v) for v in value]
    if isinstance(value, str) and private.search(value):
        raise SystemExit('refusing personal path, MAC address, or private key in DMS template')
    return value
data = clean(data)
parent = os.path.dirname(destination)
fd, temp = tempfile.mkstemp(prefix='.settings.', dir=parent)
try:
    with os.fdopen(fd, 'w', encoding='utf-8') as out:
        json.dump(data, out, ensure_ascii=False, indent=2)
        out.write('\n')
    os.chown(temp, 0, 0); os.chmod(temp, 0o644); os.replace(temp, destination)
finally:
    if os.path.exists(temp): os.unlink(temp)
PY

# Plugin settings are defaults only, never imported clipboard/plugin history.
python3 - "$repo/configs/y900/dms/plugin_settings.json" "$skel/dms/plugin_settings.json" \
  "$rootfs/usr/local/libexec/y900-bypass-bar" "$rootfs/usr/local/bin/y900-charge" <<'PY'
import json, os, sys, tempfile
source, destination, bypass, charge = sys.argv[1:]
raw = json.load(open(source, encoding='utf-8'))
settings = {'virtualKeyboard': raw.get('virtualKeyboard', {'enabled': True})}
settings['virtualKeyboard']['enabled'] = True
power_ready = all(os.path.isfile(p) and not os.path.islink(p) and os.access(p, os.X_OK) for p in (bypass, charge))
settings['powerUsagePlugin'] = {'enabled': power_ready}
parent = os.path.dirname(destination)
fd, temp = tempfile.mkstemp(prefix='.plugins.', dir=parent)
try:
    with os.fdopen(fd, 'w', encoding='utf-8') as out:
        json.dump(settings, out, ensure_ascii=False, indent=2); out.write('\n')
    os.chown(temp, 0, 0); os.chmod(temp, 0o644); os.replace(temp, destination)
finally:
    if os.path.exists(temp): os.unlink(temp)
PY
install_root_file "$repo/configs/y900/dms/touch-gestures.json" "$skel/dms/touch-gestures.json" 0644
install_root_file "$repo/configs/y900/dms/plugins.lock.json" "$skel/dms/plugins.lock.json" 0644

# Ship only the reviewed power widget source files, not its README or arbitrary
# plugin-store contents. The widget is enabled only when its root backend exists.
for rel in BypassController.qml BypassTarget.qml ChargePulse.qml PowerService.qml \
           PowerSettings.qml PowerWidget.qml plugin.json get-power-usage; do
  mode=0644; [[ $rel == get-power-usage ]] && mode=0755
  install_root_file "$repo/configs/y900/dms/plugins/powerUsagePlugin/$rel" \
    "$skel/dms/plugins/powerUsagePlugin/$rel" "$mode"
done

# Enable both Dux and rotation when graphical-session.target is started by the
# packaged niri session. The links reference actual installed unit paths.
for unit in dms.service niri-rotate.service; do
  link="$skel/systemd/user/graphical-session.target.wants/$unit"
  [[ ! -e $link && ! -L $link ]] || die "unexpected existing skeleton unit link: $link"
  ln -s "/usr/lib/systemd/user/$unit" "$link"
done
if [[ -f $rootfs/usr/lib/systemd/user/droidloom.service ]]; then
  link="$skel/systemd/user/graphical-session.target.wants/droidloom.service"
  [[ ! -e $link && ! -L $link ]] || die "unexpected existing DroidLoom skeleton link: $link"
  ln -s /usr/lib/systemd/user/droidloom.service "$link"
fi

# Write sudo rule via a root-owned temporary file, safely replacing the target.
ensure_dir "$rootfs/etc/sudoers.d"
sudoers="$rootfs/etc/sudoers.d/10-y900-wheel"
tmp="$sudoers.y900-new.$$"
installed="$sudoers.y900-install.$$"
[[ ! -e $tmp && ! -L $tmp && ! -e $installed && ! -L $installed ]] \
  || die 'temporary sudoers destination already exists'
printf '%s\n' '%wheel ALL=(ALL:ALL) ALL' > "$tmp"
install -o 0 -g 0 -m 0440 -- "$tmp" "$installed"
rm -f -- "$tmp"
mv -Tf -- "$installed" "$sudoers"
# fakeroot's backing file has the invoking user's real uid and cannot model
# chmod after a synthetic chown faithfully. The real ARM64 build is not run
# under fakeroot; the dedicated user-namespace test checks the actual mode.
if [[ -z ${FAKEROOTKEY:-} ]]; then
  [[ $(stat -c '%u:%g:%a' -- "$sudoers") == 0:0:440 ]] \
    || die 'installed sudoers file is not root:root mode 0440'
fi
command -v visudo >/dev/null 2>&1 || die 'visudo is required to validate the installed sudoers rule'
visudo -c -f "$sudoers" >/dev/null || die 'visudo rejected the installed sudoers rule'

# Enable firstboot without invoking the container's system manager.
ensure_dir "$rootfs/etc/systemd/system/multi-user.target.wants"
link="$rootfs/etc/systemd/system/multi-user.target.wants/y900-full-firstboot.service"
if [[ -e $link && ! -L $link ]]; then die "unexpected firstboot enablement file: $link"; fi
ln -sfn /usr/lib/systemd/system/y900-full-firstboot.service "$link"

printf 'Configured verified Y900 desktop in %s\n' "$rootfs"
printf '%s\n' 'Dux and niri-rotate are enabled for graphical-session.target; user homes are created on first boot.'

#!/usr/bin/env bash
# Called by the native container after configuring the plain rootfs.
set -euo pipefail
root=${1:?staged root required}
src=${2:?pinned dux-lenovo-extras power directory required}
[[ $root == /* && $root != / && ! -L $root && $(realpath "$root") == "$root" &&
   -f $root/etc/y900-arch-root && -d $root/etc/skel/.config ]] || exit 2
grep -Fxq board=lenovo-tb522fu "$root/etc/y900-arch-root"
repo=$(cd "$(dirname "$0")/../.." && pwd)
(cd "$src" && sha256sum --strict --check "$repo/scripts/full/power-helpers.sha256")
# Create only regular files under the new user's skeleton. No original home paths,
# plugin settings, build scripts, git metadata or machine state are copied.
for path in etc/skel/.local/libexec usr/local/libexec usr/lib/systemd/user \
            etc/skel/.config/systemd/user/graphical-session.target.wants etc/systemd/logind.conf.d; do
    [[ $(realpath -m "$root/$path") == "$root/$path" ]] || exit 1
    mkdir -p "$root/$path"
done
for name in tb522fu-power tb522fu-media-key tb522fu_display.py; do
    install -m755 "$src/$name" "$root/etc/skel/.local/libexec/$name"
done
for name in tb522fu-greeter-light tb522fu_display.py; do
    install -m755 "$src/$name" "$root/usr/local/libexec/$name"
done
for unit in tb522fu-blank.service tb522fu-lock-idle.service; do
    install -m644 "$src/$unit" "$root/usr/lib/systemd/user/$unit"
done
for unit in tb522fu-lock-idle.service tb522fu-sidekeys.service y900-lid-accept.service; do
    test -f "$root/usr/lib/systemd/user/$unit"
    ln -s "/usr/lib/systemd/user/$unit" "$root/etc/skel/.config/systemd/user/graphical-session.target.wants/$unit"
done
install -m644 "$repo/configs/y900/system/etc/systemd/logind.conf.d/90-y900-power.conf" \
    "$root/etc/systemd/logind.conf.d/90-y900-power.conf"

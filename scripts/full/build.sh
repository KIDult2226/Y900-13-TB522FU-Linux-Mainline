#!/usr/bin/env bash
# Native ARM64, disposable verified ALARM container, NEVER the tablet.
set -Eeuo pipefail
export LC_ALL=C
[[ $EUID == 0 && -f /.dockerenv && $(uname -m) == aarch64 && ! -e /etc/tb522fu/board &&
   -f /workspace/scripts/full/build.sh && -d /inputs/packages && -d /inputs/kernel &&
   ! -e /rootfs && -d /out ]] || { echo 'use the rootfs-full workflow' >&2; exit 1; }
cd /workspace
root=/rootfs
install -d -m755 "$root" /stage
printf '%s\n' \
  'Server = https://mirrors.ocf.berkeley.edu/archlinuxarm/$arch/$repo' \
  'Server = https://mirrors.dotsrc.org/archlinuxarm/$arch/$repo' \
  'Server = https://mirrors.tuna.tsinghua.edu.cn/archlinuxarm/$arch/$repo' \
  'Server = https://mirrors.ustc.edu.cn/archlinuxarm/$arch/$repo' > /etc/pacman.d/mirrorlist
pacman-key --init
pacman-key --populate archlinuxarm
flags=(--noconfirm --needed)
if [[ $(pacman -S --help 2>&1) == *--disable-sandbox* ]]; then flags+=(--disable-sandbox); fi
# Keep build dependencies, the temporary signing key and the local repo outside the image.
pacman -Syu "${flags[@]}" pacman python zstd e2fsprogs kmod \
    base-devel devtools meson glib2-devel libgudev libxslt docbook-xsl docbook-xml \
    polkit upower python-gobject python-argparse-manpage python-shtab bash-completion
# Build the tested Y900 PPD recipe natively. The public device-support release can
# lag; never fall back to 0.30-15 / stock PPD with stale balanced thresholds.
pacman -Scc --noconfirm
id builder >/dev/null 2>&1 || useradd -m -s /bin/bash builder
rm -rf /stage/ppd-src
install -d -o builder -g builder /stage/ppd-src /stage/ppd-out
cp -a /workspace/packages/power-profiles-daemon/. /stage/ppd-src/
chown -R builder:builder /stage/ppd-src
(cd /stage/ppd-src && runuser -u builder -- env HOME=/home/builder LC_ALL=C \
    PKGDEST=/stage/ppd-out PKGEXT=.pkg.tar.zst makepkg -C --nodeps --nocheck --noconfirm)
built_ppd=$(find /stage/ppd-out -maxdepth 1 -type f -name 'power-profiles-daemon-*.pkg.tar.*' ! -name '*-debug-*' -print)
[[ -n $built_ppd && $built_ppd != *$'\n'* ]]
ppd_ver=$(pacman -Qp "$built_ppd" | awk '$1 == "power-profiles-daemon" {print $2}')
[[ -n $ppd_ver && $ppd_ver != *$'\n'* ]]
(( $(vercmp "$ppd_ver" 0.30-16) >= 0 )) || { echo "staged Y900 PPD is older than 0.30-16" >&2; exit 1; }
ppd_sha=$(sha256sum "$built_ppd" | awk '{print $1}')
printf '{"schema":1,"package":"power-profiles-daemon","version":"%s","sha256":"%s","recipe":"packages/power-profiles-daemon","source_revision":"%s"}\n' \
    "$ppd_ver" "$ppd_sha" "${GITHUB_SHA:-unknown}" > /out/ppd.json
install -m644 "$built_ppd" /stage/
cd /stage
for pkg in /inputs/packages/*.pkg.tar.*; do
    case ${pkg##*/} in
        power-profiles-daemon-*) continue ;;
    esac
    ln -s "$pkg" .
done
repo-add y900-build.db.tar.gz ./*.pkg.tar.*
cd /workspace
# Only these exact SHA256-checked packages may use the ephemeral file repository.
cp /etc/pacman.conf /stage/build.conf
cat >> /stage/build.conf <<'CONF'

[y900-build]
SigLevel = Never
Server = file:///stage
CONF

declare -A targets=()
read_list() {
    local name
    while IFS= read -r name || [[ -n $name ]]; do
        [[ -z $name || $name == '#'* ]] && continue
        [[ $name =~ ^[a-z0-9@_+][a-zA-Z0-9@._+-]*$ ]] || { echo "Invalid package name in $1" >&2; return 1; }
        targets[$name]="$2$name"
    done < "$1"
}
read_list scripts/full/desktop-packages.txt ''
read_list scripts/full/session-packages.txt ''
read_list /inputs/packages/packages.txt y900-build/
[[ ${targets[niri-dux-touch]} == y900-build/* && ${targets[dux-shell-touch]} == y900-build/* ]]
ppd=power-profiles-daemon
targets[$ppd]="y900-build/$ppd"
# Like pacstrap, install directly into an empty root. No ALARM demo accounts or generic kernel.
mkdir -p "$root"/{dev,proc,sys,run,tmp,var/lib/pacman,etc/pacman.d}
chmod 1777 "$root/tmp"
cleanup() {
    local d
    for d in tmp run sys proc dev; do
        if mountpoint -q "$root/$d"; then umount "$root/$d" || return 1; fi
    done
}
trap cleanup EXIT
mount --bind /dev "$root/dev"
mount -t proc proc "$root/proc"
mount -t sysfs -o ro sysfs "$root/sys"
mount -t tmpfs tmpfs "$root/run"
mount -t tmpfs -o mode=1777 tmpfs "$root/tmp"
db=(--root "$root" --dbpath "$root/var/lib/pacman")
pacman "${db[@]}" --config /stage/build.conf --gpgdir /etc/pacman.d/gnupg \
    --cachedir /var/cache/pacman/pkg --logfile /tmp/full-pacman.log \
    -Syu "${flags[@]}" "${targets[@]}"
pacman "${db[@]}" -Q > /out/packages.txt
pacman "${db[@]}" -Q "${!targets[@]}" >/dev/null
pacman -Scc --noconfirm
rm -f "$root"/var/lib/pacman/sync/y900-build.*
# Do not preserve the uid of the Actions runner. Retain default ownership of existing dirs.
layer() {
    tar --owner=0 --group=0 -cf - -C "$1" . |
        tar --numeric-owner --no-overwrite-dir -xpf - -C "$root"
}
# Complete family inputs are staged from reviewed repository archives, not
# copied from a live rootfs. The firmware builder checks all 108 manifest
# entries; SSC overlay imports only hash-pinned factory calibration records,
# not learned sensor state or logs.
bash flash/arch/make-firmware-overlay.sh bundled /stage/tb522fu-firmware
bash flash/arch/make-device-runtime-overlay.sh /stage/tb522fu-runtime
layer flash/arch/overlay
layer /inputs/kernel/overlay
layer /stage/tb522fu-firmware
layer /stage/tb522fu-runtime
install -d "$root/etc/tb522fu"
printf 'lenovo-tb522fu\n' > "$root/etc/tb522fu/board"
printf 'board=lenovo-tb522fu\nroot=arch\n' > "$root/etc/y900-arch-root"
krel=$(python3 -c 'import json; print(json.load(open("/inputs/kernel/sources.json"))["kernel_release"])')
bash scripts/full/kernel-finalize.sh "$root" "$krel"
bash scripts/full/configure.sh "$root"
bash scripts/full/helpers.sh "$root" /workspace/helper-source/power
install -Dm755 flash/arch/board/self-update.sh "$root/usr/local/sbin/y900-kernel-update"
test -s "$root/etc/pacman.d/tb522fu.conf"
cat > /stage/desktop.conf <<'REPO'

# Public desktop repository. No private build source is needed by end users.
[y900]
SigLevel = Optional TrustAll
Server = https://github.com/KIDult2226/desktop-env-forks/releases/latest/download
REPO
grep -qx '\[options\]' "$root/etc/pacman.conf"
# Insert policy in [options]; the repository must follow all global options.
sed -i '/^\[options\]$/a Include = /etc/pacman.d/tb522fu.conf' "$root/etc/pacman.conf"
cat /stage/desktop.conf >> "$root/etc/pacman.conf"
chroot "$root" pacman-conf --repo-list | grep -x y900
systemctl --root="$root" enable NetworkManager.service bluetooth.service
[[ $(pacman "${db[@]}" -Q "$ppd" | awk '{print $2}') == "$ppd_ver" ]]
pacman "${db[@]}" -Qlq "$ppd" | grep -Ex '(.*/)?etc/power-profiles-daemon.conf.d/90-y900-power.conf'
python3 scripts/full/power.py "$root"
systemctl --root="$root" enable power-profiles-daemon.service
printf 'y900\n' > /out/power-mode.txt
for unit in zram-swap.service y900-bypass-bar.socket y900-camera-broker.service; do
    if [[ -f $root/usr/lib/systemd/system/$unit || -f $root/etc/systemd/system/$unit ]]; then
        systemctl --root="$root" enable "$unit"
    fi
done
systemctl --root="$root" disable sshd.service sshd.socket 2>/dev/null || :
cleanup
trap - EXIT
if findmnt -rn -o TARGET | grep -E '^/rootfs(/|$)'; then exit 1; fi
rm -f "$root/etc/machine-id" "$root/var/lib/dbus/machine-id" "$root/var/lib/systemd/random-seed"
install -m444 /dev/null "$root/etc/machine-id"
mkdir -p "$root/var/lib/dbus"
ln -s /etc/machine-id "$root/var/lib/dbus/machine-id"
rm -f "$root"/etc/{passwd-,shadow-,group-,gshadow-} "$root"/var/log/pacman.log
python3 scripts/full/audit.py "$root"
# mke2fs -d preserves numeric owners, permissions, special files and file capabilities.
# A fresh image also avoids leaking remnants from any previously used filesystem.
truncate -s 16G /stage/rootfs.ext4
mke2fs -q -t ext4 -b 4096 -L arch -m 1 -d "$root" /stage/rootfs.ext4
e2fsck -fn /stage/rootfs.ext4
zstd -T0 -6 /stage/rootfs.ext4 -o /out/rootfs.ext4.zst

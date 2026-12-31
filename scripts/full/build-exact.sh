#!/usr/bin/env bash
# Native ARM64 exact-milestone rootfs assembler. Never the tablet.
set -Eeuo pipefail
export LC_ALL=C
[[ $EUID == 0 && -f /.dockerenv && $(uname -m) == aarch64 && ! -e /etc/tb522fu/board &&
   -f /workspace/scripts/full/build-exact.sh && -d /inputs/packages && -d /inputs/kernel &&
   ! -e /rootfs && -d /out ]] || { echo 'use the rootfs-full workflow' >&2; exit 1; }
cd /workspace
root=/rootfs
install -d -m755 "$root" /stage /stage/repo
printf '%s\n' \
  'Server = https://mirrors.ocf.berkeley.edu/archlinuxarm/$arch/$repo' \
  'Server = https://mirrors.dotsrc.org/archlinuxarm/$arch/$repo' \
  'Server = https://mirrors.tuna.tsinghua.edu.cn/archlinuxarm/$arch/$repo' \
  'Server = https://mirrors.ustc.edu.cn/archlinuxarm/$arch/$repo' > /etc/pacman.d/mirrorlist
pacman-key --init
pacman-key --populate archlinuxarm
# Container tools needed by the assembler (not pakcages installed into the target rootfs).
pacman -Sy --noconfirm --needed python zstd e2fsprogs kmod sudo
# Stage the exact frozen package set as an offline package repository.
for pkg in /inputs/packages/*.pkg.tar.*; do
    case ${pkg##*/} in
        *.sig) continue ;;
    esac
    ln -s "$pkg" /stage/repo/$(basename "$pkg")
done
if ! command -v repo-add >/dev/null; then
    pacman -Sy --noconfirm --needed pacman zstd e2fsprogs kmod
fi
repo-add -q -n /stage/repo/frozen.db.tar.gz /stage/repo/*.pkg.tar.*
cat > /stage/build.conf <<'CONF'
[options]
Architecture = aarch64
HoldPkg = pacman glibc
SigLevel = Never
LocalFileSigLevel = Optional
ParallelDownloads = 4

[frozen]
Server = file:///stage/repo
CONF
# Like pacstrap, install directly into an empty root. No ALARM demo accounts.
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
mapfile -t targets < /inputs/packages/packages.txt
printf 'Installing %d frozen packages\n' "${#targets[@]}"
pacman "${db[@]}" --config /stage/build.conf --gpgdir /etc/pacman.d/gnupg \
    --cachedir /var/cache/pacman/pkg --logfile /tmp/frozen-pacman.log \
    -Sy --noconfirm --needed "${targets[@]}"
pacman "${db[@]}" -Q > /out/packages.txt
pacman "${db[@]}" -Q "${targets[@]}" >/dev/null
ppd_sha=$(sha256sum "/inputs/packages/power-profiles-daemon-0.30-18-aarch64.pkg.tar.zst" | awk '{print $1}')
# Package archives are no longer needed once libalpm has installed them.
rm -f /inputs/packages/*.pkg.tar.*
rm -f "$root"/var/lib/pacman/sync/* "$root"/var/lib/pacman/lock
# Remove any post-install runtime state created by package hooks.
rm -rf "$root"/var/lib/droidloom "$root"/home/* "$root"/root/.cache
# Do not preserve the uid of the Actions runner. Retain default ownership of existing dirs.
layer() {
    tar --owner=0 --group=0 -cf - -C "$1" . |
        tar --numeric-owner --no-overwrite-dir -xpf - -C "$root"
}
bash flash/arch/make-firmware-overlay.sh bundled /stage/tb522fu-firmware
bash flash/arch/make-device-runtime-overlay.sh /stage/tb522fu-runtime
layer flash/arch/overlay
layer /inputs/kernel/overlay
layer /stage/tb522fu-firmware
layer /stage/tb522fu-runtime
[[ -d /inputs/wowtype/usr/share/tb522fu/wowtype/wtlocal ]]
layer /inputs/wowtype
install -d "$root/etc/tb522fu"
printf 'lenovo-tb522fu\n' > "$root/etc/tb522fu/board"
printf 'board=lenovo-tb522fu\nroot=arch\n' > "$root/etc/y900-arch-root"
krel=$(python3 -c 'import json; print(json.load(open("/inputs/kernel/sources.json"))["kernel_release"])')
bash scripts/full/kernel-finalize.sh "$root" "$krel"
bash scripts/full/configure.sh "$root"
bash scripts/full/helpers.sh "$root" /workspace/helper-source/power
install -Dm755 flash/arch/board/self-update.sh "$root/usr/local/sbin/y900-kernel-update"
test -s "$root/etc/pacman.d/tb522fu.conf"
cat >> "$root/etc/pacman.conf" <<'REPO'

# Public package repositories used by the dated full rootfs.
[y900]
SigLevel = Optional TrustAll
Server = https://github.com/KIDult2226/desktop-env-forks/releases/latest/download
REPO
grep -qx '\[options\]' "$root/etc/pacman.conf"
sed -i '/^\[options\]$/a Include = /etc/pacman.d/tb522fu.conf' "$root/etc/pacman.conf"
python3 scripts/full/config-delta/apply-config-delta.py --rootfs "$root" --apply --target-kernel-no-landlock
python3 scripts/full/config-delta/apply-config-delta.py --rootfs "$root" --verify --target-kernel-no-landlock
systemctl --root="$root" enable NetworkManager.service bluetooth.service power-profiles-daemon.service
for unit in zram-swap.service y900-bypass-bar.socket y900-camera-broker.service; do
    if [[ -f $root/usr/lib/systemd/system/$unit || -f $root/etc/systemd/system/$unit ]]; then
        systemctl --root="$root" enable "$unit"
    fi
done
systemctl --root="$root" disable sshd.service sshd.socket 2>/dev/null || :
python3 scripts/full/power.py "$root"
# Milestone metadata for the installer kit and package archive.
ppd_ver=$(pacman "${db[@]}" -Q power-profiles-daemon | awk '{print $2}')
printf '{"schema":1,"package":"power-profiles-daemon","version":"%s","sha256":"%s","recipe":"frozen-milestone","source_revision":"%s"}\n' \
    "$ppd_ver" "$ppd_sha" "${GITHUB_SHA:-unknown}" > /out/ppd.json
printf 'y900\n' > /out/power-mode.txt
cleanup
trap - EXIT
if findmnt -rn -o TARGET | grep -E '^/rootfs(/|$)'; then exit 1; fi
rm -f "$root/etc/machine-id" "$root/var/lib/dbus/machine-id" "$root/var/lib/systemd/random-seed"
install -m444 /dev/null "$root/etc/machine-id"
mkdir -p "$root/var/lib/dbus"
ln -s /etc/machine-id "$root/var/lib/dbus/machine-id"
rm -f "$root"/etc/{passwd-,shadow-,group-,gshadow-} "$root"/var/log/pacman.log
python3 scripts/full/audit.py "$root"
truncate -s 32G /stage/rootfs.ext4
mke2fs -q -t ext4 -b 4096 -L arch -m 1 -d "$root" /stage/rootfs.ext4
e2fsck -fn /stage/rootfs.ext4
# Free the source tree before compressing so the runner keeps ample disk headroom.
rm -rf "$root"
zstd -T2 -3 /stage/rootfs.ext4 -o /out/rootfs.ext4.zst
rm -f /stage/rootfs.ext4

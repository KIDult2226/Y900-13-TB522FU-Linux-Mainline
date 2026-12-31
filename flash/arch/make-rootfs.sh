#!/usr/bin/env bash
# Build the ext4 Arch Linux ARM root filesystem image for TB522FU.
#
# Usage: make-rootfs.sh BASE_TARBALL OVERLAY_DIR FIRMWARE_OVERLAY_DIR OUTPUT_IMG [SIZE]
#   BASE_TARBALL          ArchLinuxARM-aarch64-latest.tar.gz
#   OVERLAY_DIR           flash/arch/overlay from this repo
#   FIRMWARE_OVERLAY_DIR  output of make-firmware-overlay.sh ("-" to skip;
#                         without firmware GPU/audio/Wi-Fi/BT/touch will not load)
#   OUTPUT_IMG            e.g. arch.img (ext4 label "arch", 32GiB by default)
#   SIZE                  default 32G; userdata is resized on-device afterwards
#
# The image is written to your device's userdata partition and grown to the
# full partition with resize2fs on first boot.  userdata start/size differs
# between SKUs (e.g. 16+512 vs 12+256); derive the write offset from the
# tablet's own LUN0 GPT instead of copying the reference number.  Optional
# USERDATA_START / USERDATA_START_4K are recorded in /etc/y900-arch-root for
# diagnostics; initramfs checks only board/root marker lines.
set -euo pipefail

base=${1:?usage: $0 BASE_TARBALL OVERLAY_DIR FIRMWARE_OVERLAY_DIR OUTPUT_IMG [SIZE]}
overlay=${2:?usage: $0 BASE_TARBALL OVERLAY_DIR FIRMWARE_OVERLAY_DIR OUTPUT_IMG [SIZE]}
fw=${3:?usage: $0 BASE_TARBALL OVERLAY_DIR FIRMWARE_OVERLAY_DIR OUTPUT_IMG [SIZE]}
out=${4:?usage: $0 BASE_TARBALL OVERLAY_DIR FIRMWARE_OVERLAY_DIR OUTPUT_IMG [SIZE]}
size=${5:-32G}

for c in fakeroot mke2fs debugfs openssl blkid sha256sum; do
    command -v "$c" >/dev/null || { echo "missing host tool: $c" >&2; exit 1; }
done
[[ -f $base ]] || { echo "missing base tarball: $base" >&2; exit 1; }
[[ -d $overlay ]] || { echo "missing overlay directory: $overlay" >&2; exit 1; }
if [[ $fw != - ]]; then
    [[ -d $fw ]] || { echo "missing firmware overlay: $fw" >&2; exit 1; }
else
    echo "warning: no firmware overlay; hardware blocks will not load" >&2
fi

marker=$'board=lenovo-tb522fu\nroot=arch'
if [[ -n ${USERDATA_START:-} ]]; then
    marker+=$'\n'"userdata-start=${USERDATA_START}"
fi
if [[ -n ${USERDATA_START_4K:-} ]]; then
    marker+=$'\n'"userdata-start-4k=${USERDATA_START_4K}"
fi
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/merged"

rm -f "$out"
truncate -s "$size" "$out"

export base overlay fw work marker out
fakeroot bash -c '
set -euo pipefail
tar -xzf "$base" -C "$work/merged" --numeric-owner --same-owner
cp -a --remove-destination "$overlay"/. "$work/merged"/
if [[ $fw != - ]]; then cp -a --remove-destination "$fw"/. "$work/merged"/; fi
mkdir -p "$work/merged/usr/lib/modules" "$work/merged/etc"
# Require a sanitized base and secure first-boot account service. Never bake a
# shared root password into the install image.
firstboot="$work/merged/usr/local/libexec/y900-rootfs-firstboot"
firstboot_unit="$work/merged/usr/lib/systemd/system/y900-rootfs-firstboot.service"
firstboot_want="$work/merged/etc/systemd/system/multi-user.target.wants/y900-rootfs-firstboot.service"
if [[ ! -x $firstboot || ! -f $firstboot_unit ||
      ! -L $firstboot_want ||
      $(readlink "$firstboot_want") != /usr/lib/systemd/system/y900-rootfs-firstboot.service ||
      $(grep -c "^root:" "$work/merged/etc/shadow") != 1 ]] ||
   ! grep -qE "^root:[!*]+:" "$work/merged/etc/shadow"; then
    echo "refusing base archive without a locked root and secure first-boot service" >&2
    exit 1
fi
printf "%s\n" "$marker" > "$work/merged/etc/y900-arch-root"
# Pass the directory directly inside fakeroot so older e2fsprogs (e.g. 1.47.0
# on Ubuntu 24.04) works without needing mke2fs -d tarball support (1.47.1+).
mke2fs -q -t ext4 -L arch -d "$work/merged" "$out"
'

[[ $(blkid -p -o value -s LABEL "$out") == arch ]] || { echo "ext4 label is not arch" >&2; exit 1; }
[[ $(debugfs -R 'cat /etc/y900-arch-root' "$out" 2>/dev/null) == "$marker" ]] \
    || { echo "root marker mismatch" >&2; exit 1; }
for p in /etc/shadow /etc/fstab /usr/bin/pacman /etc/y900-arch-root; do
    debugfs -R "stat $p" "$out" >/dev/null 2>&1 || { echo "missing rootfs path: $p" >&2; exit 1; }
done

echo "rootfs image: $out ($(stat -c %s "$out") bytes, label arch)"
sha256sum "$out"

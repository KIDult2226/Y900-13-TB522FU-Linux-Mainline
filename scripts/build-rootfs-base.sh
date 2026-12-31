#!/usr/bin/env bash
# Runs INSIDE the verified archlinuxarm:latest Docker container on a GitHub-hosted
# ubuntu-24.04-arm runner. Never run this script on the Y900 tablet.
#
# Takes the GPG-verified official ArchLinuxARM-aarch64-latest.tar.gz mounted
# read-only at /input/ArchLinuxARM-aarch64-latest.tar.gz, extracts it into a
# clean /rootfs directory (avoiding Docker's /.dockerenv and bind-mounted
# /etc/{hosts,hostname,resolv.conf}), upgrades base packages and installs
# first-boot networking tools, enables NetworkManager, and repacks a clean
# .tar.gz compatible with flash/arch/make-rootfs.sh.
#
# Deliberately EXCLUDES:
#   - vendor firmware (users generate it locally via make-firmware-overlay.sh)
#   - board markers (/etc/tb522fu/board, /etc/y900-arch-root)
#   - a shared pacman-key master key (run pacman-key --init on each tablet)
set -euo pipefail

if [[ -f /etc/tb522fu/board ]]; then
  echo "refusing to build on Y900 tablet" >&2
  exit 1
fi

INPUT_ARCHIVE="${INPUT_ARCHIVE:-/input/ArchLinuxARM-aarch64-latest.tar.gz}"
OUT_DIR="${OUT_DIR:-/out}"
OUT_NAME="${OUT_NAME:-y900-arch-base.tar.gz}"
MANIFEST_NAME="${MANIFEST_NAME:-y900-arch-base.packages.txt}"
EXTRA_PACKAGES="${EXTRA_PACKAGES:-}"
HOST_UID="${HOST_UID:-1000}"
HOST_GID="${HOST_GID:-1000}"

[[ -f "$INPUT_ARCHIVE" ]] || { echo "missing input archive: $INPUT_ARCHIVE" >&2; exit 1; }
mkdir -p "$OUT_DIR"

pkgs=(networkmanager wpa_supplicant iwd wireless-regdb sudo)
if [[ -n "$EXTRA_PACKAGES" ]]; then
  read -r -a extra_arr <<< "$EXTRA_PACKAGES"
  for p in "${extra_arr[@]}"; do
    if [[ ! "$p" =~ ^[A-Za-z0-9@._+-]+$ ]]; then
      echo "invalid package name in EXTRA_PACKAGES: $p" >&2
      exit 1
    fi
    pkgs+=("$p")
  done
fi

# International HTTPS ALARM mirrors first (fast on GitHub-hosted US runners).
# Only the container mirrorlist is updated; /rootfs keeps its own mirrorlist
# (and flash/arch/make-rootfs.sh overlays flash/arch/overlay/etc/pacman.d/mirrorlist).
printf '%s\n' \
  'Server = https://mirrors.ocf.berkeley.edu/archlinuxarm/$arch/$repo' \
  'Server = https://mirrors.dotsrc.org/archlinuxarm/$arch/$repo' \
  'Server = https://mirrors.tuna.tsinghua.edu.cn/archlinuxarm/$arch/$repo' \
  'Server = https://mirrors.ustc.edu.cn/archlinuxarm/$arch/$repo' > /etc/pacman.d/mirrorlist

# Initialize pacman-key ONLY inside the ephemeral build container so every
# device generates its own private master key on first boot.
pacman-key --init
pacman-key --populate archlinuxarm

pacman_args=(--noconfirm --needed)
if pacman -S --help 2>&1 | grep -q -- '--disable-sandbox'; then
  # Keep full GPG signature verification enabled; only disable seccomp/landlock
  # downloader sandboxing which can fail inside restricted Docker containers.
  pacman_args+=(--disable-sandbox)
fi

ROOTFS=/rootfs
rm -rf "$ROOTFS"
mkdir -p "$ROOTFS"

cleanup() {
  local d
  for d in run tmp sys proc dev; do
    if mountpoint -q "$ROOTFS/$d" 2>/dev/null; then
      umount -lf "$ROOTFS/$d" 2>/dev/null || true
    fi
  done
}
trap cleanup EXIT

tar -xzf "$INPUT_ARCHIVE" -C "$ROOTFS" --numeric-owner --same-owner --preserve-permissions

for forbidden in \
  "$ROOTFS/etc/tb522fu/board" \
  "$ROOTFS/usr/lib/firmware/qcom/sm8750/lenovo/tb522fu"; do
  if [[ -e "$forbidden" ]]; then
    echo "unexpected device-specific path in base archive: $forbidden" >&2
    exit 1
  fi
done

mkdir -p "$ROOTFS/dev" "$ROOTFS/proc" "$ROOTFS/sys" "$ROOTFS/run" "$ROOTFS/tmp"
mount --bind /dev "$ROOTFS/dev"
mount -t proc proc "$ROOTFS/proc"
mount -t sysfs sysfs "$ROOTFS/sys"
mount -t tmpfs tmpfs "$ROOTFS/run"
mount -t tmpfs tmpfs "$ROOTFS/tmp"

hook_args=(--hookdir "$ROOTFS/usr/share/libalpm/hooks")
if [[ -d "$ROOTFS/etc/pacman.d/hooks" ]]; then
  hook_args+=(--hookdir "$ROOTFS/etc/pacman.d/hooks")
fi

# Operate on /rootfs using the container's temporary keyring, cache, and mirrorlist.
# Package install scriptlets run chrooted inside /rootfs.
pacman \
  --root "$ROOTFS" \
  --dbpath "$ROOTFS/var/lib/pacman" \
  --cachedir /var/cache/pacman/pkg \
  --gpgdir /etc/pacman.d/gnupg \
  --config /etc/pacman.conf \
  --logfile /tmp/pacman-rootfs.log \
  "${hook_args[@]}" \
  -Syu "${pacman_args[@]}" "${pkgs[@]}"

chroot "$ROOTFS" systemctl enable NetworkManager.service

pacman --root "$ROOTFS" --dbpath "$ROOTFS/var/lib/pacman" -Q > "$OUT_DIR/$MANIFEST_NAME"

# Sanity-check required packages and paths before repacking.
pacman --root "$ROOTFS" --dbpath "$ROOTFS/var/lib/pacman" -Q \
  networkmanager wpa_supplicant iwd wireless-regdb sudo >/dev/null

for req in \
  "$ROOTFS/usr/bin/NetworkManager" \
  "$ROOTFS/usr/bin/wpa_supplicant" \
  "$ROOTFS/usr/bin/sudo" \
  "$ROOTFS/etc/sudoers" \
  "$ROOTFS/etc/sudoers.d" \
  "$ROOTFS/usr/lib/systemd/system/NetworkManager.service" \
  "$ROOTFS/etc/systemd/system/multi-user.target.wants/NetworkManager.service" \
  "$ROOTFS/usr/bin/pacman" \
  "$ROOTFS/etc/shadow" \
  "$ROOTFS/etc/fstab"; do
  [[ -e "$req" || -L "$req" ]] || { echo "missing required path in rootfs: $req" >&2; exit 1; }
done

for forbidden in \
  "$ROOTFS/etc/tb522fu/board" \
  "$ROOTFS/usr/lib/firmware/qcom/sm8750/lenovo/tb522fu" \
  "$ROOTFS/etc/pacman.d/gnupg/private-keys-v1.d" \
  "$ROOTFS/.dockerenv"; do
  if [[ -e "$forbidden" || -L "$forbidden" ]]; then
    echo "forbidden path present in rootfs: $forbidden" >&2
    exit 1
  fi
done

# Unmount virtual filesystems and verify nothing remains mounted under /rootfs.
cleanup
for d in run tmp sys proc dev; do
  if mountpoint -q "$ROOTFS/$d" 2>/dev/null; then
    echo "failed to unmount $ROOTFS/$d" >&2
    exit 1
  fi
done

# Clean transient package caches/logs and ensure machine-id is regenerated on first boot.
rm -rf "$ROOTFS/var/cache/pacman/pkg"/*
rm -f "$ROOTFS/var/log/pacman.log"
if [[ -e "$ROOTFS/etc/machine-id" ]]; then
  : > "$ROOTFS/etc/machine-id"
fi

out_path="$OUT_DIR/$OUT_NAME"
rm -f "$out_path"
tar --numeric-owner --preserve-permissions --one-file-system -czf "$out_path" -C "$ROOTFS" .

# Confirm no container marker or shared private keyring leaked into the archive.
if tar -tzf "$out_path" | grep -Eq '^\./(\.dockerenv|etc/pacman\.d/gnupg/private-keys-v1\.d(/|$))'; then
  echo "archive contains forbidden container or keyring entries" >&2
  exit 1
fi

chown "$HOST_UID:$HOST_GID" "$out_path" "$OUT_DIR/$MANIFEST_NAME"
ls -lh "$out_path" "$OUT_DIR/$MANIFEST_NAME"

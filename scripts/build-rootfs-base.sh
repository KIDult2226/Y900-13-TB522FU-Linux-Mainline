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
#   - a shared pacman-key master key (the first-boot service initializes it locally)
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

# Strip ALARM's shared demo account and build-host identity. First boot creates
# one local administrator via the re-openable USB ACM console; root stays locked.
bash /sanitize-rootfs-base.sh "$ROOTFS"
install -D -o 0 -g 0 -m 0755 \
  /firstboot-overlay/usr/local/libexec/y900-rootfs-firstboot \
  "$ROOTFS/usr/local/libexec/y900-rootfs-firstboot"
install -D -o 0 -g 0 -m 0644 \
  /firstboot-overlay/usr/lib/systemd/system/y900-rootfs-firstboot.service \
  "$ROOTFS/usr/lib/systemd/system/y900-rootfs-firstboot.service"
install -D -o 0 -g 0 -m 0644 \
  /firstboot-overlay/usr/lib/systemd/system/serial-getty@ttyGS0.service.d/10-y900-firstboot.conf \
  "$ROOTFS/usr/lib/systemd/system/serial-getty@ttyGS0.service.d/10-y900-firstboot.conf"
install -d -o 0 -g 0 "$ROOTFS/etc/systemd/system/multi-user.target.wants"
ln -sfn /usr/lib/systemd/system/y900-rootfs-firstboot.service \
  "$ROOTFS/etc/systemd/system/multi-user.target.wants/y900-rootfs-firstboot.service"

# Generate both locales only on-device during the first-boot account flow.
locale_gen="$ROOTFS/etc/locale.gen"
[[ -f $locale_gen && ! -L $locale_gen ]] || { echo 'missing/unsafe /etc/locale.gen' >&2; exit 1; }
for locale in 'en_US.UTF-8 UTF-8' 'zh_CN.UTF-8 UTF-8'; do
  if ! grep -qxF "$locale" "$locale_gen"; then
    escaped=${locale//./\\.}
    sed -i -E "s/^#[[:space:]]*($escaped)$/\\1/" "$locale_gen"
    grep -qxF "$locale" "$locale_gen" || printf '%s\n' "$locale" >> "$locale_gen"
  fi
done
printf 'LANG=en_US.UTF-8\n' > "$ROOTFS/etc/locale.conf"

# Install a real root-owned wheel rule for the one local first-boot admin.
# This build is not under fakeroot: assert the actual mode and parse the target.
sudoers_dir="$ROOTFS/etc/sudoers.d"
[[ -d $sudoers_dir && ! -L $sudoers_dir ]] || { echo 'missing/unsafe /etc/sudoers.d' >&2; exit 1; }
sudoers="$sudoers_dir/10-y900-wheel"
tmp="$sudoers.y900-new.$$"
installed="$sudoers.y900-install.$$"
[[ ! -e $tmp && ! -L $tmp && ! -e $installed && ! -L $installed ]] \
  || { echo 'sudoers temporary destination already exists' >&2; exit 1; }
printf '%s\n' '%wheel ALL=(ALL:ALL) ALL' > "$tmp"
install -o 0 -g 0 -m 0440 -- "$tmp" "$installed"
rm -f -- "$tmp"
mv -Tf -- "$installed" "$sudoers"
[[ $(stat -c '%u:%g:%a' -- "$sudoers") == 0:0:440 ]] \
  || { echo 'installed sudoers file is not root:root mode 0440' >&2; exit 1; }
chroot "$ROOTFS" visudo -c -f /etc/sudoers.d/10-y900-wheel >/dev/null \
  || { echo 'visudo rejected the installed wheel rule' >&2; exit 1; }

pacman --root "$ROOTFS" --dbpath "$ROOTFS/var/lib/pacman" -Q > "$OUT_DIR/$MANIFEST_NAME"

# Sanity-check required packages and paths before repacking.
pacman --root "$ROOTFS" --dbpath "$ROOTFS/var/lib/pacman" -Q \
  networkmanager wpa_supplicant iwd wireless-regdb >/dev/null

for req in \
  "$ROOTFS/usr/bin/NetworkManager" \
  "$ROOTFS/usr/bin/wpa_supplicant" \
  "$ROOTFS/usr/lib/systemd/system/NetworkManager.service" \
  "$ROOTFS/etc/systemd/system/multi-user.target.wants/NetworkManager.service" \
  "$ROOTFS/usr/bin/pacman" \
  "$ROOTFS/usr/bin/visudo" \
  "$ROOTFS/etc/sudoers.d/10-y900-wheel" \
  "$ROOTFS/etc/shadow" \
  "$ROOTFS/etc/fstab" \
  "$ROOTFS/usr/local/libexec/y900-rootfs-firstboot" \
  "$ROOTFS/usr/lib/systemd/system/y900-rootfs-firstboot.service" \
  "$ROOTFS/etc/systemd/system/multi-user.target.wants/y900-rootfs-firstboot.service"; do
  [[ -e "$req" || -L "$req" ]] || { echo "missing required path in rootfs: $req" >&2; exit 1; }
done

for forbidden in \
  "$ROOTFS/etc/tb522fu/board" \
  "$ROOTFS/usr/lib/firmware/qcom/sm8750/lenovo/tb522fu" \
  "$ROOTFS/etc/pacman.d/gnupg/private-keys-v1.d" \
  "$ROOTFS/.dockerenv" \
  "$ROOTFS/home/alarm" \
  "$ROOTFS/root/.ssh" \
  "$ROOTFS/root/.gnupg" \
  "$ROOTFS/var/lib/systemd/random-seed" \
  "$ROOTFS/var/lib/systemd/credential.secret" \
  "$ROOTFS/var/lib/iwd" \
  "$ROOTFS/var/lib/bluetooth" \
  "$ROOTFS/var/lib/NetworkManager"; do
  if [[ -e "$forbidden" || -L "$forbidden" ]]; then
    echo "forbidden path present in rootfs: $forbidden" >&2
    exit 1
  fi
done
if grep -qE '^alarm:' "$ROOTFS/etc/passwd" "$ROOTFS/etc/shadow" "$ROOTFS/etc/group" "$ROOTFS/etc/gshadow"; then
  echo "stock ALARM account remains in rootfs" >&2
  exit 1
fi
if ! grep -qE '^root:!:' "$ROOTFS/etc/shadow"; then
  echo "root password must remain locked until local first boot" >&2
  exit 1
fi
[[ $(stat -c '%u:%g:%a' "$ROOTFS/etc/sudoers.d/10-y900-wheel") == 0:0:440 ]] \
  || { echo 'sudoers root:root mode 0440 check failed' >&2; exit 1; }
if [[ -s $ROOTFS/etc/machine-id ]] ||
   find "$ROOTFS/home" -mindepth 1 -maxdepth 1 -print -quit | grep -q . ||
   find "$ROOTFS/etc/NetworkManager/system-connections" -mindepth 1 -print -quit 2>/dev/null | grep -q . ||
   find "$ROOTFS/etc/wpa_supplicant" -mindepth 1 -print -quit | grep -q .; then
  echo "per-device identity or connection state remains in rootfs" >&2
  exit 1
fi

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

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
KEYS_DIR="${KEYS_DIR:-/input/keys}"
OVERLAY_DIR="${OVERLAY_DIR:-/input/overlay}"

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

# Preconfigure the signed public Dux / Y900 pacman repositories. The public
# keys are copied as public files; the per-machine keyring is initialized on
# first boot by y900-pacman-repos-firstboot.service.
for key_spec in \
  'dux-kidult226-pacman.asc:9EF89E1A74CF61579F5C2D1A8A1D43BE97D62A27' \
  'y900-pacman.asc:FA4AD3B58D3840EC887B830A17631ED838728863'; do
  key_file=${key_spec%%:*}
  key_fpr=${key_spec#*:}
  [[ -f "$KEYS_DIR/$key_file" && ! -L "$KEYS_DIR/$key_file" ]] || {
    echo "missing repository public key: $KEYS_DIR/$key_file" >&2
    exit 1
  }
  key_fprs=$(gpg --batch --with-colons --show-keys "$KEYS_DIR/$key_file" 2>/dev/null | awk -F: '$1=="fpr" {print $10}')
  grep -Fxq "$key_fpr" <<< "$key_fprs" || {
    echo "unexpected primary fingerprint in $key_file" >&2
    exit 1
  }
  install -D -o 0 -g 0 -m 0644 "$KEYS_DIR/$key_file" "$ROOTFS/etc/pacman.d/keys/$key_file"
done

printf '%s\n' \
  '# Managed by dux-repo-migrate' \
  'Server = https://github.com/KIDult2226/dux-kidult226-pacman/releases/latest/download' \
  > "$ROOTFS/etc/pacman.d/dux-aarch64.mirrors"
printf '%s\n' \
  '# Managed by dux-repo-migrate' \
  'Server = https://github.com/KIDult2226/y900-pacman/releases/latest/download' \
  > "$ROOTFS/etc/pacman.d/y900-device.mirrors"
chmod 0644 "$ROOTFS/etc/pacman.d/dux-aarch64.mirrors" "$ROOTFS/etc/pacman.d/y900-device.mirrors"

conf="$ROOTFS/etc/pacman.conf"
[[ -f $conf && ! -L $conf ]] || { echo "missing regular rootfs /etc/pacman.conf" >&2; exit 1; }
if grep -Eq '^(\[)?(# BEGIN dux-repo-migrate|\[y900\]|\[y900-local\]|\[dux-aarch64\]|\[y900-device\])' "$conf"; then
  echo "rootfs /etc/pacman.conf already contains legacy or target repository sections" >&2
  exit 1
fi
block="$ROOTFS/tmp/dux-repo-block.conf"
cat > "$block" <<'REPO_BLOCK'
# BEGIN dux-repo-migrate
[dux-aarch64]
SigLevel = PackageRequired DatabaseRequired TrustedOnly
Include = /etc/pacman.d/dux-aarch64.mirrors

[y900-device]
SigLevel = PackageRequired DatabaseRequired TrustedOnly
Include = /etc/pacman.d/y900-device.mirrors
# END dux-repo-migrate

REPO_BLOCK
awk -v blockfile="$block" '
  BEGIN { block=""; while ((getline line < blockfile) > 0) block = block line "\n" }
  /^\[/ && $0 != "[options]" && !inserted { printf "%s", block; inserted=1 }
  { print }
  END { if (!inserted) printf "%s", block }
' "$conf" > "$conf.y900-new"
chmod --reference="$conf" "$conf.y900-new"
chown 0:0 "$conf.y900-new"
mv -Tf "$conf.y900-new" "$conf"
rm -f "$block"

# Ensure DisableSandbox is present under [options] because the Y900 loom10
# kernel does not enable Landlock.
if ! grep -qx 'DisableSandbox' "$conf"; then
  awk '
    /^\[options\]$/ && !added { print; print "DisableSandbox"; added=1; next }
    { print }
  ' "$conf" > "$conf.y900-sandbox"
  chmod --reference="$conf" "$conf.y900-sandbox"
  chown 0:0 "$conf.y900-sandbox"
  mv -Tf "$conf.y900-sandbox" "$conf"
fi

[[ -f "$OVERLAY_DIR/usr/local/libexec/y900-pacman-repos-firstboot" ]] || {
  echo "missing base overlay firstboot helper" >&2
  exit 1
}
install -D -o 0 -g 0 -m 0755 "$OVERLAY_DIR/usr/local/libexec/y900-pacman-repos-firstboot" \
  "$ROOTFS/usr/local/libexec/y900-pacman-repos-firstboot"
install -D -o 0 -g 0 -m 0644 "$OVERLAY_DIR/usr/lib/systemd/system/y900-pacman-repos-firstboot.service" \
  "$ROOTFS/usr/lib/systemd/system/y900-pacman-repos-firstboot.service"
mkdir -p "$ROOTFS/etc/systemd/system/multi-user.target.wants"
ln -sfn /usr/lib/systemd/system/y900-pacman-repos-firstboot.service \
  "$ROOTFS/etc/systemd/system/multi-user.target.wants/y900-pacman-repos-firstboot.service"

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
  "$ROOTFS/etc/fstab" \
  "$ROOTFS/etc/pacman.conf" \
  "$ROOTFS/etc/pacman.d/dux-aarch64.mirrors" \
  "$ROOTFS/etc/pacman.d/y900-device.mirrors" \
  "$ROOTFS/etc/pacman.d/keys/dux-kidult226-pacman.asc" \
  "$ROOTFS/etc/pacman.d/keys/y900-pacman.asc" \
  "$ROOTFS/usr/local/libexec/y900-pacman-repos-firstboot" \
  "$ROOTFS/usr/lib/systemd/system/y900-pacman-repos-firstboot.service" \
  "$ROOTFS/etc/systemd/system/multi-user.target.wants/y900-pacman-repos-firstboot.service"; do
  [[ -e "$req" || -L "$req" ]] || { echo "missing required path in rootfs: $req" >&2; exit 1; }
done

grep -qx 'DisableSandbox' "$ROOTFS/etc/pacman.conf" || { echo "missing DisableSandbox option in pacman.conf" >&2; exit 1; }
grep -qx '\[dux-aarch64\]' "$ROOTFS/etc/pacman.conf" || { echo "missing dux-aarch64 section" >&2; exit 1; }
grep -qx '\[y900-device\]' "$ROOTFS/etc/pacman.conf" || { echo "missing y900-device section" >&2; exit 1; }
grep -qx 'SigLevel = PackageRequired DatabaseRequired TrustedOnly' "$ROOTFS/etc/pacman.conf" || { echo "missing TrustedOnly repo policy" >&2; exit 1; }
if grep -Eq '^\[(y900|y900-local)\]' "$ROOTFS/etc/pacman.conf"; then
  echo "legacy or private repository section present in rootfs" >&2
  exit 1
fi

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

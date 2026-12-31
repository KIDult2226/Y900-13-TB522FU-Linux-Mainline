#!/usr/bin/env bash
# Sanitize a freshly built ALARM root tree before it is packaged for local
# Y900 assembly. This is not a substitute for a first-boot account flow.
set -euo pipefail

die() { printf 'sanitize-base: %s\n' "$*" >&2; exit 1; }
[[ $# == 1 ]] || die 'usage: sanitize-base.sh ROOTFS_DIR'
arg=$1
[[ $arg == /* && $arg != / ]] || die 'ROOTFS_DIR must be an absolute non-root path'
[[ -d $arg && ! -L $arg ]] || die 'ROOTFS_DIR must be a real directory'
root=$(realpath -e -- "$arg")
[[ $root != / ]] || die 'refusing resolved ROOTFS_DIR=/'
[[ -x $root/usr/bin/pacman && -f $root/etc/passwd && -f $root/etc/shadow &&
   -f $root/etc/group && -f $root/etc/gshadow ]] || die 'not a complete Arch Linux ARM root tree'
[[ ! -e $root/.dockerenv ]] || die 'container marker in target tree'

# Refuse link traversal for every path that may be rewritten or removed.
for p in etc/passwd etc/shadow etc/group etc/gshadow home home/alarm etc/machine-id \
         root/.ssh root/.gnupg etc/ssh etc/NetworkManager/system-connections \
         etc/wpa_supplicant var/lib/iwd var/lib/bluetooth var/lib/NetworkManager \
         var/lib/systemd/random-seed var/lib/systemd/credential.secret; do
  [[ ! -L $root/$p ]] || die "refusing symlinked target path: /$p"
done

rewrite_db() {
  local db=$1 path="$root/etc/$1" tmp
  [[ -f $path && ! -L $path ]] || die "missing or unsafe account database: /etc/$db"
  tmp=$(mktemp "$root/etc/.${db}.y900.XXXXXX")
  if [[ $db == group || $db == gshadow ]]; then
    awk -F: 'BEGIN { OFS=":" }
      $1 != "alarm" {
        n=split($4, members, ","); out=""
        for (i=1; i<=n; i++) if (members[i] != "" && members[i] != "alarm")
          out=out (out ? "," : "") members[i]
        $4=out; print
      }' "$path" > "$tmp"
  else
    awk -F: 'BEGIN { OFS=":" } $1 != "alarm" { print }' "$path" > "$tmp"
  fi
  chown --reference="$path" "$tmp"
  chmod --reference="$path" "$tmp"
  mv -Tf -- "$tmp" "$path"
}

for db in passwd shadow group gshadow; do rewrite_db "$db"; done
if [[ -e $root/home/alarm ]]; then
  [[ -d $root/home/alarm ]] || die 'unexpected non-directory /home/alarm'
  find "$root/home/alarm" -xdev -depth -type l -print -quit | grep -q . &&
    die 'symlink in stock /home/alarm; refusing recursive removal'
  rm -rf --one-file-system -- "$root/home/alarm"
fi

# No image-wide password, machine identity, PRNG seed or host SSH identity.
# The installing workflow must establish a user interactively at first boot.
shadow="$root/etc/shadow"
tmp=$(mktemp "$root/etc/.shadow.y900.XXXXXX")
awk -F: 'BEGIN { OFS=":"; seen=0 }
  $1 == "root" { $2="!"; seen++ }
  { print }
  END { if (seen != 1) exit 1 }' "$shadow" > "$tmp" || {
    rm -f -- "$tmp"; die 'expected exactly one root entry in /etc/shadow'
  }
chown 0:0 "$tmp"; chmod 0600 "$tmp"; mv -Tf -- "$tmp" "$shadow"

if [[ -e $root/etc/machine-id ]]; then : > "$root/etc/machine-id"; else install -m 0444 /dev/null "$root/etc/machine-id"; fi
rm -f -- "$root/var/lib/systemd/random-seed" \
  "$root/var/lib/systemd/credential.secret" \
  "$root/var/lib/dbus/machine-id" \
  "$root/root/.bash_history" "$root/root/.python_history" \
  "$root"/etc/ssh/ssh_host_* 2>/dev/null || true
rm -rf --one-file-system -- "$root/root/.ssh" "$root/root/.gnupg" \
  "$root/var/lib/iwd" "$root/var/lib/bluetooth" "$root/var/lib/NetworkManager"
for state_dir in "$root/etc/NetworkManager/system-connections" "$root/etc/wpa_supplicant"; do
  if [[ -d $state_dir ]]; then find "$state_dir" -xdev -mindepth 1 -delete; fi
done
if [[ -d $root/etc/ssh ]]; then
  find "$root/etc/ssh" -maxdepth 1 -type f -name 'ssh_host_*' -print -quit | grep -q . &&
    die 'SSH host key remains in target root'
fi

! grep -qE '^alarm:' "$root/etc/passwd" "$root/etc/shadow" "$root/etc/group" "$root/etc/gshadow" \
  || die 'stock alarm account remains'
grep -qE '^root:!:' "$root/etc/shadow" || die 'root password is not locked'
[[ ! -e $root/.dockerenv && ! -L $root/.dockerenv &&
   ! -e $root/usr/lib/firmware/qcom/sm8750/lenovo/tb522fu &&
   ! -L $root/usr/lib/firmware/qcom/sm8750/lenovo/tb522fu ]] \
  || die 'device/container-specific content found in generic base'
printf 'sanitized generic ALARM root tree: %s\n' "$root"

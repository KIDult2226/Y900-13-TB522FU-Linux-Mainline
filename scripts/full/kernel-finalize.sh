#!/usr/bin/env bash
# Finish a staged kernel overlay against an already populated ARM rootfs.
set -euo pipefail
if [[ $# != 2 ]]; then echo "usage: $0 /rootfs KERNEL_RELEASE" >&2; exit 64; fi
ROOT=$(realpath "$1")
KREL=$2
[[ -d $ROOT/usr/lib/modules/$KREL ]] || { echo "missing staged modules: $ROOT/usr/lib/modules/$KREL" >&2; exit 1; }
SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
MODULE_ROOT="$ROOT/usr/lib/modules/$KREL"
while IFS= read -r rel || [[ -n $rel ]]; do
  [[ -z $rel || $rel == '#'* ]] && continue
  [[ $rel != /* && $rel != *..* ]] || { echo "unsafe required module path: $rel" >&2; exit 1; }
  [[ -f $MODULE_ROOT/$rel ]] || { echo "missing required TB522FU runtime module: $MODULE_ROOT/$rel" >&2; exit 1; }
done < "$SCRIPT_DIR/runtime-modules-required.txt"
command -v depmod >/dev/null || { echo "depmod is required on the build host" >&2; exit 1; }
depmod -b "$ROOT" "$KREL"

# Enable units by creating standard wants links, without invoking systemctl
# against the host or trying to run target-architecture binaries.
for entry in \
  'tb522fu-aon-cam.service:multi-user.target' \
  'tb522fu-camera-loom10.service:graphical.target' \
  'tb522fu-iris-loom10.service:graphical.target'; do
  unit=${entry%%:*}
  target=${entry#*:}
  src="/usr/lib/systemd/system/$unit"
  [[ -f "$ROOT$src" ]] || src="/etc/systemd/system/$unit"
  [[ -f "$ROOT$src" ]] || { echo "missing staged unit: $unit" >&2; exit 1; }
  mkdir -p "$ROOT/etc/systemd/system/$target.wants"
  ln -sfn "$src" "$ROOT/etc/systemd/system/$target.wants/$unit"
done

# NPU bundle generation runs inside the target ARM chroot after packages and
# base runtime exist. The release installer is copied into the overlay.
if [[ -x "$ROOT/usr/bin/bash" && -x "$ROOT/usr/bin/sha256sum" ]]; then
  tag=${KREL##*-tb522fu-}
  src="/var/lib/tb522fu/kernel-stage/${tag}"
  [[ -d "$ROOT$src" ]] || { echo "missing staged NPU inputs: $src" >&2; exit 1; }
  install -d -o 0 -g 0 -m 755 "$ROOT/usr/local/lib/y900-npu" "$ROOT/var/lib/tb522fu"
  # install-npu-bundle reads the full bundle from one directory; stage the two
  # shared dispatcher scripts beside the per-kernel companion files.
  for name in activate activate.template; do
    if [[ ! -f "$ROOT$src/$name" ]]; then
      [[ -f "$ROOT/usr/local/libexec/y900-npu/$name" ]] || { echo "missing NPU input: $name" >&2; exit 1; }
      install -o 0 -g 0 -m 700 "$ROOT/usr/local/libexec/y900-npu/$name" "$ROOT$src/$name"
    fi
  done
  chroot "$ROOT" /usr/bin/bash /usr/local/libexec/y900-npu/install-npu-bundle.sh --release "$KREL" --dir "$src"
else
  echo "NPU finalization deferred: target /usr/bin/bash or sha256sum is not installed yet"
fi
echo "kernel overlay finalized for $KREL in $ROOT (host untouched)"

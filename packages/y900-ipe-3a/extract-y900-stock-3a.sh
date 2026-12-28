#!/usr/bin/env bash
# Local-only extractor for Y900 Stock 3A proprietary libraries & Chromatix tuning bins.
#
# SECURITY / REDISTRIBUTION POLICY:
#   - Reads strictly from a user-supplied LOCAL vendor directory / mount.
#   - REFUSES network URLs/remotes (http/https/ftp/ssh/scp/rsync/git/sftp).
#   - REFUSES destinations inside git working trees (including repos/y900-local-pkgs
#     and linux-loom10-update) so proprietary blobs can never be bundled/committed.
#   - Never copies into git; writes SHA256 verification manifest alongside output.
set -euo pipefail

DST="/usr/lib/y900-stock-3a"
SRC=""
SYS_SRC=""
MANIFEST=""
DRY_RUN=0
INCLUDE_ALT_OV13=0

usage() {
  cat <<'EOF'
Usage: extract-y900-stock-3a.sh --src <local_vendor_dir> [options]

Options:
  --src <dir>         Local Android vendor root (must contain lib64/camera/...)
  --system-src <dir>  Optional local Android system root for linker64 + Bionic libs
  --dst <dir>         Destination directory (default: /usr/lib/y900-stock-3a)
  --manifest <file>   SHA256 verification log path (default: <dst>/SHA256SUMS.vendor)
  --include-alt       Also include com.qti.tuned.qtech_ov13b10_main.bin (non-Y900 variant)
  --dry-run           Print planned operations & source SHA256s without writing files
  -h, --help          Show this help
EOF
}

reject_network() {
  local val="$1"
  local label="$2"
  case "$val" in
    http://*|https://*|ftp://*|ftps://*|ssh://*|scp://*|rsync://*|git://*|sftp://*|*@*:*)
      echo "ERROR: $label must be a local filesystem path, refusing network reference: $val" >&2
      exit 2
      ;;
  esac
}

reject_git_dst() {
  local dst="$1"
  local norm
  norm="$(realpath -m -- "$dst")"
  case "$norm" in
    */y900-local-pkgs|*/y900-local-pkgs/*|*/linux-loom10-update|*/linux-loom10-update/*)
      echo "ERROR: refusing to write proprietary vendor blobs into repo path: $norm" >&2
      exit 2
      ;;
  esac
  local probe="$norm"
  while [[ ! -e "$probe" && "$probe" != "/" ]]; do
    probe="$(dirname -- "$probe")"
  done
  if command -v git >/dev/null 2>&1 && git -C "$probe" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    echo "ERROR: refusing to extract proprietary vendor blobs inside a git work tree: $norm" >&2
    exit 2
  fi
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --src)        SRC="${2:-}"; shift 2 ;;
    --system-src) SYS_SRC="${2:-}"; shift 2 ;;
    --dst)        DST="${2:-}"; shift 2 ;;
    --manifest)   MANIFEST="${2:-}"; shift 2 ;;
    --include-alt) INCLUDE_ALT_OV13=1; shift ;;
    --dry-run)    DRY_RUN=1; shift ;;
    -h|--help)    usage; exit 0 ;;
    *) echo "ERROR: unknown option: $1" >&2; usage >&2; exit 2 ;;
  esac
done

if [[ -z "$SRC" ]]; then
  echo "ERROR: --src <local_vendor_dir> is required" >&2
  usage >&2
  exit 2
fi

reject_network "$SRC" "--src"
reject_network "$DST" "--dst"
[[ -n "$SYS_SRC" ]] && reject_network "$SYS_SRC" "--system-src"
[[ -n "$MANIFEST" ]] && reject_network "$MANIFEST" "--manifest"

reject_git_dst "$DST"
[[ -n "$MANIFEST" ]] && reject_git_dst "$MANIFEST"

SRC="$(realpath -- "$SRC")"
if [[ ! -d "$SRC/lib64/camera/components" ]]; then
  echo "ERROR: $SRC does not look like an Android vendor directory (missing lib64/camera/components)" >&2
  exit 1
fi

if [[ -z "$MANIFEST" ]]; then
  MANIFEST="$DST/SHA256SUMS.vendor"
fi

# Minimal vendor DT_NEEDED closure when paired with runtime/libcamx{commonutils,csl,imageformatutils}.so shims.
VENDOR_LIBS=(
  "lib64/camera/components/com.qti.stats.aec.so"
  "lib64/camera/components/com.qti.stats.aecxcore.so"
  "lib64/camera/components/com.qti.stats.af.so"
  "lib64/camera/components/com.qti.stats.awb.so"
  "lib64/camera/components/com.qti.stats.pdlib.so"
  "lib64/com.qti.stats.common.so"
  "lib64/libbase.so"
  "lib64/libc++.so"
  "lib64/libcamxcoreutils.so"
  "lib64/libcamxsettingsmanager.so"
  "lib64/libcutils.so"
  "lib64/libopencv3a.so"
  "lib64/libtinyxml2.so"
  "lib64/libutils.so"
  "lib64/libz.so"
)

# Actual Y900 (TB522FU) camera tuning bins (rear main is txd_ov13b10_main).
TUNED_BINS=(
  "lib64/camera/com.qti.tuned.txd_ov13b10_main.bin"
  "lib64/camera/com.qti.tuned.ofilm_sc820acs_front.bin"
  "lib64/camera/com.qti.tuned.qtech_ov02b10.bin"
)
if [[ "$INCLUDE_ALT_OV13" -eq 1 ]]; then
  TUNED_BINS+=("lib64/camera/com.qti.tuned.qtech_ov13b10_main.bin")
fi

# Optional Bionic loader & system libs (only if --system-src is supplied).
SYSTEM_FILES=(
  "bin/linker64"
  "lib64/bootstrap/libc.so"
  "lib64/bootstrap/libdl.so"
  "lib64/bootstrap/libm.so"
  "lib64/libc++.so"
  "lib64/libdl_android.so"
  "lib64/liblog.so"
  "lib64/libsync.so"
  "lib64/libvndksupport.so"
)

# 1. Pre-flight verify all source files exist and are readable.
MISSING=0
for rel in "${VENDOR_LIBS[@]}" "${TUNED_BINS[@]}"; do
  if [[ ! -r "$SRC/$rel" ]]; then
    echo "MISSING: $SRC/$rel" >&2
    MISSING=1
  fi
done
if [[ -n "$SYS_SRC" ]]; then
  SYS_SRC="$(realpath -- "$SYS_SRC")"
  for rel in "${SYSTEM_FILES[@]}"; do
    if [[ ! -r "$SYS_SRC/$rel" ]]; then
      echo "MISSING: $SYS_SRC/$rel" >&2
      MISSING=1
    fi
  done
fi
if [[ "$MISSING" -ne 0 ]]; then
  echo "ERROR: one or more required proprietary files are missing" >&2
  exit 1
fi

echo "=== Y900 Stock 3A Local Extractor ==="
echo "SRC=$SRC"
[[ -n "$SYS_SRC" ]] && echo "SYS_SRC=$SYS_SRC"
echo "DST=$DST"
echo "MANIFEST=$MANIFEST"
echo "DRY_RUN=$DRY_RUN"

if [[ "$DRY_RUN" -eq 1 ]]; then
  for rel in "${VENDOR_LIBS[@]}"; do
    base="$(basename -- "$rel")"
    hash="$(sha256sum "$SRC/$rel" | awk '{print $1}')"
    if [[ "$rel" == lib64/camera/components/* ]]; then
      echo "[DRY-RUN] install -m 0644 $SRC/$rel -> $DST/vendor/lib64/camera/components/$base  sha256=$hash"
    else
      echo "[DRY-RUN] install -m 0644 $SRC/$rel -> $DST/vendor/lib64/$base  sha256=$hash"
    fi
  done
  for rel in "${TUNED_BINS[@]}"; do
    base="$(basename -- "$rel")"
    hash="$(sha256sum "$SRC/$rel" | awk '{print $1}')"
    echo "[DRY-RUN] install -m 0644 $SRC/$rel -> $DST/tuning/$base  sha256=$hash"
  done
  if [[ -n "$SYS_SRC" ]]; then
    for rel in "${SYSTEM_FILES[@]}"; do
      hash="$(sha256sum "$SYS_SRC/$rel" | awk '{print $1}')"
      mode="0644"
      [[ "$rel" == "bin/linker64" ]] && mode="0755"
      echo "[DRY-RUN] install -m $mode $SYS_SRC/$rel -> $DST/system/$rel  sha256=$hash"
    done
  fi
  echo "DRY_RUN_OK (no files written)"
  exit 0
fi

# 2. Install files with explicit permissions and log SHA256s.
install -d -m 0755 "$DST/vendor/lib64/camera/components" "$DST/tuning" "$DST/runtime"
[[ -n "$SYS_SRC" ]] && install -d -m 0755 "$DST/system/bin" "$DST/system/lib64/bootstrap"
install -d -m 0755 "$(dirname -- "$MANIFEST")"

TMP_MAN="$(mktemp)"
trap 'rm -f "$TMP_MAN"' EXIT
{
  echo "# Y900 Stock 3A local extraction manifest (DO NOT REDISTRIBUTE OR COMMIT)"
  echo "# generated_utc=$(date -u +%Y-%m-%dT%H:%M:%SZ)"
} > "$TMP_MAN"

copy_and_hash() {
  local src_file="$1"
  local dst_file="$2"
  local mode="$3"
  local label="$4"
  install -m "$mode" "$src_file" "$dst_file"
  local h_src h_dst
  h_src="$(sha256sum "$src_file" | awk '{print $1}')"
  h_dst="$(sha256sum "$dst_file" | awk '{print $1}')"
  if [[ "$h_src" != "$h_dst" ]]; then
    echo "ERROR: SHA256 mismatch after copying $label" >&2
    exit 1
  fi
  echo "$h_dst  $label" >> "$TMP_MAN"
}

for rel in "${VENDOR_LIBS[@]}"; do
  base="$(basename -- "$rel")"
  if [[ "$rel" == lib64/camera/components/* ]]; then
    copy_and_hash "$SRC/$rel" "$DST/vendor/lib64/camera/components/$base" 0644 "vendor/lib64/camera/components/$base"
  else
    copy_and_hash "$SRC/$rel" "$DST/vendor/lib64/$base" 0644 "vendor/lib64/$base"
  fi
done

for rel in "${TUNED_BINS[@]}"; do
  base="$(basename -- "$rel")"
  copy_and_hash "$SRC/$rel" "$DST/tuning/$base" 0644 "tuning/$base"
done

if [[ -n "$SYS_SRC" ]]; then
  for rel in "${SYSTEM_FILES[@]}"; do
    mode="0644"
    [[ "$rel" == "bin/linker64" ]] && mode="0755"
    copy_and_hash "$SYS_SRC/$rel" "$DST/system/$rel" "$mode" "system/$rel"
  done
fi

install -m 0644 "$TMP_MAN" "$MANIFEST"
echo "EXTRACTED_OK dst=$DST manifest=$MANIFEST"
echo "NOTE: runtime/{libcamxcommonutils,libcamxcsl,libcamximageformatutils}.so and stock_3a_worker are shipped by y900-ipe-3a at /usr/lib/y900-ipe/stock-3a/."

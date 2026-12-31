#!/usr/bin/env bash
# Privacy-safe build environment for the Y900 Linux kernel, using a fresh
# tracked-only source snapshot and a fresh output directory. Does not mutate
# the source checkout. Used only on build hosts, never on the Y900 tablet.
set -euo pipefail

usage() {
  cat >&2 <<'EOF'
usage: kernel-build-env.sh --source LINUX_GIT_TREE --output NEW_OUTPUT_DIR [--work NEW_WORK_DIR]

Copies tracked files (current working-tree contents, no untracked build output)
from LINUX_GIT_TREE into a new work directory, sets fixed privacy-safe compiler
and kbuild environment, runs y900/build-kernel.sh there, then audits all output
files with kernel-check.py. The source checkout is never modified.
EOF
  exit 64
}

SOURCE=
OUTPUT=
WORK=
while (($#)); do
  case "$1" in
    --source) (($# >= 2)) || usage; SOURCE=$2; shift 2 ;;
    --output) (($# >= 2)) || usage; OUTPUT=$2; shift 2 ;;
    --work) (($# >= 2)) || usage; WORK=$2; shift 2 ;;
    -h|--help) usage ;;
    *) echo "unknown argument: $1" >&2; usage ;;
  esac
done
[[ -n $SOURCE && -n $OUTPUT ]] || usage
command -v git >/dev/null || { echo "git is required" >&2; exit 1; }
command -v tar >/dev/null || { echo "tar is required" >&2; exit 1; }
command -v python3 >/dev/null || { echo "python3 is required" >&2; exit 1; }

SOURCE=$(realpath "$SOURCE")
[[ -d $SOURCE/.git ]] || SOURCE=$(git -C "$SOURCE" rev-parse --show-toplevel)
[[ -x $SOURCE/y900/build-kernel.sh || -f $SOURCE/y900/build-kernel.sh ]] || {
  echo "not a Y900 kernel tree (missing y900/build-kernel.sh): $SOURCE" >&2; exit 1;
}
OUTPUT=$(realpath -m "$OUTPUT")
FORBIDDEN_HOME=$(realpath -m "${HOME:-/nonexistent}")
if [[ -n $WORK ]]; then
  WORK=$(realpath -m "$WORK")
  [[ ! -e $WORK ]] || { echo "work path already exists; choose a fresh directory: $WORK" >&2; exit 1; }
else
  WORK_PARENT=$FORBIDDEN_HOME/.cache/y900-kernel-builds
  mkdir -p "$WORK_PARENT"
  WORK=$(mktemp -d "$WORK_PARENT/run.XXXXXX")
fi
for path in "$SOURCE" "$OUTPUT" "$WORK"; do
  [[ $path != *$'\n'* && $path != *$'\t'* && $path != *' '* && $path != *=* && $path != *:* ]] || {
    echo "path must not contain whitespace or '=': $path" >&2; exit 1;
  }
done
case "$WORK" in "$SOURCE"|"$SOURCE"/*) echo "work must be outside source checkout" >&2; exit 1;; esac
case "$OUTPUT" in "$SOURCE"|"$SOURCE"/*) echo "output must be outside source checkout" >&2; exit 1;; esac
case "$OUTPUT" in "$WORK"|"$WORK"/*) echo "output must be outside work directory" >&2; exit 1;; esac
case "$WORK" in "$OUTPUT"|"$OUTPUT"/*) echo "work must be outside output directory" >&2; exit 1;; esac
if [[ -e $OUTPUT ]]; then
  [[ -d $OUTPUT && -z $(find "$OUTPUT" -mindepth 1 -maxdepth 1 -print -quit) ]] || {
    echo "output directory must not exist or must be empty: $OUTPUT" >&2; exit 1;
  }
fi
mkdir -p "$OUTPUT" "$WORK/src" "$WORK/tmp" "$WORK/out"

# Snapshot tracked working-tree contents only. Untracked old .o/.ko/artifacts in
# the source checkout are intentionally excluded from the fresh build tree.
(
  cd "$SOURCE"
  git -c core.quotePath=false ls-files -z |
    tar --null --no-recursion -T - -cf - |
    tar --no-same-owner --no-overwrite-dir -xf - -C "$WORK/src"
)
[[ -f $WORK/src/y900/build-kernel.sh ]] || { echo "snapshot lacks y900/build-kernel.sh" >&2; exit 1; }

export KBUILD_BUILD_USER=y900
export KBUILD_BUILD_HOST=y900-build
export KBUILD_BUILD_VERSION="${KBUILD_BUILD_VERSION:-1}"
export LC_ALL=C TZ=UTC
export TMPDIR="$WORK/tmp"
export Y900_BUILD_TMP="$WORK/tmp"
export OUT="$OUTPUT"

# Deliberately replace inherited flag strings: stale KCFLAGS/KRUSTFLAGS must not
# re-introduce host paths. C debug/macro/file paths and Rust paths are rewritten
# before compilation, including extra modules and the temporary audio build.
KCFLAGS="-ffile-prefix-map=$WORK/src=/y900/linux"
KCFLAGS+=" -fdebug-prefix-map=$WORK/src=/y900/linux"
KCFLAGS+=" -fmacro-prefix-map=$WORK/src=/y900/linux"
for mapped in "$WORK":/y900-build "$WORK/tmp":/y900-build/tmp "$WORK/out":/y900-build/out; do
  from=${mapped%%:*}
  to=${mapped#*:}
  KCFLAGS+=" -ffile-prefix-map=$from=$to -fdebug-prefix-map=$from=$to -fmacro-prefix-map=$from=$to"
done
export KCFLAGS

RUSTFLAGS_SAFE="--remap-path-scope=all --remap-path-prefix=$WORK/src=/y900/linux --remap-path-prefix=$WORK=/y900-build"
if command -v rustc >/dev/null 2>&1; then
  RUST_SYSROOT=$(rustc --print sysroot)
  RUSTFLAGS_SAFE+=" --remap-path-prefix=$RUST_SYSROOT=/rust"
  for cargo_path in "${CARGO_HOME:-$HOME/.cargo}/registry" "${CARGO_HOME:-$HOME/.cargo}/git"; do
    [[ -d $cargo_path ]] && RUSTFLAGS_SAFE+=" --remap-path-prefix=$cargo_path=/cargo"
  done
fi
export KRUSTFLAGS="$RUSTFLAGS_SAFE"

if [[ -d ${HOME:-/nonexistent}/.cargo/bin ]]; then
  export PATH="$HOME/.cargo/bin:$PATH"
fi

echo "fresh kernel snapshot: $WORK/src (source untouched: $SOURCE)"
echo "fresh kernel output:   $OUTPUT"
(
  cd "$WORK/src"
  bash y900/build-kernel.sh
)

python3 "$(dirname "$0")/kernel-check.py" \
  --output "$OUTPUT" \
  --forbid-prefix "$SOURCE" \
  --forbid-prefix "$WORK" \
  --forbid-prefix "$FORBIDDEN_HOME" \
  --report "$WORK/privacy-report.json"
echo "privacy-safe kernel build finished; output: $OUTPUT"
echo "privacy audit report: $WORK/privacy-report.json"

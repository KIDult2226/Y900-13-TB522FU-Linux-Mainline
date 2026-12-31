#!/usr/bin/env bash
set -euo pipefail

ROOT=$(cd -- "$(dirname -- "$0")" && pwd)
PATCH="$ROOT/qdl-rs-patches/0001-verified-gpt-and-bounded-reads.patch"
PIN=6f9d0e2435dae819e631b041377ae75073fcb633
SRC=${1:?usage: build-qdl-rs-patched.sh /path/to/qdl-rs-source-copy}

actual=$(git -C "$SRC" rev-parse HEAD)
[[ "$actual" == "$PIN" ]] || {
    echo "qdl-rs source commit mismatch: expected $PIN, got $actual" >&2
    exit 2
}

if ! grep -q '^mod gpt_verify;' "$SRC/cli/src/main.rs"; then
    git -C "$SRC" apply --check "$PATCH"
    git -C "$SRC" apply "$PATCH"
fi

export TMPDIR=${TMPDIR:-"$PWD/.tmp-qdl-rs"}
export CARGO_TARGET_DIR=${CARGO_TARGET_DIR:-"$PWD/.cargo-target-qdl-rs"}
mkdir -p "$TMPDIR" "$CARGO_TARGET_DIR"
(
    cd "$SRC"
    cargo fmt --all -- --check
    cargo build --release --offline -p qdl-rs
    cargo test --offline -p qdl-rs
    RUSTFLAGS="-Dwarnings" cargo clippy --offline --all-targets --all-features -- -Dwarnings
)
printf 'Patched binary: %s\n' "$CARGO_TARGET_DIR/release/qdl-rs"

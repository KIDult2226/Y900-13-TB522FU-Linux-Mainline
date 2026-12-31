#!/usr/bin/env bash
# Assemble only explicitly approved files into the distributable directory.
set -euo pipefail
cd "$(dirname "$0")/../.."
[[ $# == 2 && -d $1 && -d $2 && -n ${GITHUB_SHA:-} ]] || exit 2
inputs=$(realpath "$1")
out=$(realpath "$2")
[[ -s $out/power-mode.txt && -s $out/ppd.json && -s $out/rootfs.ext4.zst && -s $out/packages.txt && ! -e $out/SHA256SUMS ]]
install -m644 "$inputs/kernel/boot_b.img" "$out/boot_b.img"
install -m644 "$inputs/kernel/sources.json" "$out/kernel.json"
install -m644 "$inputs/packages/sources.json" "$out/packages.json"
printf '%s\n' "$GITHUB_SHA" > "$out/revision.txt"
for file in flash/arch/{install-full.py,flash-full.py,make-firmware-overlay.sh,firmware-manifest.tsv} \
            flash/arch/build-qdl-rs-patched.sh flash/arch/qdl-rs-patches/{0001-verified-gpt-and-bounded-reads.patch,README.md} \
            firmware/npu/cdsp.* firmware/npu/cdsp_dtb.* \
            audio/firmware/{aw88461_acf.bin,TB522FU-skt-tplg.bin} \
            docs/FULL-*.md; do
    install -Dm644 "$file" "$out/$file"
done
cd "$out"
find . -type f -not -name SHA256SUMS -printf '%P\0' | LC_ALL=C sort -z | xargs -0 sha256sum > SHA256SUMS
python3 flash/arch/install-full.py verify

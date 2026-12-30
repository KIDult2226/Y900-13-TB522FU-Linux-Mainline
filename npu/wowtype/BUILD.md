# WowType 0.7.18+npu build recipe

> **Never build on the Y900 tablet.** Run all steps below on a maintainer workstation (cross or native aarch64 container) or a GitHub-hosted `ubuntu-24.04-arm` runner.

- Upstream: <https://github.com/Gloridust/WowType.git>
- Base commit: `de0aa92619f48c1554c863f4f54fbba7308b5b28`
- Source snapshot (public release `y900-device-support-20261230`): `wowtype-0.7.18-npu-source.tar.zst` (includes modified tracked files + untracked NPU/streaming files; excludes target/build dirs)
- Runtime tree (public release `y900-device-support-20261230`): `wowtype-npu-runtime.tar.zst` (`/usr/local/lib/wowtype-npu/{qnn,dsp,ort}`)
- Tracked diff: `patches/tracked-changes-vs-de0aa926.patch`
- Changed/untracked file hashes: `patches/changed-files.sha256`

Reference installed artifacts from this source:
- `/usr/lib/fcitx5/libwowtype.so` sha256 `b307e90c4f82327b83486821d2da1dc539cc3de3e3784a8f65832d634410cc95`
- `wowtype-npu-0.7.18.npu1-1-aarch64.pkg.tar.zst` sha256 `033986c2b71ac7bcab9e83dd11692b76d26d26cedb0f91b8e40312aceb0ae8a`
- package staging tar sha256 `2b798472846e93d746b4cfd30148b8b20e146d53de0696ec22cc602560867df6`

## Build (aarch64 workstation / container only)

1. Extract `wowtype-0.7.18-npu-source.tar.zst` into an isolated directory.
2. Rust core staticlib + fcitx5 addon:
   ```bash
   cargo build --release --locked -p wowtype-core --lib
   cmake -S fcitx5-addon -B build-npu -DCMAKE_BUILD_TYPE=Release \
     -DCMAKE_INSTALL_PREFIX=/usr -DWOWTYPE_VERSION=0.7.18+npu
   cmake --build build-npu -j"$(nproc)"
   ```
   Output: `build-npu/libwowtype.so` (installed as `/usr/lib/fcitx5/libwowtype.so`).
3. Optional CLI tools: build the WowType workspace binaries (`wowtype-check`/`wowtype-show`/`wowtype-sync`/`wowtype-config`) with cargo as packaged by upstream CMake/scripts.
4. Stage package tree:
   `DESTDIR="$PWD/stage" cmake --install build-npu --prefix /usr`
   Add the CLI binaries and unpack `wowtype-npu-runtime.tar.zst` into `stage/` (`/usr/local/lib/wowtype-npu/{qnn,dsp,ort}`). Vendor runtime binaries keep their original licenses and are not committed to git; the official ASR model (`wowtype_asr_masked.onnx`) is not redistributed and goes under `~/.local/share/wowtype/wtlocal/npu/`.
   Archive `stage/usr` as `.tar.zst`, point `PKGBUILD` `sha256sums` at it, run `makepkg` on the build host, then install the resulting `.pkg.tar.zst` on Y900 with `sudo pacman -U`.
5. NPU model/runtime env defaults (`voice/src/wtlocal/npu.rs`):
   - `WOWTYPE_NPU_DIR=/usr/local/lib/wowtype-npu`
   - `WOWTYPE_NPU_MODEL=<user wtlocal>/npu/wowtype_asr_masked.onnx`
   - `WOWTYPE_NPU_QNN=<root>/qnn`, `WOWTYPE_NPU_DSP=<root>/dsp`, `WOWTYPE_NPU_ORT=<root>/ort/libonnxruntime.so`
   - `WOWTYPE_NPU_PERF=burst`
   - Graph exporter: `tools/npu_export_onnx.py` (fixed 20s shape: 2000 frames -> 400 tokens masked+argmax for ONNX Runtime QNN EP).
   - Voice streaming addon: `WOWTYPE_VOICE_STREAM` defaults on (`0` disables); `WOWTYPE_VOICE_WAV` / `WOWTYPE_VOICE_WAV_PACE_MS` are for isolated synthetic testing only.
6. Obtain the official WowType data archive (`wowtype-data-rime-ice-2026.12.04.8.tar.gz` or newer) separately from upstream and verify its checksum.

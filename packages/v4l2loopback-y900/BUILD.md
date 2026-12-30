# v4l2loopback-y900

Y900-patched v4l2loopback 0.15.4 (`sysfs` capture_open/capture_streaming/reader_count plus wemeet `memory=0`/nonblocking repeat compatibility). Package `0.15.4-4` ships the prebuilt module (`this_module=0x500`) for kernel `7.4.0-rc7-tb522fu-loom10` (#190, `y900-loom10-20261230-ipa4`) in public release [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230), together with the persistent module-load/modprobe configs. It is marked `manual` because rebuilding requires the exact running kernel build tree.

Rebuild on the maintainer workstation (cross compile against the running kernel tree; never build on Y900):

```sh
make -C <linux-repo> ARCH=arm64 LLVM=1 \
  M=$PWD/v4l2loopback-y900-0.15.4 modules
cp v4l2loopback-0.15.4-y900-sysfs.ko v4l2loopback-y900-0.15.4/v4l2loopback-0.15.4-y900-sysfs.ko
# verify readelf -SW shows .gnu.linkonce.this_module size 0x500 for current loom10 kernel
tar --zstd -cf v4l2loopback-y900-0.15.4-4.tar.zst v4l2loopback-y900-0.15.4
sha256sum v4l2loopback-y900-0.15.4-4.tar.zst
```

Update `sha256sums` and `KERNELVER` in `PKGBUILD`, upload the source tarball to the `y900-local-pkgs` `build-inputs` prerelease (or place it alongside `PKGBUILD` in `y900-porting/packages/v4l2loopback-y900/`), then build on a workstation or GitHub-hosted arm64 runner (never on the Y900 tablet):

```sh
gh workflow run build-local.yml -R KIDult2226/y900-local-pkgs \
  -f package=v4l2loopback-y900 -f rebuild=true -f allow_manual=true
# Download the built package on Y900 via sync_release_repo.py or public release, then:
sudo pacman -U v4l2loopback-y900-*.pkg.tar.zst
```

After a kernel update the module version/vermagic must be rebuilt and the package reinstalled; otherwise v4l2loopback will fail to load on boot. The sysfs attributes appear at `/sys/devices/virtual/video4linux/video42/{capture_open,capture_streaming,reader_count}`.

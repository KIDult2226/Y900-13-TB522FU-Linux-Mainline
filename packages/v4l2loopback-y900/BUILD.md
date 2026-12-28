# v4l2loopback-y900

Y900-patched v4l2loopback 0.15.4 (`sysfs` capture_open/capture_streaming/reader_count plus wemeet `memory=0`/nonblocking repeat compatibility). The package ships the prebuilt module for kernel `7.4.0-rc7-tb522fu-loom10` and the persistent module-load/modprobe configs; it is marked `manual` because rebuilding requires the exact running kernel build tree.

Rebuild on the host (cross compile against the running kernel tree):

```sh
make -C ~/Y900/tmp/rear-work/out-rear ARCH=arm64 LLVM=1 \
  M=$PWD/v4l2loopback-y900-0.15.4 modules
cp v4l2loopback-0.15.4-y900-sysfs.ko v4l2loopback-y900-0.15.4/v4l2loopback-0.15.4-y900-sysfs.ko
tar --zstd -cf v4l2loopback-y900-0.15.4.tar.zst v4l2loopback-y900-0.15.4
sha256sum v4l2loopback-y900-0.15.4.tar.zst
```

Update `sha256sums` and `KERNELVER` in `PKGBUILD`, push the source tarball to `~/.cache/y900-daily/apps/v4l2loopback-y900/src/`, then on Y900:

```sh
python3 scripts/build_local.py --package v4l2loopback-y900 --rebuild --allow-manual
sudo pacman -S v4l2loopback-y900
```

After a kernel update the module version/vermagic must be rebuilt and the package reinstalled; otherwise v4l2loopback will fail to load on boot. The sysfs attributes appear at `/sys/devices/virtual/video4linux/video42/{capture_open,capture_streaming,reader_count}`.

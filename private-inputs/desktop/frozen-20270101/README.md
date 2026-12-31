# Frozen Y900 desktop package handoff — 2027-01-01

Rootfs integration handoff. This directory contains seven exact-version ARM64
desktop package files and the separately owned `y900-porting-services` hardware
companion. It is not a release, repository database, or instruction to install
on the tablet.

The six Dux/Quickshell packages are the exact public assets from
`desktop-2026.12.31.4`. The niri package was built by the authorized native
ARM64 GitHub Actions workflow from source commit
`3f91eb83859401bf145509e4304e0f4ff8183b05`:
https://github.com/KIDult2226/desktop-env-forks/actions/runs/53015765423
Its package metadata is exact and all 16 `/usr` entries in `.MTREE` match the
installed tablet package database by path, size, and SHA-256. Its rebuilt
package/archive bytes are not claimed identical to the unavailable historical
archive; see `MANIFEST.tsv`.

`companions/y900-porting-services-1.0.0-26-aarch64.pkg.tar.zst` is the
unmodified original package asset from
`KIDult2226/Y900-13-TB522FU-Linux-Mainline`,
`y900-device-support-20261230`. It is separate from the desktop stack; it
provides the active `y900-lpm-bias.service`.

`SHA256SUMS` covers this README, the manifest, and all eight package files.
Verify from this directory:

```sh
sha256sum -c SHA256SUMS
```

The existing files directly under `../candidate/desktop/packages/` were not
overwritten. In particular, that directory already had a same-version niri
file with a different hash; the verified rebuild is provided here under this
dated handoff directory.
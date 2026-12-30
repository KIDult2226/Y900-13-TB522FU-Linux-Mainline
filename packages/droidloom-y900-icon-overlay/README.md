# droidloom-y900-icon-overlay

Prebuilt `droidloom-y900-icon-overlay-1.0.0-1-aarch64.pkg.tar.zst` is published in [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) and installed on the frozen Y900 board (`1.0.0-1`).

Installs `DroidloomFrameworkDisplayOverlay.apk` to
`/usr/local/share/droidloom/` and registers it as a static vendor RRO override
at `/vendor/overlay/DroidloomFrameworkDisplayOverlay.apk` through
`/etc/droidloom/cell.json` -> `android_file_overrides`.

The APK adds a circular `config_icon_mask` to the existing framework display
overlay. Android's `AdaptiveIconDrawable` and SettingsLib
`AdaptiveIconShapeDrawable` both read this framework string, so adaptive app
icons and Settings top-level icon tiles render circular without Launcher3 or
ThemePicker.

Pacman install/upgrade hooks patch `cell.json` automatically; removal removes
the override. Backup is kept at
`/var/lib/tb522fu/droidloom-y900-icon-overlay/cell.json.before`. Restart
DroidLoom (or reboot) after install/upgrade so the static overlay is loaded.

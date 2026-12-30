# droidloom-y900-inputflinger

Prebuilt `droidloom-y900-inputflinger-1.0.0-1-aarch64.pkg.tar.zst` is published in [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) and installed on the frozen Y900 board (`1.0.0-1`).

Installs the Y900 `libinputflinger.so` override from DroidLoom release
`y900-inputflinger-20261224` to `/usr/local/share/droidloom/` and replaces the
existing `/etc/droidloom/cell.json` `android_file_overrides` entry targeting
`/system/lib64/libinputflinger.so` (backup kept at
`/var/lib/tb522fu/droidloom-y900-inputflinger/cell.json.before`).

The release fixes a `system_server` abort (`RefCell already borrowed` in
`DroidloomInput` stderr logging) caused by duplicate Rust std symbols exported
from `libinputflinger.so` and `libinput.so`, and preserves the Y900 WeChat
ActivityEmbedding touch patch.

Binary SHA-256:
`90c827c5116e4192aa041a9e9fc877477b0a76406d4e4b06c66c87c50b1f6159`
(Build ID `92ecf0dfc15893076ee0edbd1d7105d9`). Pacman install/upgrade hooks
apply the override; removal restores the saved previous source
(`/usr/lib/droidloom/current/lib64/libinputflinger.so` by default). Restart
DroidLoom (or reboot) after install/upgrade.

`droidloom-image` upgrades can rewrite `cell.json` and drop local overrides;
re-run `/usr/local/libexec/droidloom-y900-inputflinger-apply apply` afterwards
if needed. Rollback: remove the package (or restore the backup) and restart
DroidLoom.

# droidloom-y900-notification-sound

Prebuilt `droidloom-y900-notification-sound-1.0.0-3-aarch64.pkg.tar.zst` is published in [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) and installed on the frozen Y900 board (`1.0.0-3`).

Makes DroidLoom Android use the Y900 host desktop's notification sound instead of
Android's bundled default `pixiedust.ogg`.

Android's `Settings.System.NOTIFICATION_SOUND` is already
`content://media/internal/audio/media/92?title=Pixie%20Dust&canonical=1`; MediaProvider
maps that to `/product/media/audio/notifications/pixiedust.ogg`. WeChat/QQ default
notification channels use `content://settings/system/notification_sound`, so they
follow the same file.

The package registers a DroidLoom `android_file_overrides` entry:

```text
/usr/local/share/droidloom/notifications/pixiedust.ogg
  -> /product/media/audio/notifications/pixiedust.ogg
```

The host helper resolves the normal DMS notification sound (`message` event) using
the same `useSystemSoundTheme` / `gsettings org.gnome.desktop.sound theme-name` /
event-name discovery order as `DankMaterialShell` `AudioService.qml`, copies Ogg
Vorbis directly (or transcodes non-Ogg sources with `ffmpeg`), and writes in place
so the bind-mounted Android file keeps the same inode. A user path unit watches
DMS settings, dconf, and sound theme directories and refreshes the file without a
DroidLoom restart. The path unit deliberately watches only the exact settings/dconf
files (not broad sound-theme directories, which caused trigger storms), and the
service disables systemd's start-rate limit on 1.0.0-2. On the current Y900 setup (`theme-name=ocean` falling back to
`freedesktop`), the normal notification sound resolves to
`/usr/share/sounds/freedesktop/stereo/dialog-information.oga`.

DroidLoom's `droidloom-package-helper after-install` regenerates
`/etc/droidloom/cell.json` from its template on `droidloom-runtime` /
`droidloom-image` / `droidloom-base` / `droidloom-gapps` upgrades and drops local
`android_file_overrides` entries. Package 1.0.0-3 restores the notification entry
persistently:

- `/usr/share/libalpm/hooks/91-droidloom-y900-notification-sound.hook` runs
  `apply` after Droidloom's own `90-droidloom-installed.hook` post-transaction;
- `/etc/systemd/system/droidloomd.service.d/60-y900-notification-sound.conf`
  runs `apply` as an `ExecStartPre` before the Android cell starts;
- a root path unit watches `/etc/droidloom/cell.json` and re-applies the override
  if another tool rewrites it; `apply` is idempotent and does not rewrite
  `cell.json` when the entry already matches, so the watcher cannot loop.

Installation applies the `cell.json` override; restart DroidLoom (or reboot) once
to mount it. Removal restores/removes the override; restart DroidLoom afterwards.
Per-app custom channel sounds (for example some WeChat VOIP/GMS channels) are
intentionally left to Android; Android notification volume/DND/vibration policy
remains unchanged.

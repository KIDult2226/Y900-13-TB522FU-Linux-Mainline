# y900DolbyProfile — DMS Control Center widget

Editable Dux/DMS Control Center tile for switching the Y900 Dolby DAP
profiles (`dynamic`, `movie`, `music`, `game`, `loud`), landscape/portrait
tuning, and the optional post-DAP LSP loudness chain.

Requires `y900-dolby-dap 1.0.0-7` (installs `/usr/bin/y900-dolby-switch` and
`/usr/bin/y900-dolby-post`).

## Install on Y900

```bash
mkdir -p ~/.config/dms/plugins/y900DolbyProfile
cp plugin.json DolbyProfileWidget.qml dolby-status.sh ~/.config/dms/plugins/y900DolbyProfile/
chmod 755 ~/.config/dms/plugins/y900DolbyProfile/dolby-status.sh
```

Then enable the plugin and add it to the Control Center editable grid
(`controlCenterWidgets`, id `plugin_y900DolbyProfile`, e.g. 4x1) using
`~/.config/dms/plugin_settings.json` and `~/.config/dms/settings.json` or the
DMS Control Center edit mode. Apply/reload with:

```bash
dms ipc call plugins enable y900DolbyProfile
dms ipc call plugins reload y900DolbyProfile
dms ipc call plugins status y900DolbyProfile   # loaded
```

The tile shows the current profile/orientation and post-chain state; tap it
to expand the detail panel and switch profiles/orientation or toggle the post
chain. Profile changes use SIGHUP (no restart); toggling the post chain briefly
restarts `y900-dolby.service`.

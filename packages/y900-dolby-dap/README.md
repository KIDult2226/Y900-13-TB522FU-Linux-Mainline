# y900-dolby-dap

Y900 local package (pkgrel 6) for exact stock Android Dolby DAP2 processing on
Y900 internal speakers. Installs the glibc LADSPA bridge, Bionic helper and
vendor runtime closure, 11 DMS profile parameter files (8 new + 3 legacy), PipeWire filter-chain
config, launcher/switch scripts, and `y900-dolby.service`.

## Sources (local build inputs)

- `y900-dolby-dap-src-1d71b5cd.tar.gz`: source snapshot of
  `KIDult2226/y900-porting` `audio/dolby-dap/` on branch
  `audio-dap3-20261228` (commit `8ef843e`), staged on private `build-inputs`.
  Adds explicit dynamic/movie/music/game landscape/portrait profile export,
  speaker-sink `channelVolumes` -> Q4 dB `preg` sync over helper fd 3, SIGHUP
  live profile reload, and helper pidfile/atomic switch support.
- `y900-dolby-runtime-20261228.tar.zst`: proprietary Y900 runtime inputs
  (Android linker64, rebuilt Bionic helper with pregain control/SIGHUP/pidfile,
  `libswdapaidl.so` dependency closure, 11 profile files (8 new + 3 legacy)), staged on private
  `build-inputs`; extracted to `usr/` by makepkg.
- Recipe/build workflow: `build: auto` in `inventory.json`; keep
  `options=(!strip)` so the service's SHA256SUMS checks pass. The bridge now
  links `libpipewire-0.3` (`makedepends=('pipewire' 'pkgconf')`).

## Install / test notes

1. `sudo pacman -U y900-dolby-dap-1.0.0-6-aarch64.pkg.tar.zst` (or install from
   prerelease via `sync_release_repo.py --tag ...`).
2. Stop/disable `y900-stockdax.service` (and any old rotation watcher that
   restarts it) before starting `y900-dolby.service`; both create the same
   `y900.internal.stockdax` PipeWire nodes.
3. `systemctl --user enable --now y900-dolby.service`; verify active, no
   sandboxing issue, `pw-dump` shows `y900.internal.stockdax` +
   `y900.internal.stockdax.out` linked to the HiFi Speaker sink, and
   `y900-dap-helper` runs after first audio.
4. Profiles:
   - `y900-dolby-switch dynamic|movie|music|game` selects the audio profile
     while keeping the current orientation.
   - `y900-dolby-switch landscape|portrait` selects orientation while keeping
     the current profile.
   - Persistent selection lives at `~/.config/y900-dolby/profile` (symlink to
     `/usr/share/y900-dolby/profiles/<profile>-<orientation>.params`).
   - When the helper is running, the switch atomically replaces the symlink and
     sends SIGHUP; the helper reloads 80 parameters at the next 512-frame block
     without restarting PipeWire. If no helper is running it falls back to a
     service try-restart. Legacy `landscape/portrait/game` names remain as
     aliases.
5. Volume sync: the bridge subscribes to the physical speaker sink
   `channelVolumes` and sends `trunc(20*log10(max_volume)*16)` clamped
   `[-2080,0]` Q4 dB to `Dap2Process::setParam('preg')`; filter nodes stay at
   unity so volume is not attenuated twice.
6. Rollback: `systemctl --user disable --now y900-dolby.service`, re-enable
   `y900-stockdax.service`, and restore
   `~/.local/share/y900-dolby/nirirotate-stockdax.rollback` to
   `~/.local/bin/y900-niri-rotate-stockdax`; uninstall package if desired.

## Verified results (board pkgrel 6, 2026-12-28)

- Offline QEMU sweep (`test_offline_sweep.py`): all four profiles
  `apply_ok=80 apply_fail=0`; `preg` Q4 sweep produces finite bounded output;
  SIGHUP reload changes profile without restart; formula unit cases match
  `libdlbpreg`.
- Board: `SHA256SUMS` passes (`ExecStartPre`); native helper `apply_ok=80
  apply_fail=0`; `pw-play` through `y900.internal.stockdax` completes (`rc=0`)
  with `.out` linked to the physical speaker sink.
- Volume 100/70/50/30%: hardware sink `channelVolumes` become
  `[1,1]/[0.342996,0.342996]/[0.125,0.125]/[0.027001,0.027001]` and bridge logs
  `pregain_q4=0/-148/-288/-501`; both filter nodes stay at `channelVolumes=1.0`
  (no double attenuation); zero `pregain_fail`.
- During continuous 12 s playback, switching dynamic/movie/game/music kept the
  same helper PID (`2752`) and logged four `reload_ok=80 reload_fail=0` groups;
  profile selection survived service restart and a full reboot (set
  `dynamic-landscape` persisted, then restored to `music-landscape`).
- Does not replace ADSP/VMAX speaker protection or dynamic calibration.

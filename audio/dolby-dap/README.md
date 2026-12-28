# Y900 Dolby DAP3 bridge

Exact stock Android Dolby DAP2 processing for the TB522FU/Y900 internal
speakers under PipeWire on Arch Linux ARM64.

Stock Android runs Dolby's Bionic `libswdapaidl.so` (`Dap2Process`) with the
DMS/DMS tuning from `vendor/etc/dolby/dax-default.xml`. The previous StockDAX
LADSPA plugin implements approximations of audio optimizer, complex EQ,
regulator, MBDRC, virtual bass, dialog enhancer, MI steering, volume leveler
and the surround/limiter path. This directory loads the original DAP2 engine
instead.

## Layout

- `bridge/y900_dap_bridge.c`: glibc LADSPA stereo plugin. It spawns the Bionic
  helper, exchanges fixed 512-frame F32 stereo blocks over a Unix socketpair,
  and reports passthrough if the helper dies. It also connects a small
  PipeWire client to the main daemon and mirrors the physical HiFi speaker
  sink `channelVolumes` into the DAP pre-gain control socket.
- `helper/y900_dap_helper.c`: Bionic ARM64 helper source. It loads
  `libswdapaidl.so`, creates `Dap2Process(1,0,1,"Dap2Process")` (same flags as
  `DapSwEffectContext`), applies a DMS parameter dump, and processes 48 kHz
  stereo blocks from stdin/stdout. A 4-byte control pipe on fd 3 accepts
  signed Q4 dB values for `Dap2Process::setParam('preg')`; `SIGHUP` reloads the
  parameter symlink live at the next 512-frame block.
- `config/dolby.conf`: PipeWire filter-chain config. Node names remain
  `y900.internal.stockdax` / `y900.internal.stockdax.out` for compatibility
  with existing routing and taps. Both filter nodes stay at unity gain.
- `service/y900-dolby.service`: user service.
- `scripts/y900-dolby-run`: waits for the main PipeWire daemon, creates the
  default `music-landscape` profile symlink when missing, and launches the
  filter-chain with the stable symlink path.
- `scripts/y900-dolby-switch`: event-driven profile selector
  (`dynamic|movie|music|game` and `landscape|portrait`). It atomically updates
  `~/.config/y900-dolby/profile` and sends SIGHUP to the running helper; when
  no helper is running it falls back to a service restart. Selection persists
  across reboots.
- `scripts/export-profiles.py`: regenerates all profile dumps from the stock
  `dax-default.xml` profile blocks on top of the extracted Music base dumps.

Proprietary runtime inputs (Android linker, helper binary, vendor `.so`
closure, generated profile parameter dumps) are **not** committed. They are
packaged privately via `KIDult2226/y900-local-pkgs` `build-inputs`; the
`y900-local-pkgs` recipe compiles the LADSPA plugin from this source tree.

## Profile parameters

Generated from the stock `dax-default.xml` via the stock DMS parameter path
(`DsContextManager` + `setSelectedProfile` + `setSelectedTuning`) and updated
from each XML profile block by `scripts/export-profiles.py`:

- `{dynamic,movie,music,game}-landscape.params`
- `{dynamic,movie,music,game}-portrait.params`

The legacy names `landscape.params` (Music landscape), `portrait.params`
(Music portrait) and `game.params` (game landscape) are also shipped so older
rotation scripts keep working. Profile differences come from the XML fields
`ieq-amount`, `dialog-enhancer-amount`, `volmax-boost`, `surround-boost`,
`volume-leveler-amount`, `mi-*-steering-enable`, `dialog-enhancer-enable`,
`volume-leveler-enable`, `graphic-equalizer-enable`,
`bass-enhancer-enable`, `hearing-protection-enable`, `ieq-enable` and the
MI enable flags; Music landscape/game are byte-identical to the previous
v1.0.0-4 base dumps.

Two parameters present in the raw DMS dump (`ieid`, `vbon`) are rejected by
`Dap2Process::setParam` with `-2`; they are removed from the packaged dumps.
Output is byte-identical before/after removal and `apply_fail=0`.

## Volume pre-gain sync

Reverse engineering of the stock `libdlbvolaidl.so` / `libdlbpreg.so` shows
the Android pre-gain path computes a Q4 dB value from the maximum linear
channel volume:

```
pregain_q4 = trunc(20 * log10(max_channel_volume) * 16)   # clamp [-2080, 0]
max_channel_volume <= 0, or <= 0x34a9c652 (~-130 dB)      -> -2080
max_channel_volume >= 1.0                                 -> 0
```

The bridge watches the physical speaker sink `channelVolumes` over a separate
PipeWire client thread and forwards that Q4 value to the helper's control
pipe; the helper calls `Dap2Process::setParam('preg')` (`0x67657270`) which
calls `dap_cpdp_pregain_set`. The filter-chain nodes remain at 1.0 and the
hardware sink keeps the PipeWire volume curve, so attenuation is not applied
twice. `preg` drives the DAP volume-leveler/compensation state (confirmed
with a `dvle=0` toggle on the host); it is not an extra external gain stage.

## Verification done on the workstation and Y900 (offline + native board)

- Bionic helper patched to interpreter `/usr/lib/y900-dolby/bin/linker64`
  runs under a staged root with only `LD_LIBRARY_PATH=/usr/lib/y900-dolby/lib64`.
- On Y900 (`y900-dolby-dap 1.0.0-4`): SHA256SUMS 47/47, native helper
  `apply_ok=80 apply_fail=0`, accepted 512-frame stereo F32 audio.
- LADSPA bridge output vs direct helper output on a 2 s stereo noise signal:
  sample-for-sample match after shift **511 frames**; SPA filter-graph test
  produced `n_input=2 n_output=2` and matched `Dap2Process` with -126 dB
  residual. (The bridge had to use the real LADSPA `PortDescriptor=int`,
  `PORT_AUDIO=0x8`; the initial 0x4/int-array mistake made PipeWire expose
  zero audio ports.)
- DAP engine itself has 512 frames latency; bridge adds 511 frames, so total
  filter latency is **1023 frames = 21.3 ms at 48 kHz**.
- Y900 user service test with PipeWire active: nodes
  `y900.internal.stockdax` / `.out` linked to the HiFi Speaker sink, `pw-play`
  through the filter spawned the helper (RSS ~10 MiB), and stopping the
  service reaped it. `y900-dolby-run` waits for the main PipeWire daemon
  (`pw-cli info 0`) before starting the filter context to avoid a cold-start
  graph race when the service pulls in `pipewire.service`.
- Tested LADSPA callback sizes 256 and 512 (arbitrary sizes are buffered);
  helper failure switches to passthrough without killing the PipeWire process.
- Legacy three dumps load with `apply_fail=0`; after profile export all 11 (8 new
  `{profile}-{orientation}` + 3 legacy) dumps load with `apply_ok=80 apply_fail=0`.
  Game output differs from Music; Music landscape matches the base dump.
- Board `y900-dolby-dap 1.0.0-6` (prerelease pacman install): continuous audio
  survived `dynamic/movie/game/music` switches with one unchanged helper PID
  and four `reload_ok=80 reload_fail=0` groups. 100/70/50/30% volume changed
  hardware sink `channelVolumes` to 1 / 0.342996 / 0.125 / 0.027001 and bridge
  logged `pregain_q4=0/-148/-288/-501` while both filter nodes stayed at unity
  (`0` `pregain_fail`). A non-default profile persisted through a full reboot.
- Firmware A/B with `y900-audio-firmware 1.0.0-8` (642c) vs `1.0.0-7` (Mojito
  full baseline) in the same 28,280 B padded topology: both expose Speaker
  without graph errors; mic-recorded pink-noise RMS median `-33.809 dBFS` vs
  `-38.176 dBFS` (+4.37 dB) with `monitor_state faulted=0 errors=0`.
- Rotation wrapper `~/.local/bin/y900-niri-rotate-stockdax` was patched to
  prefer `y900-dolby.service` and fall back to `y900-stockdax.service`; the
  board package is enabled and StockDAX disabled for the user graphical
  session. Final user desktop listening check is pending login (board was at
  the greeter when deployed).

## Build the LADSPA plugin

The plugin now needs the PipeWire client headers/libraries.

Host:

```bash
cc -std=gnu11 -O3 -fPIC -shared -Wall -Wextra -Werror \
  $(pkg-config --cflags libpipewire-0.3) \
  bridge/y900_dap_bridge.c -o y900_dap_bridge.so \
  $(pkg-config --libs libpipewire-0.3) -lpthread -lm
```

ARM64 (cross compile with an ALARM/glibc aarch64 sysroot):

```bash
Y900_ARCH_SYSROOT=/path/to/aarch64-sysroot ./build.sh
```

Production builds are done by the GitHub-hosted `y900-local-pkgs`
`build-local` workflow inside the native ALARM ARM64 container
(`makedepends=('pipewire' 'pkgconf')`).

## Runtime requirements on Y900

- ARM64 (Bionic helper/libs are aarch64 only; the LADSPA plugin is compiled
  for ALARM aarch64).
- `libswdapaidl.so` and its vendor dependency closure (including Android
  linker) under `/usr/lib/y900-dolby/lib64` and `/usr/lib/y900-dolby/bin`.
- The helper's `PT_INTERP` is `/usr/lib/y900-dolby/bin/linker64`; Bionic's
  missing `/linkerconfig/ld.config.txt` warning is harmless.
- No Android runtime, Binder service or root is required; DAP2 runs entirely
  in a normal user process.

## Status / boundaries

- Host-side QEMU sweep and Y900 service/bridge/volume/profile/persistence
  verification completed (`y900-dolby-dap 1.0.0-6`, 2026-12-28). StockDAX
  remains installed disabled as the rollback target. Idle EasyEffects
  service-mode autostart was disabled on the board (`Hidden=true` in its XDG
  autostart file, process stopped). Subjective listening, rotation on a
  physically moving panel, and Android reference SPL parity remain unverified.
- Does not replace the ADSP/hardware speaker protection or VMAX/CALI_RE path.
- The hardware speaker sink applies the PipeWire volume curve while filter
  nodes stay at 1.0; the bridge additionally mirrors the sink linear volume
  into DAP `preg` (`dap_cpdp_pregain_set`), following stock
  `libdlbvolaidl`/`libdlbpreg`, so external attenuation is not doubled.

## Rollback to StockDAX

```bash
systemctl --user disable --now y900-dolby.service
systemctl --user enable --now y900-stockdax.service
cp ~/.local/share/y900-dolby/nirirotate-stockdax.rollback \
   ~/.local/bin/y900-niri-rotate-stockdax
# optional: pacman -R y900-dolby-dap
```

The rotation wrapper installed for DAP prefers `y900-dolby.service`, falls
back to StockDAX, and uses the same landscape/portrait orientation mapping.
The StockDAX files, unit and profile pack are left untouched by the DAP package;
`~/.config/y900-dolby/profile` can remain after rollback.

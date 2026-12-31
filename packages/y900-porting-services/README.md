# Y900 porting helper services package

> **Never build on the Y900 tablet.** This tree contains the 1.0.0-26 candidate. The previous prebuilt `y900-porting-services-1.0.0-25-aarch64.pkg.tar.zst` is published in [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230) and provides manual bypass only.

Unifies the Y900 porting Python service scripts and their systemd units into
one aarch64 package (`y900-porting-services`).

## Included

- `usr/local/libexec/tb522fu-keyboard-light` + system unit
- `usr/local/libexec/tb522fu-sd-mount` + user unit
- `usr/local/bin/y900-sound` + `y900-cinema.service`
- `usr/local/libexec/tb522fu-sidekeys` + user unit
- `usr/local/libexec/y900-lid-accept` + user unit
- `usr/local/libexec/tb522fu-gaze-awake` + user unit
- `etc/modprobe.d/90-y900-ath12k.conf` (`options ath12k wowlan_enable=0`;
  workaround for WCN7850/PEACH firmware crash after long s2idle with WoWLAN)
- `usr/lib/systemd/system-sleep/00-y900-ath12k-wowlan-disable` (clears any
  runtime WoWLAN config before suspend; defense in depth for older modules)
- `usr/local/libexec/tb522fu-stylus-notify` + `etc/udev/rules.d/90-tb522fu-stylus-notify.rules`
  (zero-daemon UPower/udev stylus attach/charge/full/remove notifications)
- `usr/local/bin/pen-charge-status` (reads the native `tb522fu_stylus` power_supply
  and `/sys/module/tb522fu_pen_charger/parameters/` directly)
- `usr/local/libexec/y900-zram-setup` (RAM-scaled ZRAM/min_free tuning helper for 8+128/12+256/16+512 and all Y900 SKUs; 50% of MemTotal, cap 8 GiB, floor 1 GiB)
- `usr/local/bin/y900-charge`, `usr/local/libexec/y900-charge/{common.sh,hold-run,hold-release,release-owned.sh,y900-bypass}`,
  `etc/systemd/system/y900-charge-hold@.service`,
  `etc/udev/rules.d/90-y900-charge.rules`:
  wired bypass using the firmware's property-9 `inhibit-charge` path.
  A single holder verifies the sink, connection, input stability, battery
  temperature, capacity, current and firmware ACK. A stable USB source may
  qualify regardless of protocol, including at 5 V. The holder tolerates
  short renegotiation (5 s grace), then rechecks the attachment. Persistent
  loss or a battery safety trip releases the owned hold. The manual template
  stays static; the CLI supports `sudo y900-charge on connected` and
  `sudo y900-charge off`.
- `usr/local/libexec/y900-charge-limit`, `etc/systemd/system/y900-charge-limit.service`:
  at the applied Dux Battery → Protection limit (50–100%, default 100%)
  request a verified hold on an eligible source. Charging resumes five
  percentage points below the target. Raising the target above current
  capacity releases an automatic hold. Manual holds take priority; manual
  off suppresses immediate automatic re-entry. No firmware thresholds,
  recharge, maintenance or input-current settings are changed. Without
  adequate external power the firmware keeps control and may charge past
  the target. `y900-charge-limit get` reports the configured percentage,
  independently of the current bypass state.
- `usr/local/libexec/y900-bypass-bar`, `etc/systemd/system/y900-bypass-bar.socket`,
  `etc/systemd/system/y900-bypass-bar@.service`, `usr/share/polkit-1/actions/org.y900.charging.policy`:
  read-only snapshot socket for Dux `powerUsagePlugin` and fixed polkit
  actions for an active local desktop. Both the desktop and the automatic
  service require a matching physical PM5 verification marker.
- `.install` hook removes the obsolete `/etc/udev/hwdb.d/61-y900-nvt-pen.hwdb`
  and reloads udev/systemd after installing the charge rule.

The `/etc/y900-bypass-pm5` marker is intentionally not created by the package.
The helper returns `locked` until that marker matches the installed controller
identity, so bypass cannot silently become available on an unverified image.
The identity hash covers the driver build ID, charge controller, bar,
limit service, hold template and udev rule; after installing a new package release
(with changed controller files) the old marker intentionally fails closed and
must be refreshed only after the required PM5 acceptance check.
On a TB522FU check package integrity and `sudo y900-charge doctor`, then
verify a bounded hold and its automatic release under load. Confirm both
firmware ACKs, stable USB input, near-zero pack current while held, and no
owner after release. Only if the controller stayed unchanged and passed
that physical PM5 check, install the matching marker:

```sh
sudo sh -c 'printf "lenovo-tb522fu:connected:%s\n" "$(/usr/local/libexec/y900-bypass-bar identity)" > /etc/y900-bypass-pm5'
sudo chown root:root /etc/y900-bypass-pm5
sudo chmod 0644 /etc/y900-bypass-pm5
```

The Dux plugin overlay is in `y900-porting/configs/y900/dms/plugins/powerUsagePlugin/`
(base upstream `Daniel-42-z/dms-power-usage`); it needs `polkit` (`pkexec`) and
`inotify-tools` (`inotifywait`). The package depends on `python`, `glib2` and
`polkit`; `inotify-tools` is an optional dependency.


## Scheduler and power tuning (1.0.0-16, pending board)

- `etc/sysctl.d/90-y900-sched.conf`: sets `kernel.sched_util_clamp_min_rt_default=0`
  to stop RT/audio threads inheriting util_clamp 1024 (matches stock post_boot).
- Foreground drop-ins (`niri.service`, `dms.service`): `TimerSlackNSec=1` and
  `touch /dev/shm/y900-uclamp.trigger` so the root helper applies the configured
  `cpu.uclamp.min` (default 300) to the delegated service cgroups.
- Background drop-ins (`y900-local-sync`, `systemd-timesyncd`, `NetworkManager`,
  `plocate-updatedb`, `packagekit`, `snapper-cleanup`, `cachyos-rate-mirrors`,
  `reflector`, `paccache`, DroidLoom helper): `Nice=19`, `AllowedCPUs=0-5`,
  `TimerSlackNSec=50ms`, `y900-uclamp-set max` (default 350). Audio/media user
  units (pipewire, wireplumber, y900-cinema/studio2/dolby/stax-eq,
  easyeffects) are kept on efficiency cores `AllowedCPUs=0-5` without lowering
  priority.
- `y900-irq-affinity.service` + `90-y900-irq-affinity.rules`: balances GIC SPI
  peripheral IRQs over cpu0-3 only (never Prime cpu6-7), idempotently on boot
  and when PCI/platform/net devices are hotplugged.
- `y900-lpm-bias.service`: opens `/dev/cpu_dma_latency` and holds a 10 us
  constraint while niri reports active frames over
  `/run/y900-lpm-bias/sock`; releases to default after the 50 ms trailing
  window so static screens enter cluster-sleep-0.
- `y900-uclamp-apply.service` + `y900-uclamp-trigger.path`: root cgroup layer
  applier for foreground `cpu.uclamp.min` and background `cpu.uclamp.max` /
  `cpuset.cpus` using `/etc/y900-power-tuning.conf`.
- Tunables live in `/etc/y900-power-tuning.conf` (foreground min, background
  max/cpuset, service lists, LPM window).

The remaining units are not enabled automatically. On the tablet, enable the units
that should start with the graphical session and keep `y900-lid-accept.service`
disabled after its physical acceptance is complete.

Build on a maintainer workstation or GitHub-hosted `ubuntu-24.04-arm` container (never on Y900) with a UTF-8 locale, then install the prebuilt archive on the tablet:

```bash
LC_ALL=C.UTF-8 LANG=C.UTF-8 CARCH=aarch64 makepkg -d -f --nocheck
# On Y900:
LC_ALL=C.UTF-8 sudo pacman -U --noconfirm y900-porting-services-<pkgver>-aarch64.pkg.tar.zst
```

First migration from earlier manually installed `/usr/local/bin/y900-charge`,
`/usr/local/libexec/y900-charge/*`, `/usr/local/libexec/y900-bypass-bar`,
`/etc/systemd/system/y900-*` or `90-y900-charge.rules`: tell pacman to adopt
those unowned files once with `--overwrite` (subsequent updates are normal):

```bash
sudo pacman -U --noconfirm \
  --overwrite '/usr/local/bin/y900-charge' \
  --overwrite '/usr/local/libexec/y900-charge/*' \
  --overwrite '/usr/local/libexec/y900-bypass-bar' \
  --overwrite '/etc/systemd/system/y900-*' \
  --overwrite '/etc/udev/rules.d/90-y900-charge.rules' \
  --overwrite '/usr/share/polkit-1/actions/org.y900.charging.policy' \
  y900-porting-services-<pkgver>-aarch64.pkg.tar.zst
```

Compatibility symlinks from the previous home-local paths can point to the
packaged scripts:

```text
~/.local/bin/y900-sound -> /usr/local/bin/y900-sound
~/.local/libexec/tb522fu-sidekeys -> /usr/local/libexec/tb522fu-sidekeys
~/.local/libexec/y900-lid-accept -> /usr/local/libexec/y900-lid-accept
```

The helper files `~/.local/libexec/tb522fu-media-key` and
`~/.local/libexec/tb522fu-power` are intentionally left in place; the units
still validate their presence.

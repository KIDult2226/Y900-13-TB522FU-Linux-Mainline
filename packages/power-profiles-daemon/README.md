# power-profiles-daemon (Y900 / TB522FU)

Local aarch64 recipe for `power-profiles-daemon 0.30-15` with the SCMI cpufreq
caps/governor support, TB522FU Adreno limits, balanced/power-saver thermal
control, profile schedutil/GPU/bwmon/cgroup/IPA tuning, optional sched_ext mode
file, and disabled-by-default interactive boost.

Source and patches are vendored in this directory; nothing is downloaded at
build time beyond normal toolchain dependencies. The reference board uses the
example shipped by `y900-porting`:

```sh
sudo pacman -S --needed power-profiles-daemon
sudo install -Dm644 \
  configs/y900/system/etc/power-profiles-daemon.conf.d/90-y900-power.conf.example \
  /etc/power-profiles-daemon.conf.d/90-y900-power.conf
sudo systemctl restart power-profiles-daemon
```

The example sets `PowerSaverMaxFrequency=40%`,
`PowerSaverSchedutilRateLimitUs=3000`, `BalancedSchedutilRateLimitUs=100` and
documents the new power-saver GPU/bwmon/cgroup/IPA keys
(`PowerSaverGPUMaxFrequency=525000000`, `ThermalMode=auto`,
`PowerSaverCpuSet=0-5`, `PowerSaverOfflineCpus=7`,
`InteractiveBoost=false`, `ScxLavd=false`); restart the daemon after changing
it. `*SustainablePowerUw` keys are in microwatts and are written to the kernel
`sustainable_power` sysfs attribute in milliwatts; pkgrel 14 keeps the DTS
85C per-core step_wise hard caps untouched (the kernel side now polls those
zones) and defaults IPA to 1.0W with balanced 60C and performance 80C
passive-trip targets. pkgrel 15 lowers the balanced default to 250 mW after
Y900 calibration (cpuss ~59C, hotspot ~74C with 8 busy cores) and puts the
16 per-core cpu-* zones on power_allocator with the DTS 80C switch-on / 85C
target trips and CoreCapSustainablePowerUw=300000 as their hard cap.
Adjust the path to the `y900-porting` checkout.

Status: `0.30-15` is installed on the frozen Y900 board (with `/etc/power-profiles-daemon.conf.d/90-y900-power.conf` matching `90-y900-power.conf.example`) and published in [`y900-device-support-20261230`](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230). It contains the pkgrel-14 core-zone fix and calibrated balanced `sustainable_power` default (250 mW).
Do not replace it with the stock `power-profiles-daemon` package unless you intentionally drop the Y900 cpufreq/thermal/boost patches; install it directly from the public release (never build on Y900).

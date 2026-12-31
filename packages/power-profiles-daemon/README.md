# power-profiles-daemon (Y900 / TB522FU)

Local aarch64 recipe for `power-profiles-daemon 0.30-18` with the SCMI cpufreq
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

pkgrel 16 raises the balanced IPA switch-on trip to 55 C (normal idle SoC
temperature is ~48-50 C, so the old 45 C switch-on kept the CPU throttled at
minimum frequencies even while idle) and raises the balanced sustainable power
budget from 250 mW to 2000 mW, while keeping the 60 C target, 16 core-zone
80/85 C hard caps and GPU/step_wise limits. The package now ships
/etc/power-profiles-daemon.conf.d/90-y900-power.conf as an owned file; the
package upgrade adopts the unowned board config via safe_pacman_install.py.

pkgrel 17 raises the performance profile IPA budget to 5000 mW with a 65 C switch-on trip (80 C target, 16-core 80/85 C hard caps unchanged), and reads the GPU maximum from available_frequencies so a previous thermal/profile cap cannot lock the performance GPU ceiling. pkgrel 18 uses schedutil (max 100%, 100 us rate limit) for the Y900 performance profile instead of pinning every core to the maximum frequency; keeps the 5 W IPA budget, 65 C switch-on / 80 C target and full CPU/GPU ceilings. Status: `0.30-18`; built and board-verified.
Do not replace it with the stock
`power-profiles-daemon` package unless you intentionally drop the Y900
cpufreq/thermal/boost patches; keep `IgnorePkg` in `/etc/pacman.d/tb522fu.conf`
as documented in `docs/REPRODUCE.md` when using an upstream repo that ships the
same package name (or prefer `[y900-local]` priority).

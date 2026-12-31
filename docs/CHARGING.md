# Y900 charging, wired bypass and Dux protection

This document records the adopted official Lenovo/Qualcomm charging route for
Y900 / TB522FU and the boundary between firmware, kernel and userspace.

## 1. Protocol source of truth: ADSP firmware

- USB PD / PPS / UFCS / QC2/QC3/QC3.5 negotiation and the Lenovo `lenovo_icm_pps`
  charge-pump policy live in the ADSP firmware (`pe_snk` / `dpm` / `lpm` /
  `lenovo_icm_pps` / `charger_detection`), not in the Linux kernel.
- The mainline kernel must not reimplement a PD/PPS state machine. It only
  transports the Lenovo/QTI PMIC-GLINK property namespace and exposes the
  stock charging attributes.
- Stock firmware remains authoritative for charger FV/ITERM, charge-control
  thresholds, JEITA and the full-charge/recharge policy.

## 2. Kernel default (mainline `y900/loom10`)

The complete stock Lenovo charging property surface is merged into the
mainline `y900/loom10` branch (`drivers/power/supply/qcom_battmgr.c`):

- `lenovo_usb_identity` (RO): raw `adapter7` / `real11` identities for
  diagnostics; raw adapter values are normalised in the
  battery/USB `usb_type` enum.
- `lenovo_settings` (RO): snapshot of `chg_ctrl_en/start/end`, maintenance/
  maintenance20, protection/_eu, recharge_setting, iterm and charger_fv.
- `lenovo_charging_enable` (root RW, property 9): stock `1 = charging
  enabled`, `0 = battery hold`; uses ownership/watchdog release logic.
- `lenovo_charge_control_en` (root RW, property 24): explicit stock
  `BATT_CHG_CTRL_EN` control; thresholds stay stock/manual.
- `lenovo_battery_maintenance` / `lenovo_battery_maintenance20` (root RW,
  boolean).
- `lenovo_battery_recharge` (root RW, 0..100, readback checked).
- `lenovo_protection_setting` / `lenovo_protection_setting_eu` (root RW, raw
  six-digit values, readback checked; board stock default 95100).
- `lenovo_input_suspend` (RO), `lenovo_probe` (RO), and `lenovo_charge_behaviour`
  (root RW, stock `[auto]` / `inhibit-charge` hold path).
- `charger_fv` / `iterm` remain read-only diagnostic values.

No custom charge-threshold helper or non-stock maintenance/recharge override
is installed by default. Userspace does not write thresholds or maintenance/
recharge values automatically.

## 3. Wired bypass and the Dux charge limit

The source candidate `y900-porting-services 1.0.0-26` pairs with the Y900-aware
Dux **Settings → Battery → Protection → Charge limit** control. The
[older public package](https://github.com/KIDult2226/Y900-13-TB522FU-Linux-Mainline/releases/tag/y900-device-support-20261230)
is `1.0.0-25` and provides manual bypass only. Install matching packages through
pacman; the tablet never builds them.

Select 50–100% and apply the change. The system service uses the **applied**
limit even when the shell is closed. Its default is 100%. The display scaling
and notification toggles do not affect charging. Check the policy with:

```sh
/usr/local/libexec/y900-charge-limit get
systemctl status y900-charge-limit.service
sudo /usr/local/libexec/y900-bypass-bar status
sudo y900-charge status
```

At or above the limit the service checks the current connection and requests
an owned `inhibit-charge` hold. At 80%, for example, charging can resume at
75%; at the default 100%, it can resume at 95%. Raising the applied limit
above the current charge releases the automatic hold. A manual hold takes
priority. Turning bypass off manually suppresses automatic re-entry for the
current connection until unplug or the recovery threshold. A short power
renegotiation can recreate the partner; the holder tolerates up to five
seconds of loss and checks the new attachment before reacquiring.

The charge limit is a **conditional bypass target**. A disconnected, unstable
or unverified supply leaves the firmware in control; the battery may charge
past the target. The service reads actual pack capacity and never programs
the Lenovo start/end thresholds, protection values, recharge or input limits.
The adapter continues supplying the board (`input_suspend=0`). There is no
forced discharge to reach a lower limit.

## 4. Eligibility and verification (TB522FU only)

* The board must be the sink on a live USB power interval with an attached
  Type-C partner. The controller verifies real input and battery telemetry
  before a write. Temperature must be in [0,43) °C and charge at least 20%.
  Both manual and automatic requests use the same supervised holder, firmware
  acknowledgement and token-gated release. High load can require giving the
  battery back to the firmware.
* The protocol label no longer decides eligibility. A stable 5 V input,
  including 5 V PD, a PC port or a source without a recognized adapter ID,
  can qualify. Instantaneous watts at idle and firmware current ceilings do
  not establish power headroom. Test the intended load. This applies to wired
  USB input only.
* `locked` means that local hardware acceptance is missing or stale.
  `blocked` describes a power or battery condition. A package integrity
  check alone cannot certify the controller on this board. The build ID of
  `qcom_battmgr`, controller scripts, charger rules and units are part of
  the identity; changes require another PM5 check. No package hook writes
  `/etc/y900-bypass-pm5`.

On a verified TB522FU with an eligible charger and no active hold, an
administrator can test the newly installed controller **before** enabling
the desktop and automatic policy. Check `pacman -Qkk y900-porting-services`,
`sudo y900-charge doctor`, and the current snapshot. Use a supervised,
timed `sudo y900-charge on 20` while observing `sudo y900-charge status`;
confirm stable online input, `ack inhibit-charge input_suspend=0` and near-zero
battery current under the intended workload. After expiry verify no owner
and `ack auto input_suspend=0`. Stop if there are errors, disconnects,
unexpected charge/discharge or a controller change. Record the tested
identity only after acceptance, as described in the
[package README](../packages/y900-porting-services/README.md). Confirm the
snapshot again. At the default threshold a full battery can now enter
automatic bypass immediately.

## 5. Full-charge PPS observations

The old Linux `i2c5` probe conflict was fixed separately. On a clean kernel
the desktop still showed intermittent USB loss and a transition from Full
to Discharging, followed by charging. A greeter-only CPU load did not
reproduce the same pattern. The earlier firmware log contains a PPS request
(`0x63037E14`: position 6, 8.94 V / 1 A), input limiting, voltage collapse
and a return to a fixed 9 V PDO. The adapter type `[PD_PPS]` alone does not
identify the active contract. Gaps in the log prevent assigning the first
disconnect conclusively to a specific request or load.

A controlled test of the stock protection setting at 100% produced
`inhibit-charge` and no drops in 180 observations; after restoration there
were three low-voltage observations in 120, one offline. The test did not
establish any arbitrary threshold encoding. The userspace feature uses
the existing reversible property-9 hold. The firmware issue and physical
acceptance across other wired sources remain separate validation items.

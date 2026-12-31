# y900-plymouth-theme

Connect-Arch Plymouth theme for the Y900 (TB522FU) 3840x2560 panel.

- 240 PNG frames at 1090x1360 native physical px; Plymouth DeviceScale=1 maps them 1:1 to the 3840x2560 panel, pure black OLED background.
- Bottom Lenovo red/white banner cropped from original Y900 firmware
  `imagefv` -> `main_logo1.bmp`, displayed at 576x192 physical px.
- Installs `/usr/share/plymouth/themes/connect-arch`,
  `plymouth-arch-outro.service` (enabled via vendor multi-user.target.wants),
  and `/usr/libexec/y900-plymouth-configure` which sets
  `/etc/plymouth/plymouthd.conf` to Theme=connect-arch, ShowDelay=0,
  DeviceScale=1.
- Depends on official ALARM `plymouth` package. No kernel/boot_b change needed.
- Board status: pending-board.

- 1.0.1 fix: Y900 kernel cmdline lacks `splash`/`rhgb`, so plymouthd skipped renderers and loaded the built-in text `details` splash. The package now ships `plymouth-start.service.d/10-y900-graphical-boot.conf` with `--graphical-boot` to force the configured graphical theme.

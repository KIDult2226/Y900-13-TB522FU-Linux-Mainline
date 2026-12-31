# y900-plymouth-theme

Y900 (TB522FU) Plymouth theme package. Uses the lightweight `two-step` module
like the host CachyOS boot animation:

- 60 `throbber-XX.png` frames 545x680 (Connect loop, 2s in two-step)
- `watermark.png` 576x192 original Lenovo red/white banner, horizontally
  centered and 50 px above the bottom edge on the 3840x2560 panel
  (`WatermarkVerticalAlignment=0.978885` -> y=2318)
- Pure black background; `/etc/plymouth/plymouthd.conf` Theme=connect-y900,
  ShowDelay=0, DeviceScale=1
- Drop-ins: plymouth-start skipped when initramfs daemon pid exists (fallback
  keeps --graphical-boot); plymouth-quit uses `--retain-splash`
- No arch-outro service (two-step loops; retain-splash holds final frame)
- Pairs with kernel branch `y900/plymouth-initramfs` (Plymouth embedded in
  initramfs + `splash quiet loglevel=3 systemd.show_status=0` cmdline)

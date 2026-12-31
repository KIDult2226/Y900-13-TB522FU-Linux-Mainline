#!/usr/bin/python3 -I
"""Regression: wired input admission is protocol-agnostic and power-claim-free."""
import pathlib
import runpy
import tempfile

SCRIPT = pathlib.Path(__file__).resolve().parents[1] / 'usr/local/libexec/y900-bypass-bar'
ns = runpy.run_path(str(SCRIPT))
g = ns['snapshot'].__globals__

with tempfile.TemporaryDirectory() as d:
    root = pathlib.Path(d)
    usb = root / 'usb'
    bat = root / 'bat'
    typec = root / 'typec'
    partner = root / 'partner'
    glink = root / 'glink'
    for path in (usb, bat, typec, partner, glink):
        path.mkdir()

    (typec / 'power_role').write_text('source [sink]\n')
    (usb / 'online').write_text('1\n')
    (usb / 'voltage_now').write_text('5000000\n')
    (usb / 'current_now').write_text('60000\n')  # only 0.3 W, no power floor
    (usb / 'input_current_limit').write_text('0\n')
    (usb / 'current_max').write_text('0\n')
    (bat / 'status').write_text('Full\n')
    (bat / 'current_now').write_text('0\n')
    (bat / 'capacity').write_text('80\n')
    (bat / 'temp').write_text('220\n')

    g.update(USB=usb, BAT=bat, TYPEC=typec, PARTNER=partner, GLINK=glink)
    ino = partner.stat().st_ino

    # No USB type, PD contract, UCSI or Lenovo identity files exist here.
    assert ns['supply'](ino) == ''

    for raw in (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 128, 129, 130, 999):
        (glink / 'lenovo_usb_identity').write_text(f'adapter7={raw} real11={raw}\n')
        (usb / 'usb_type').write_text('[SDP]\n')
        assert ns['supply'](ino) == '', f'protocol class {raw} changed admission'

    (usb / 'voltage_now').write_text('4499999\n')
    assert '4.5 V' in ns['supply'](ino)
    (usb / 'voltage_now').write_text('5000000\n')
    (bat / 'current_now').write_text('150001\n')
    assert '放电' in ns['supply'](ino)
    (bat / 'current_now').write_text('0\n')
    (typec / 'power_role').write_text('[source]\n')
    assert '受电端' in ns['supply'](ino)

print('PASS: bar admits 5 V wired input without protocol/current-limit/power claims')

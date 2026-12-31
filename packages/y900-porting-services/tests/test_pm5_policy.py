#!/usr/bin/python3 -I
"""A previously accepted marker cannot authorize changed controller code."""
import pathlib
import runpy
import tempfile
import unittest
from unittest.mock import patch

SCRIPT = pathlib.Path(__file__).resolve().parents[1] / 'usr/local/libexec/y900-bypass-bar'


class MarkerTest(unittest.TestCase):
    def test_version_binding(self):
        controller = runpy.run_path(str(SCRIPT))
        namespace = controller['installed'].__globals__
        with tempfile.TemporaryDirectory() as d:
            root = pathlib.Path(d)
            marker = root / 'etc/y900-bypass-pm5'

            def path(value):
                return root / str(value).lstrip('/')

            files = [
                'sys/module/qcom_battmgr/notes/.note.gnu.build-id',
                'etc/systemd/system/y900-charge-hold@.service',
                'etc/systemd/system/y900-charge-limit.service',
                'etc/udev/rules.d/90-y900-charge.rules',
                'usr/local/bin/y900-charge',
                'usr/local/libexec/y900-bypass-bar',
                'usr/local/libexec/y900-charge-limit',
                *['usr/local/libexec/y900-charge/' + name for name in (
                    'common.sh', 'hold-run', 'hold-release', 'release-owned.sh', 'y900-bypass')],
            ]
            for name in files:
                file = root / name
                file.parent.mkdir(parents=True, exist_ok=True)
                file.write_text(name)

            with patch.dict(namespace, Path=path, PM5=marker,
                            MODULE=path('/sys/module/qcom_battmgr'),
                            LIB=path('/usr/local/libexec/y900-charge'),
                            trusted=lambda p: p.is_file() and not p.is_symlink()):
                self.assertFalse(controller['installed']())
                identity = controller['identity']()
                marker.write_text('lenovo-tb522fu:connected:' + identity + '\n')
                self.assertTrue(controller['installed']())
                for name in files:
                    with self.subTest(name=name):
                        file = root / name
                        file.write_text(name + ' changed')
                        self.assertFalse(controller['installed']())
                        file.write_text(name)
                self.assertTrue(controller['installed']())
                marker.rename(marker.with_suffix('.real'))
                marker.symlink_to(marker.with_suffix('.real'))
                self.assertFalse(controller['installed']())


if __name__ == '__main__':
    unittest.main()

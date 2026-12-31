#!/usr/bin/python3 -I
"""Host tests for the Y900 Dux charge-limit helper and policy daemon."""
import contextlib
import importlib.machinery
import importlib.util
import io
import os
from pathlib import Path
import stat
import subprocess
import tempfile
import unittest
from unittest.mock import patch
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / 'usr/local/libexec/y900-charge-limit'
ATT = '100-' + 'a' * 32
HOLD_ID = 'c' * 32
UNIT = f'y900-charge-hold@connected-{ATT}-123456.service'


def load_module():
    name = 'y900_charge_limit_under_test'
    loader = importlib.machinery.SourceFileLoader(name, str(SCRIPT))
    spec = importlib.util.spec_from_loader(name, loader)
    module = importlib.util.module_from_spec(spec)
    loader.exec_module(module)
    return module


class Base(unittest.TestCase):
    def setUp(self):
        self.mod = load_module()
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        root = Path(self.tmp.name)
        self.root = root
        self.board = root / 'etc/tb522fu/board'
        self.arch = root / 'etc/y900-arch-root'
        self.board.parent.mkdir(parents=True)
        self.board.write_text('lenovo-tb522fu\n')
        self.arch.write_text('board=lenovo-tb522fu\n')
        self.limit_dir = root / 'var/lib/y900-charge-limit'
        self.limit_file = self.limit_dir / 'limit'
        self.state = root / 'run/y900-charge'
        self.state.mkdir(parents=True)
        self.active = self.state / 'active'
        self.owner = self.state / 'auto-owned'
        self.suppressed = self.state / 'auto-suppressed'
        self.observed = self.state / 'observed-limit'
        self.release_raise = self.state / 'release-on-raise'
        self.capacity = root / 'capacity'
        self.capacity.write_text('100\n')
        self.pm5 = root / 'etc/y900-bypass-pm5'
        m = self.mod
        m.BOARD = self.board
        m.ARCH_BOARD = self.arch
        m.LIMIT_DIR = self.limit_dir
        m.LIMIT_FILE = self.limit_file
        m.BATTERY_CAPACITY = self.capacity
        m.STATE_DIR = self.state
        m.ACTIVE = self.active
        m.AUTO_OWNER = self.owner
        m.AUTO_SUPPRESSED = self.suppressed
        m.OBSERVED_LIMIT = self.observed
        m.RELEASE_RAISE = self.release_raise
        m.PM5 = self.pm5
        self.real_trusted_regular = m.trusted_regular
        self.real_trusted_directory = m.trusted_directory

        def trusted_regular(path):
            try:
                info = path.lstat()
            except OSError:
                return False
            return stat.S_ISREG(info.st_mode) and not info.st_mode & 0o022

        def trusted_directory(path):
            try:
                info = path.lstat()
            except OSError:
                return False
            return stat.S_ISDIR(info.st_mode) and not info.st_mode & 0o022

        m.trusted_regular = trusted_regular
        m.trusted_directory = trusted_directory

    def write_active(self, hold_id=HOLD_ID, unit=UNIT, phase='held'):
        self.mod.atomic_runtime_file(
            self.active,
            f'id={hold_id}\nunit={unit}\nphase={phase}\n'
            'duration=0\nstarted=1\ndeadline=0\n')

    def write_owner(self, hold_id=HOLD_ID, unit=UNIT, attachment=ATT, limit=100):
        self.mod.atomic_runtime_file(
            self.owner,
            f'version=1\nid={hold_id}\nunit={unit}\n'
            f'attachment={attachment}\nlimit={limit}\n')

    def write_limit(self, value):
        self.mod.atomic_save_limit(value)

    def run_main(self, args):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            rc = self.mod.main(args)
        return rc, out.getvalue(), err.getvalue()

    def setup_supervisor(self, bar_state=None):
        self.bar_state = bar_state or {
            'state': 'ready', 'action': 'on', 'reason': 'ready',
            'attachment': ATT}
        self.bar_sequence = None
        self.pm5_state = True
        self.unit_state = True
        self.control_side_effect = None
        self.control_calls = []
        self.mod.pm5_ready = lambda: self.pm5_state
        self.mod.unit_active = lambda unit: self.unit_state
        self.mod.bar_snapshot = self.fake_bar
        self.mod.run_control = self.fake_control
        return self.mod.Supervisor()

    def fake_bar(self):
        if self.bar_sequence is not None:
            state = next(self.bar_sequence)
        elif callable(self.bar_state):
            state = self.bar_state()
        else:
            state = self.bar_state
        attachment = state.get('attachment')
        if (state.get('state') == 'ready' and state.get('action') == 'on' and
                isinstance(attachment, str) and self.mod.ATTACHMENT.fullmatch(attachment)):
            return state, attachment
        return state, None

    def fake_control(self, *args, attachment=None, cutoff=None, timeout=8):
        self.control_calls.append((args, attachment, cutoff, timeout))
        if self.control_side_effect is not None:
            result = self.control_side_effect(
                *args, attachment=attachment, cutoff=cutoff, timeout=timeout)
            if isinstance(result, BaseException):
                raise result
            return result
        if args[0] == 'auto-on':
            limit = args[1]
            att = args[2]
            unit = f'y900-charge-hold@connected-{att}-{cutoff}.service'
            self.write_owner(HOLD_ID, unit, att, limit)
            self.write_active(HOLD_ID, unit)
            return subprocess.CompletedProcess([], 0, '', '')
        if args[0] == 'auto-off':
            hold_id, unit = args[1], args[2]
            try:
                owner = self.mod.automatic_owner()
            except Exception:
                owner = None
            if owner and owner['id'] == hold_id and owner['unit'] == unit:
                self.owner.unlink(missing_ok=True)
                try:
                    active = self.mod.active_owner()
                except Exception:
                    active = None
                if active and active['id'] == hold_id and active['unit'] == unit:
                    self.active.unlink(missing_ok=True)
            return subprocess.CompletedProcess([], 0, '', '')
        raise AssertionError(f'unexpected control call {args}')


class BoardAndLimitTest(Base):
    def test_board_accepts_both_y900_markers(self):
        self.assertTrue(self.mod.y900_board())
        self.board.unlink()
        self.assertTrue(self.mod.y900_board())
        self.arch.write_text('board=other\n')
        self.assertFalse(self.mod.y900_board())
        self.board.write_text('other\n')
        self.arch.write_text('board=lenovo-tb522fu\n')
        self.assertFalse(self.mod.y900_board())  # primary marker wins
        self.board.write_text(' lenovo-tb522fu \n')
        self.assertTrue(self.mod.y900_board())
        self.board.unlink()
        self.board.symlink_to(self.arch)
        self.assertFalse(self.mod.y900_board())

    def test_trusted_checks_reject_user_owned_temp(self):
        self.assertFalse(self.real_trusted_regular(self.board))
        self.assertFalse(self.real_trusted_directory(self.state))
        hostname = Path('/etc/hostname')
        if hostname.exists():
            info = hostname.lstat()
            if info.st_uid == 0 and stat.S_ISREG(info.st_mode):
                self.assertTrue(self.real_trusted_regular(hostname))
        self.assertTrue(self.real_trusted_directory(Path('/')))

    def test_limit_protocol_and_default(self):
        self.assertEqual(self.mod.read_limit(), 100)
        rc, out, err = self.run_main(['get'])
        self.assertEqual((rc, out), (0, '100\n'))
        for bad in ('49', '101', '80\n\n', ' 80', '80 ', 'abc', '', '+80'):
            with self.subTest(bad=bad):
                with self.assertRaises(ValueError):
                    self.mod.parse_limit(bad)
        for good in range(50, 101):
            self.assertEqual(self.mod.parse_limit(f'{good}\n'), good)

    def test_get_ignores_pm5_and_service_state(self):
        self.write_limit(80)
        self.pm5.unlink(missing_ok=True)
        with patch.object(self.mod, 'pm5_ready', side_effect=AssertionError('called')), \
                patch.object(self.mod, 'service_active', side_effect=AssertionError('called')):
            rc, out, err = self.run_main(['get'])
        self.assertEqual((rc, out), (0, '80\n'))

    def test_get_rejects_non_y900_and_malformed_store(self):
        self.board.unlink()
        self.arch.unlink()
        rc, out, err = self.run_main(['get'])
        self.assertNotEqual(rc, 0)
        self.assertEqual(out, '')
        self.board.write_text('lenovo-tb522fu\n')
        self.limit_file.parent.mkdir(parents=True, exist_ok=True)
        self.limit_file.write_text('49\n')
        rc, out, err = self.run_main(['get'])
        self.assertNotEqual(rc, 0)
        self.limit_file.unlink()
        self.limit_file.symlink_to(self.arch)
        with self.assertRaises(ValueError):
            self.mod.read_limit()

    def test_atomic_save_and_readback(self):
        self.mod.atomic_save_limit(80)
        self.assertEqual(self.limit_file.read_text(), '80\n')
        self.assertEqual(stat.S_IMODE(self.limit_file.stat().st_mode), 0o644)
        self.assertEqual([p.name for p in self.limit_dir.iterdir()], ['limit'])
        self.assertEqual(self.mod.read_limit(), 80)
        self.mod.atomic_save_limit(100)
        self.assertEqual(self.limit_file.read_text(), '100\n')
        for bad in (49, 101, '80', True, 80.0, None):
            with self.subTest(bad=bad):
                with self.assertRaises(ValueError):
                    self.mod.atomic_save_limit(bad)
        with patch.object(self.mod, 'trusted_directory', return_value=False):
            with self.assertRaises(OSError):
                self.mod.atomic_save_limit(70)
        self.assertEqual(self.mod.read_limit(), 100)

    def test_set_protocol_codes(self):
        root = patch.object(self.mod.os, 'geteuid', return_value=0)
        root.start()
        self.addCleanup(root.stop)
        with patch.object(self.mod, 'desktop_caller', return_value=True), \
                patch.object(self.mod, 'configuration_ready', return_value=True):
            rc, out, err = self.run_main(['set', '80'])
        self.assertEqual(rc, 0)
        self.assertIn('ready', out)
        self.assertEqual(self.mod.read_limit(), 80)
        with patch.object(self.mod, 'desktop_caller', return_value=True), \
                patch.object(self.mod, 'configuration_ready', return_value=False):
            rc, out, err = self.run_main(['set', '75'])
        self.assertEqual(rc, 3)
        self.assertIn('not ready', out)
        self.assertEqual(self.mod.read_limit(), 75)
        for bad in ('49', '101', '050', '80.0', '-80', ''):
            with self.subTest(bad=bad):
                rc, out, err = self.run_main(['set', bad])
                self.assertEqual(rc, 64)
                self.assertEqual(self.mod.read_limit(), 75)
        with patch.object(self.mod, 'desktop_caller', return_value=False):
            rc, out, err = self.run_main(['set', '90'])
        self.assertEqual(rc, 65)
        self.assertEqual(self.mod.read_limit(), 75)
        self.board.unlink()
        self.arch.unlink()
        with patch.object(self.mod, 'desktop_caller', return_value=True):
            rc, out, err = self.run_main(['set', '90'])
        self.assertEqual(rc, 1)
        self.assertEqual(self.mod.read_limit(), 75)

    def test_set_requires_root_and_desktop_caller(self):
        with patch.object(self.mod.os, 'geteuid', return_value=1000):
            rc, out, err = self.run_main(['set', '80'])
            self.assertEqual(rc, 77)
            self.assertEqual(self.run_main(['daemon'])[0], 77)
            self.assertEqual(self.run_main(['cleanup'])[0], 77)
        self.assertFalse(self.limit_file.exists())
        # command_set enforces board and active desktop even when called directly.
        with patch.object(self.mod.os, 'geteuid', return_value=0), \
                patch.object(self.mod, 'desktop_caller', return_value=False):
            rc, out, err = self.run_main(['set', '80'])
        self.assertEqual(rc, 65)

    def test_desktop_caller_validation(self):
        valid = {'User=1000', 'Seat=seat0', 'Active=yes', 'Remote=no',
                 'LockedHint=no', 'Type=wayland'}

        def make_run(props):
            def fake(cmd, **kwargs):
                if cmd[1] == 'show-seat':
                    return subprocess.CompletedProcess(cmd, 0, '1\n', '')
                return subprocess.CompletedProcess(cmd, 0, '\n'.join(props) + '\n', '')
            return fake

        with patch.dict(os.environ, {'PKEXEC_UID': '1000'}):
            with patch.object(self.mod.subprocess, 'run', side_effect=make_run(valid)):
                self.assertTrue(self.mod.desktop_caller())
            for drop in valid:
                with self.subTest(drop=drop):
                    with patch.object(self.mod.subprocess, 'run',
                                      side_effect=make_run(valid - {drop})):
                        self.assertFalse(self.mod.desktop_caller())
            with patch.object(self.mod.subprocess, 'run', side_effect=make_run(valid | {'User=1001'})):
                self.assertFalse(self.mod.desktop_caller())
            with patch.object(self.mod.subprocess, 'run',
                              side_effect=subprocess.TimeoutExpired('loginctl', 2)):
                self.assertFalse(self.mod.desktop_caller())
        with patch.dict(os.environ, {}, clear=True):
            self.assertFalse(self.mod.desktop_caller())
        with patch.dict(os.environ, {'PKEXEC_UID': '0'}):
            self.assertFalse(self.mod.desktop_caller())

    def test_pm5_ready_marker_and_identity(self):
        identity = 'd' * 64
        self.pm5.write_text('lenovo-tb522fu:connected:' + identity + '\n')
        ok = subprocess.CompletedProcess([], 0, identity + '\n', '')
        with patch.object(self.mod.subprocess, 'run', return_value=ok):
            self.assertTrue(self.mod.pm5_ready())
            self.pm5.write_text('lenovo-tb522fu:connected:' + 'e' * 64 + '\n')
            self.assertFalse(self.mod.pm5_ready())
            self.pm5.write_text('lenovo-tb522fu:connected:' + identity + '\n')
            with patch.object(self.mod.subprocess, 'run',
                              side_effect=subprocess.TimeoutExpired('bar', 7)):
                self.assertFalse(self.mod.pm5_ready())
            with patch.object(self.mod.subprocess, 'run',
                              return_value=subprocess.CompletedProcess([], 0, 'nothex\n', '')):
                self.assertFalse(self.mod.pm5_ready())
        target = self.pm5.with_suffix('.real')
        self.pm5.rename(target)
        self.pm5.symlink_to(target)
        with patch.object(self.mod.subprocess, 'run', return_value=ok):
            self.assertFalse(self.mod.pm5_ready())

    def test_configuration_ready_and_service_active(self):
        with patch.object(self.mod, 'service_active', return_value=True), \
                patch.object(self.mod, 'pm5_ready', return_value=True):
            self.assertTrue(self.mod.configuration_ready())
        with patch.object(self.mod, 'service_active', return_value=False), \
                patch.object(self.mod, 'pm5_ready', return_value=True):
            self.assertFalse(self.mod.configuration_ready())
        with patch.object(self.mod, 'service_active', return_value=True), \
                patch.object(self.mod, 'pm5_ready', return_value=False):
            self.assertFalse(self.mod.configuration_ready())
        with patch.object(self.mod.subprocess, 'run',
                          return_value=subprocess.CompletedProcess([], 0, '', '')) as run:
            self.assertTrue(self.mod.service_active())
            self.assertIn('is-active', run.call_args[0][0])
        with patch.object(self.mod.subprocess, 'run',
                          return_value=subprocess.CompletedProcess([], 3, '', '')):
            self.assertFalse(self.mod.service_active())

    def test_cleanup_command(self):
        with patch.object(self.mod.os, 'geteuid', return_value=0), \
                patch.object(self.mod.subprocess, 'run',
                             return_value=subprocess.CompletedProcess([], 7, '', '')) as run:
            rc, out, err = self.run_main(['cleanup'])
        self.assertEqual(rc, 7)
        self.assertEqual(run.call_args[0][0], [self.mod.CTL, 'auto-cleanup'])
        self.assertEqual(run.call_args[1]['timeout'], 50)
        with patch.object(self.mod.os, 'geteuid', return_value=0), \
                patch.object(self.mod.subprocess, 'run',
                             side_effect=subprocess.TimeoutExpired('cleanup', 50)):
            rc, out, err = self.run_main(['cleanup'])
        self.assertEqual(rc, 1)

    def test_ownership_parsers_are_strict(self):
        self.write_owner()
        self.assertEqual(self.mod.automatic_owner()['limit'], '100')
        self.owner.write_text('version=1\nid=' + HOLD_ID + '\nunit=' + UNIT +
                              '\nattachment=' + ATT + '\nlimit=100\nextra=1\n')
        with self.assertRaises(ValueError):
            self.mod.automatic_owner()
        self.owner.write_text('version=1\nid=' + HOLD_ID + '\nunit=' + UNIT +
                              '\nattachment=' + ATT + '\nlimit=101\n')
        with self.assertRaises(ValueError):
            self.mod.automatic_owner()
        self.write_active()
        self.assertEqual(self.mod.active_owner()['id'], HOLD_ID)
        self.active.write_text(self.active.read_text() + 'unknown=x\n')
        with self.assertRaises(ValueError):
            self.mod.active_owner()


class PolicyTest(Base):
    def test_auto_acquire_at_limit_default_and_boundaries(self):
        sup = self.setup_supervisor()
        sup.tick()
        self.assertEqual(len(self.control_calls), 1)
        args, attachment, cutoff, timeout = self.control_calls[0]
        self.assertEqual(args, ('auto-on', '100', ATT))
        self.assertEqual(attachment, ATT)
        self.assertEqual(timeout, 45)
        now = self.mod.boottime_ticks()
        self.assertTrue(now < cutoff <= now + 250)
        self.assertEqual(self.mod.automatic_owner()['limit'], '100')
        self.assertEqual(self.observed.read_text(), '100\n')
        # capacity below limit does not acquire
        for limit, capacity in ((100, 99), (80, 79), (50, 49)):
            with self.subTest(limit=limit, capacity=capacity):
                self.setUp()
                self.write_limit(limit)
                self.capacity.write_text(f'{capacity}\n')
                sup = self.setup_supervisor()
                sup.tick()
                self.assertEqual(self.control_calls, [])
        for limit, capacity in ((80, 80), (50, 50), (100, 100)):
            with self.subTest(limit=limit, capacity=capacity):
                self.setUp()
                self.write_limit(limit)
                self.capacity.write_text(f'{capacity}\n')
                sup = self.setup_supervisor()
                sup.tick()
                self.assertEqual(self.control_calls[0][0], ('auto-on', str(limit), ATT))

    def test_manual_hold_priority_and_stale_owner(self):
        sup = self.setup_supervisor()
        manual_id = 'e' * 32
        manual_unit = f'y900-charge-hold@connected-{ATT}-999.service'
        self.write_active(manual_id, manual_unit)
        sup.tick()
        self.assertEqual(self.control_calls, [])
        self.assertTrue(self.active.exists())
        # A stale automatic marker with a different active hold retires only
        # its own marker and does not suppress or release the manual hold.
        self.write_owner()
        sup.tick()
        self.assertFalse(self.owner.exists())
        self.assertFalse(self.suppressed.exists())
        self.assertTrue(self.active.exists())
        self.assertEqual(self.control_calls, [])

    def test_stale_owner_without_active_suppresses_until_reset(self):
        sup = self.setup_supervisor()
        self.write_owner()
        sup.tick()
        self.assertFalse(self.owner.exists())
        self.assertTrue(self.suppressed.exists())
        self.assertIn('version=1', self.suppressed.read_text())
        self.assertEqual(self.control_calls, [])
        # Suppressed at full charge: no acquisition.
        sup.tick()
        self.assertEqual(self.control_calls, [])
        # Hysteresis floor clears suppression.
        self.capacity.write_text('95\n')
        sup.tick()
        self.assertFalse(self.suppressed.exists())
        self.assertEqual(self.control_calls, [])

    def test_hysteresis_release_and_raise_release(self):
        for limit, cap, should_release in (
                (100, 96, False), (100, 95, True),
                (80, 76, False), (80, 75, True),
                (50, 46, False), (50, 45, True)):
            with self.subTest(limit=limit, cap=cap):
                self.setUp()
                self.write_limit(limit)
                self.capacity.write_text(f'{cap}\n')
                self.write_owner(limit=limit)
                self.write_active()
                sup = self.setup_supervisor()
                sup.tick()
                released = any(c[0][0] == 'auto-off' for c in self.control_calls)
                self.assertEqual(released, should_release)
                if released:
                    self.assertEqual(self.control_calls[-1][0], ('auto-off', HOLD_ID, UNIT))
                    self.assertEqual(self.control_calls[-1][3], 45)
        # Raising the limit above current capacity releases immediately.
        self.setUp()
        self.write_limit(90)
        self.capacity.write_text('85\n')
        self.mod.atomic_runtime_file(self.observed, '80\n')
        self.write_owner(limit=80)
        self.write_active()
        sup = self.setup_supervisor()
        sup.tick()
        self.assertEqual(self.control_calls[0][0], ('auto-off', HOLD_ID, UNIT))
        # Raising to a limit still at/below capacity keeps the hold.
        self.setUp()
        self.write_limit(90)
        self.capacity.write_text('95\n')
        self.mod.atomic_runtime_file(self.observed, '80\n')
        self.write_owner(limit=80)
        self.write_active()
        sup = self.setup_supervisor()
        sup.tick()
        self.assertEqual(self.control_calls, [])
        self.assertTrue(self.owner.exists())

    def test_lower_then_raise_below_original_owner_limit_releases(self):
        # Regression: owner['limit'] alone misses 100 -> 80 -> 90 while SOC=85.
        self.write_limit(80)
        self.capacity.write_text('85\n')
        self.mod.atomic_runtime_file(self.observed, '100\n')
        self.write_owner(limit=100)
        self.write_active()
        sup = self.setup_supervisor()
        sup.tick()
        self.assertEqual(self.control_calls, [])
        self.assertTrue(self.owner.exists())
        self.assertEqual(self.observed.read_text(), '80\n')
        self.write_limit(90)
        sup.tick()
        self.assertEqual(self.control_calls[0][0], ('auto-off', HOLD_ID, UNIT))
        self.assertEqual(self.observed.read_text(), '90\n')

    def test_rapid_set_lower_then_raise_requests_release(self):
        # Even if two set commands happen before a daemon tick, the persisted
        # raise request releases the old automatic hold.
        self.write_limit(100)
        self.capacity.write_text('88\n')
        self.mod.atomic_runtime_file(self.observed, '100\n')
        self.write_owner(limit=100)
        self.write_active()
        with patch.object(self.mod, 'desktop_caller', return_value=True), \
                patch.object(self.mod, 'configuration_ready', return_value=True):
            self.assertEqual(self.mod.command_set(80), 0)
            self.assertFalse(self.release_raise.exists())
            self.assertEqual(self.mod.command_set(90), 0)
        self.assertTrue(self.release_raise.exists())
        sup = self.setup_supervisor()
        sup.tick()
        self.assertEqual(self.control_calls[0][0], ('auto-off', HOLD_ID, UNIT))
        self.assertFalse(self.owner.exists())
        self.assertFalse(self.release_raise.exists())

    def test_raise_request_without_owner_is_cleared(self):
        sup = self.setup_supervisor()
        self.capacity.write_text('80\n')
        self.write_limit(90)
        self.mod.atomic_runtime_file(self.release_raise, 'version=1\nlimit=90\n')
        sup.tick()
        self.assertFalse(self.release_raise.exists())
        self.assertEqual(self.control_calls, [])

    def test_lowering_limit_keeps_hold_above_new_floor(self):
        self.write_limit(80)
        self.capacity.write_text('85\n')
        self.mod.atomic_runtime_file(self.observed, '100\n')
        self.write_owner(limit=100)
        self.write_active()
        sup = self.setup_supervisor()
        sup.tick()
        self.assertEqual(self.control_calls, [])
        self.assertTrue(self.owner.exists())
        self.assertEqual(self.observed.read_text(), '80\n')

    def test_pm5_unit_and_suppression_owner_release(self):
        # Invalid PM5 marker releases the automatic hold.
        self.write_owner()
        self.write_active()
        sup = self.setup_supervisor()
        self.pm5_state = False
        sup.tick()
        self.assertEqual(self.control_calls[0][0], ('auto-off', HOLD_ID, UNIT))
        self.assertFalse(self.owner.exists())
        # Inactive holder unit releases the automatic hold.
        self.setUp()
        self.write_owner()
        self.write_active()
        sup = self.setup_supervisor()
        self.unit_state = False
        sup.tick()
        self.assertEqual(self.control_calls[0][0], ('auto-off', HOLD_ID, UNIT))
        # A manual-off suppression with a surviving owned hold releases it.
        self.setUp()
        self.write_owner()
        self.write_active()
        self.mod.atomic_runtime_file(self.suppressed, 'version=1\nreason=manual-off\n')
        sup = self.setup_supervisor()
        sup.tick()
        self.assertEqual(self.control_calls[0][0], ('auto-off', HOLD_ID, UNIT))
        self.assertTrue(self.suppressed.exists())
        # Valid marker/unit with no release condition keeps the hold.
        self.setUp()
        self.write_owner()
        self.write_active()
        sup = self.setup_supervisor()
        sup.tick()
        self.assertEqual(self.control_calls, [])
        self.assertTrue(self.owner.exists())

    def test_pm5_invalid_after_acquisition_releases(self):
        sup = self.setup_supervisor()
        self.pm5_state = False
        sup.tick()
        self.assertEqual([c[0][0] for c in self.control_calls], ['auto-on', 'auto-off'])
        self.assertFalse(self.owner.exists())

    def test_manual_off_suppression_reset_conditions(self):
        # Hysteresis clears suppression.
        self.write_limit(100)
        self.mod.atomic_runtime_file(self.suppressed, 'version=1\nreason=manual-off\n')
        sup = self.setup_supervisor()
        sup.tick()
        self.assertTrue(self.suppressed.exists())
        self.assertEqual(self.control_calls, [])
        self.capacity.write_text('95\n')
        sup.tick()
        self.assertFalse(self.suppressed.exists())
        self.assertEqual(self.control_calls, [])
        # Two consecutive confirmed unplug samples clear suppression.
        self.setUp()
        self.mod.atomic_runtime_file(self.suppressed, 'version=1\nreason=manual-off\n')
        sup = self.setup_supervisor({'state': 'unplugged', 'reason': 'x'})
        sup.tick()
        self.assertTrue(self.suppressed.exists())
        sup.tick()
        self.assertFalse(self.suppressed.exists())
        self.assertEqual(self.control_calls, [])
        # A transient non-unplug state resets the unplug confirmation count.
        self.setUp()
        self.mod.atomic_runtime_file(self.suppressed, 'version=1\nreason=manual-off\n')
        sup = self.setup_supervisor()
        sup.bar_sequence = iter([
            {'state': 'unplugged', 'reason': 'x'},
            {'state': 'locked', 'reason': 'x'},
            {'state': 'unplugged', 'reason': 'x'},
        ])
        sup.tick()
        sup.tick()
        sup.tick()
        self.assertTrue(self.suppressed.exists())

    def test_failure_backoff_avoids_retry_storm(self):
        # Release failure backs off and does not crash on timeout.
        self.write_owner()
        self.write_active()
        sup = self.setup_supervisor()
        self.capacity.write_text('90\n')
        self.control_side_effect = lambda *a, **k: subprocess.CompletedProcess([], 1, '', '')
        sup.tick()
        self.assertEqual(len(self.control_calls), 1)
        sup.tick()
        self.assertEqual(len(self.control_calls), 1)
        self.assertTrue(self.owner.exists())
        sup.retry_after = 0
        sup.tick()
        self.assertEqual(len(self.control_calls), 2)
        # Timeout from auto-off is caught and backed off.
        self.control_calls.clear()
        sup.retry_after = 0
        self.control_side_effect = lambda *a, **k: subprocess.TimeoutExpired('auto-off', 45)
        sup.tick()
        self.assertEqual(len(self.control_calls), 1)
        self.assertTrue(self.owner.exists())
        # Successful release after failure clears backoff.
        sup.retry_after = 0
        self.control_side_effect = None
        sup.tick()
        self.assertFalse(self.owner.exists())
        self.assertEqual(sup.retry_after, 0)
        self.assertEqual(sup.failures, 0)

    def test_acquire_failure_and_timeout_backoff(self):
        sup = self.setup_supervisor()
        self.control_side_effect = lambda *a, **k: subprocess.CompletedProcess([], 1, '', '')
        sup.tick()
        self.assertEqual(len(self.control_calls), 1)
        sup.tick()
        self.assertEqual(len(self.control_calls), 1)
        self.assertFalse(self.owner.exists())
        sup.retry_after = 0
        self.control_side_effect = lambda *a, **k: subprocess.TimeoutExpired('auto-on', 45)
        sup.tick()
        self.assertEqual(len(self.control_calls), 2)
        self.assertFalse(self.owner.exists())
        sup.retry_after = 0
        self.control_side_effect = None
        sup.tick()
        self.assertTrue(self.owner.exists())
        self.assertEqual(len(self.control_calls), 3)

    def test_release_not_retired_and_confirmation_mismatch_backoff(self):
        self.write_owner()
        self.write_active()
        self.capacity.write_text('90\n')
        sup = self.setup_supervisor()
        # auto-off returns 0 but ownership marker remains: not treated as success.
        self.control_side_effect = lambda *a, **k: subprocess.CompletedProcess([], 0, '', '')
        sup.tick()
        self.assertEqual(len(self.control_calls), 1)
        self.assertTrue(self.owner.exists())
        self.assertGreater(sup.retry_after, 0)
        sup.tick()
        self.assertEqual(len(self.control_calls), 1)
        # auto-on claims success without publishing ownership.
        self.setUp()
        sup = self.setup_supervisor()
        self.control_side_effect = lambda *a, **k: subprocess.CompletedProcess([], 0, '', '')
        sup.tick()
        self.assertGreater(sup.retry_after, 0)
        sup.tick()
        self.assertEqual(len(self.control_calls), 1)

    def test_bar_wait_and_bar_failure_backoff(self):
        sup = self.setup_supervisor({'state': 'locked', 'reason': '版本不匹配'})
        sup.tick()
        self.assertEqual(self.control_calls, [])
        self.assertEqual(sup.failures, 0)
        self.assertEqual(sup.retry_after, 0)
        # A bar command/JSON failure backs off instead of spinning.
        sup = self.setup_supervisor()
        self.mod.bar_snapshot = lambda: (_ for _ in ()).throw(ValueError('bad json'))
        sup.tick()
        self.assertEqual(len(self.control_calls), 0)
        self.assertGreater(sup.retry_after, 0)
        self.mod.bar_snapshot = self.fake_bar
        sup.tick()
        self.assertEqual(len(self.control_calls), 0)
        sup.retry_after = 0
        sup.tick()
        self.assertEqual(len(self.control_calls), 1)

    def test_untrusted_observation_and_ownership_refuse_action(self):
        self.write_owner()
        self.write_active()
        self.capacity.write_text('90\n')
        self.mod.atomic_runtime_file(self.observed, 'junk\n')
        sup = self.setup_supervisor()
        sup.tick()
        self.assertEqual(self.control_calls, [])
        self.assertTrue(self.owner.exists())
        self.setUp()
        self.owner.write_text('broken\n')
        self.capacity.write_text('90\n')
        sup = self.setup_supervisor()
        sup.tick()
        self.assertEqual(self.control_calls, [])
        self.active.write_text('broken\n')
        self.owner.unlink()
        sup.tick()
        self.assertEqual(self.control_calls, [])

    def test_non_y900_idles(self):
        self.board.unlink()
        self.arch.unlink()
        sup = self.setup_supervisor()
        sup.tick()
        self.assertEqual(self.control_calls, [])
        self.assertFalse(self.observed.exists())


class StaticPolicyTest(unittest.TestCase):
    def test_unit_and_policy(self):
        unit = (ROOT / 'etc/systemd/system/y900-charge-limit.service').read_text()
        self.assertIn('ExecStart=/usr/local/libexec/y900-charge-limit daemon', unit)
        self.assertIn('ExecStopPost=/usr/local/libexec/y900-charge-limit cleanup', unit)
        self.assertIn('RuntimeDirectoryPreserve=yes', unit)
        self.assertIn('ConditionPathExists=|/etc/tb522fu/board', unit)
        self.assertIn('ConditionPathExists=|/etc/y900-arch-root', unit)
        self.assertIn('WantedBy=multi-user.target', unit)
        policy = ET.parse(ROOT / 'usr/share/polkit-1/actions/org.y900.charging.policy')
        action = next(a for a in policy.iter('action')
                      if a.get('id') == 'org.y900.charging.limit')
        defaults = {child.tag: child.text for child in action.find('defaults')}
        self.assertEqual(defaults, {'allow_any': 'no', 'allow_inactive': 'no',
                                    'allow_active': 'yes'})
        annotations = {a.get('key'): a.text for a in action.iter('annotate')}
        self.assertEqual(annotations['org.freedesktop.policykit.exec.path'],
                         '/usr/local/libexec/y900-charge-limit')
        self.assertEqual(annotations['org.freedesktop.policykit.exec.argv1'], 'set')

    def test_installer_migration_contract(self):
        install = (ROOT / 'y900-porting-services.install').read_text()
        self.assertIn('systemctl enable --now y900-charge-limit.service', install)
        self.assertIn('auto-cleanup', install)
        self.assertIn("grep -qx 'version=1'", install)
        self.assertNotIn('rm -f /run/y900-charge/auto-owned /run/y900-charge/auto-suppressed',
                         install)
        self.assertEqual(install.count('Y900_CHARGE_AUTO_RELEASE=1'), 1)
        self.assertIn('automatic hold cleanup deferred', install)
        self.assertIn('automatic hold cleanup failed before package removal', install)
        post = install[install.index('post_install() {'):install.index('post_upgrade() {')]
        self.assertNotIn('auto-owned', post)
        self.assertNotIn('auto-suppressed', post)
        self.assertIn('auto-latched', post)


if __name__ == '__main__':
    unittest.main()

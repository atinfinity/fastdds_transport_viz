# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""``fastdds_transport_viz_cli.testing`` against a fake ``transport_viz`` (no ROS graph)."""
import json
import os
import stat
import sys
import tempfile
import unittest
from unittest import mock

from fastdds_transport_viz_cli import testing
from fastdds_transport_viz_cli.api import BINARY_ENV

SCRIPT = """#!{python}
import json, os, sys
d = os.environ['FAKE_DIR']
n = len(os.listdir(os.path.join(d, 'calls')))
open(os.path.join(d, 'calls', str(n)), 'w').write(json.dumps(
    {{'argv': sys.argv[1:], 'policy': next(
        (json.load(open(sys.argv[i + 1])) for i, a in enumerate(sys.argv)
         if a == '--expect'), None)}}))
replies = json.load(open(os.path.join(d, 'replies.json')))
reply = replies[min(n, len(replies) - 1)]
sys.stdout.write(reply['out'])
sys.stderr.write(reply.get('err', ''))
sys.exit(reply['code'])
"""


def violation(kind='transport', expected='SHM', actual='UDPv4'):
    return {'actual': actual, 'expected': expected, 'kind': kind, 'rule': 1,
            'topic': '/chatter', 'writer_node': '/talker', 'reader_node': '/listener',
            'writer_guid': 'w', 'reader_guid': 'r'}


def check_reply(violations=(), complete=True, code=None):
    ok = not violations and complete
    return {'code': (0 if ok else 1) if code is None else code,
            'out': json.dumps({
                'check_version': 1, 'discovery_complete': complete, 'ok': ok, 'pairs': 1,
                'rules_total': 1, 'violations': list(violations)})}


def doctor_reply(code, problems=()):
    return {'code': code, 'out': json.dumps({
        'doctor_version': 1, 'problems': list(problems), 'worst': 'info'})}


def problem(code, severity):
    return {'code': code, 'severity': severity, 'description': f'{code} happens'}


class FakeBinaryCase(unittest.TestCase):

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.dir = self.tmp.name
        os.mkdir(os.path.join(self.dir, 'calls'))
        path = os.path.join(self.dir, 'transport_viz')
        with open(path, 'w') as f:
            f.write(SCRIPT.format(python=sys.executable))
        os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)
        patcher = mock.patch.dict(os.environ, {
            BINARY_ENV: path, 'FAKE_DIR': self.dir, 'RMW_IMPLEMENTATION': 'rmw_fastrtps_cpp'})
        patcher.start()
        self.addCleanup(patcher.stop)
        sleeper = mock.patch.object(testing.time, 'sleep')
        self.sleep = sleeper.start()
        self.addCleanup(sleeper.stop)

    def replies(self, *replies):
        with open(os.path.join(self.dir, 'replies.json'), 'w') as f:
            json.dump(list(replies), f)

    def calls(self):
        names = sorted(os.listdir(os.path.join(self.dir, 'calls')), key=int)
        return [json.load(open(os.path.join(self.dir, 'calls', n))) for n in names]


class TestCheck(FakeBinaryCase):

    def test_holds(self):
        self.replies(check_reply())
        result = testing.assert_transport('/chatter', 'SHM')
        self.assertTrue(result.ok)
        self.assertEqual(result.pairs, 1)
        call, = self.calls()
        self.assertEqual(call['argv'][0], 'check')
        self.assertIn('--json', call['argv'])
        self.assertEqual(call['policy'], {
            'expect_version': 1, 'rules': [{'topic': '^/chatter$', 'transport': ['SHM']}]})

    def test_rule_options_and_run_options(self):
        self.replies(check_reply())
        testing.assert_transport(
            '/a.b', ['SHM', 'UDPv4'], node='/talker', min_pairs=2, domain=7, timeout=3,
            stats=True)
        call, = self.calls()
        self.assertEqual(call['policy']['rules'], [{
            'topic': '^/a\\.b$', 'transport': ['SHM', 'UDPv4'], 'node': '/talker',
            'min_pairs': 2}])
        argv = call['argv']
        self.assertEqual(argv[argv.index('--domain') + 1], '7')
        self.assertEqual(argv[argv.index('--timeout') + 1], '3')
        self.assertIn('--stats', argv)

    def test_transport_violation_fails_at_once(self):
        self.replies(check_reply([violation()]))
        with self.assertRaises(AssertionError) as raised:
            testing.assert_transport('/chatter', 'SHM')
        message = str(raised.exception)
        self.assertTrue(message.startswith('1 violation'), message)
        for text in ('/chatter', '/talker -> /listener', 'SHM', 'UDPv4'):
            self.assertIn(text, message)
        self.assertEqual(len(self.calls()), 1)

    def test_no_match_is_repeated_until_it_holds(self):
        self.replies(check_reply([violation('no-match', 'at least one pair', 'no pair')]),
                     check_reply([violation('min-pairs', '>= 1 pairs', '0')]), check_reply())
        testing.assert_transport('/chatter', 'SHM')
        self.assertEqual(len(self.calls()), 3)

    def test_incomplete_discovery_is_repeated(self):
        self.replies(check_reply([violation()], complete=False), check_reply())
        testing.assert_transport('/chatter', 'SHM')
        self.assertEqual(len(self.calls()), 2)

    def test_no_match_after_wait(self):
        self.replies(check_reply([violation('no-match', 'at least one pair', 'no pair')]))
        with mock.patch.object(testing.time, 'monotonic', side_effect=[0, 1, 2, 30]):
            with self.assertRaises(AssertionError) as raised:
                testing.assert_transport('/nothing', 'SHM', wait=5)
        self.assertIn('no-match', str(raised.exception))
        self.assertEqual(len(self.calls()), 3)

    def test_wait_zero_runs_once(self):
        self.replies(check_reply([violation('no-match', 'at least one pair', 'no pair')]))
        with self.assertRaises(AssertionError):
            testing.assert_transport('/nothing', 'SHM', wait=0)
        self.assertEqual(len(self.calls()), 1)

    def test_check_does_not_raise(self):
        self.replies(check_reply([violation()]))
        result = testing.check({'rules': [{'topic': '^/chatter$', 'transport': ['SHM']}]})
        self.assertFalse(result.ok)
        self.assertEqual(result.violations[0]['actual'], 'UDPv4')

    def test_policy_dict_keeps_its_expect_version(self):
        self.replies(check_reply())
        testing.assert_policy({'expect_version': 1, 'rules': []})
        self.assertEqual(self.calls()[0]['policy'], {'expect_version': 1, 'rules': []})

    def test_policy_path(self):
        path = os.path.join(self.dir, 'policy.json')
        with open(path, 'w') as f:
            json.dump({'expect_version': 1, 'rules': [{'topic': 'x'}]}, f)
        self.replies(check_reply())
        testing.assert_policy(path)
        call, = self.calls()
        self.assertEqual(call['argv'][call['argv'].index('--expect') + 1], path)

    def test_document_is_not_repeated(self):
        self.replies(check_reply([violation('no-match', 'at least one pair', 'no pair')]))
        with self.assertRaises(AssertionError):
            testing.assert_transport('/chatter', 'SHM', document='saved.json')
        call, = self.calls()
        self.assertEqual(call['argv'][-1], 'saved.json')

    def test_exit_3_is_a_tool_error(self):
        self.replies({'code': 3, 'out': '', 'err': 'bad policy: oops'})
        with self.assertRaises(testing.TransportToolError) as raised:
            testing.assert_transport('/chatter', 'SHM')
        self.assertIn('3', str(raised.exception))
        self.assertIn('bad policy: oops', str(raised.exception))

    def test_invalid_json_is_a_tool_error(self):
        self.replies({'code': 0, 'out': 'not json'})
        with self.assertRaises(testing.TransportToolError):
            testing.assert_transport('/chatter', 'SHM')

    def test_binary_not_found(self):
        with mock.patch.object(testing, 'find_binary', return_value=None):
            with self.assertRaises(testing.TransportToolError) as raised:
                testing.assert_transport('/chatter', 'SHM')
        self.assertIn('not found', str(raised.exception))

    def test_binary_argument(self):
        self.replies(check_reply())
        with mock.patch.dict(os.environ, {BINARY_ENV: '/nonexistent'}):
            testing.assert_transport('/chatter', 'SHM', binary=os.path.join(
                self.dir, 'transport_viz'))

    def test_null_discovery_complete_is_not_incomplete(self):
        reply = check_reply([violation()])
        document = json.loads(reply['out'])
        document['discovery_complete'] = None
        reply['out'] = json.dumps(document)
        self.replies(reply)
        with self.assertRaises(AssertionError) as raised:
            testing.assert_transport('/chatter', 'SHM')
        self.assertNotIn('not complete', str(raised.exception))
        self.assertEqual(len(self.calls()), 1)

    def test_no_match_names_the_rule_selector(self):
        self.replies(check_reply([{
            'kind': 'no-match', 'rule': 1, 'expected': 'at least one pair', 'actual': 'no pair',
            'topic': None}]))
        with self.assertRaises(AssertionError) as raised:
            testing.assert_transport('/nothing', 'SHM', node='/talker', wait=0)
        self.assertIn('rule 1 (topic ^/nothing$ node /talker): no-match', str(raised.exception))

    def test_timeout_is_a_tool_error(self):
        self.replies(check_reply())
        expired = testing.subprocess.TimeoutExpired('transport_viz', 21)
        with mock.patch.object(testing.subprocess, 'run', side_effect=expired):
            with self.assertRaises(testing.TransportToolError) as raised:
                testing.assert_transport('/chatter', 'SHM')
        self.assertIn('did not finish', str(raised.exception))

    def test_temporary_directories_are_removed(self):
        scratch = os.path.join(self.dir, 'scratch')
        os.mkdir(scratch)
        with mock.patch.object(tempfile, 'tempdir', scratch):
            self.replies(check_reply())
            testing.assert_transport('/chatter', 'SHM')
            self.replies({'code': 3, 'out': '', 'err': 'bad'})
            with self.assertRaises(testing.TransportToolError):
                testing.assert_transport('/chatter', 'SHM')
            expired = testing.subprocess.TimeoutExpired('transport_viz', 21)
            with mock.patch.object(testing.subprocess, 'run', side_effect=expired):
                with self.assertRaises(testing.TransportToolError):
                    testing.assert_transport('/chatter', 'SHM')
        self.assertEqual(os.listdir(scratch), [])

    def test_env_argument_reaches_the_lookups(self):
        self.replies(check_reply())
        with self.assertRaises(testing.TransportToolError) as raised:
            testing.assert_transport(
                '/chatter', 'SHM', env={'RMW_IMPLEMENTATION': 'rmw_cyclonedds_cpp'})
        self.assertIn('rmw_cyclonedds_cpp', str(raised.exception))
        self.assertEqual(self.calls(), [])
        with mock.patch.dict(os.environ, {BINARY_ENV: '/nonexistent'}):
            testing.assert_transport(
                '/chatter', 'SHM', env={BINARY_ENV: os.path.join(self.dir, 'transport_viz')})
        self.assertEqual(os.environ['RMW_IMPLEMENTATION'], 'rmw_fastrtps_cpp')

    def test_other_rmw(self):
        self.replies(check_reply())
        with mock.patch.dict(os.environ, {'RMW_IMPLEMENTATION': 'rmw_cyclonedds_cpp'}):
            with self.assertRaises(testing.TransportToolError) as raised:
                testing.assert_transport('/chatter', 'SHM')
        self.assertIn('rmw_cyclonedds_cpp', str(raised.exception))
        self.assertEqual(self.calls(), [])


class TestDoctor(FakeBinaryCase):

    def test_clean(self):
        self.replies(doctor_reply(0, [problem('both-shm-locators', 'info')]))
        testing.assert_no_problems()
        call, = self.calls()
        self.assertEqual(call['argv'][0], 'doctor')
        self.assertIn('--json', call['argv'])

    def test_warning(self):
        self.replies(doctor_reply(1, [problem('socket-buffer', 'warning')]))
        with self.assertRaises(AssertionError) as raised:
            testing.assert_no_problems()
        self.assertIn('socket-buffer', str(raised.exception))
        testing.assert_no_problems(allow_warnings=True)

    def test_error(self):
        self.replies(doctor_reply(2, [problem('no-route', 'error')]))
        for allow in (False, True):
            with self.assertRaises(AssertionError) as raised:
                testing.assert_no_problems(allow_warnings=allow)
            self.assertIn('no-route', str(raised.exception))

    def test_ignore_codes(self):
        self.replies(doctor_reply(
            2, [problem('no-route', 'error'), problem('socket-buffer', 'warning')]))
        testing.assert_no_problems(ignore_codes=['no-route', 'socket-buffer'])
        with self.assertRaises(AssertionError):
            testing.assert_no_problems(ignore_codes=['no-route'])
        testing.assert_no_problems(ignore_codes=['no-route'], allow_warnings=True)

    def test_exit_3(self):
        self.replies({'code': 3, 'out': '', 'err': 'usage'})
        with self.assertRaises(testing.TransportToolError):
            testing.assert_no_problems()

    def test_document(self):
        self.replies(doctor_reply(0))
        testing.assert_no_problems(document='saved.json')
        self.assertEqual(self.calls()[0]['argv'][-1], 'saved.json')

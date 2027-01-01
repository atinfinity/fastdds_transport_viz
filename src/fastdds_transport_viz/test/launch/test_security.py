# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Secured nodes on one host (#649): with the same settings the tool sees them as SHM.

Without credentials it says why their endpoints are missing, and with an enclave that is not in
the keystore it ends with a message instead of aborting.
"""
import atexit
import json
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(__file__))
from _common import (  # noqa: E402
    Base, create_keystore, description, node_action, run_tool, security_env, topic)

from ament_index_python.packages import get_package_prefix  # noqa: E402

KEYSTORE = tempfile.mkdtemp(prefix='ftv_keystore_')
atexit.register(shutil.rmtree, KEYSTORE, ignore_errors=True)
TOOL = ['ros2', 'run', 'fastdds_transport_viz', 'transport_viz', '--json']


def generate_test_description():
    create_keystore(KEYSTORE, '/talker', '/listener', '/viz')
    return description([
        node_action('demo_nodes_cpp', 'talker', 'talker', security_env(KEYSTORE, '/talker')),
        node_action('demo_nodes_cpp', 'listener', 'listener', security_env(KEYSTORE, '/listener')),
    ]), {}


class TestSecurity(Base):

    def run_json(self, env):
        p = run_tool([*TOOL, '--timeout', '10'], timeout=40, env={**os.environ, **env})
        return json.loads(p.stdout), p.stderr

    def test_the_tool_with_an_enclave_sees_shm(self):
        for _ in range(3):   # discovery under load
            doc, stderr = self.run_json(security_env(KEYSTORE, '/viz'))
            if any(t['topic'] == '/chatter' and t['pairs'] for t in doc['topics']):
                break
        chatter = topic(doc, '/chatter')
        self.assertEqual(len(chatter['pairs']), 1, (chatter, stderr))
        pair = chatter['pairs'][0]
        self.assertEqual(pair['transport'], 'SHM', pair)
        self.assertEqual(pair['confidence'], 'certain', pair)
        self.assertIn('same-host-guid', pair['reasons'])
        self.assertEqual((pair['writer_node'], pair['reader_node']), ('/talker', '/listener'))
        self.assertNotIn('the tool does not', stderr)
        self.assertNotIn('DDS Security is on', stderr)

    def test_the_tool_without_credentials_says_so(self):
        for _ in range(3):
            doc, stderr = self.run_json({})
            if doc['discovery']['participants_without_endpoints'] == 2:
                break
        self.assertNotIn('/chatter', [t['topic'] for t in doc['topics']])
        self.assertIn('2 participants use DDS Security and the tool does not', stderr)
        self.assertNotIn('discovery was still in progress', stderr)
        self.assertIs(doc['discovery']['complete'], False)

    def test_watch_without_credentials_says_so_once(self):
        # the first frame can come before the nodes are discovered
        tool = os.path.join(
            get_package_prefix('fastdds_transport_viz'), 'lib', 'fastdds_transport_viz',
            'transport_viz')
        p = subprocess.run(
            ['timeout', '-s', 'INT', '8', tool, '--watch'],
            capture_output=True, text=True, timeout=40)
        self.assertEqual(p.stderr.count('DDS Security and the tool does not'), 1, p.stderr)
        self.assertIn('2 participants use DDS Security, the tool needs ROS_SECURITY_*', p.stdout)

    def test_permissive_without_an_enclave_names_it(self):
        env = {**security_env(KEYSTORE, '/nothere'), 'ROS_SECURITY_STRATEGY': 'Permissive'}
        for _ in range(3):
            stderr = self.run_json(env)[1]
            if 'DDS Security and the tool does not' in stderr:
                break
        self.assertIn('runs without security: its enclave (/nothere) was not found', stderr)

    def test_another_ca_sees_nobody_and_says_so(self):
        with tempfile.TemporaryDirectory(prefix='ftv_keystore_') as other:
            create_keystore(other, '/viz')
            doc, stderr = self.run_json(security_env(other, '/viz'))
        self.assertEqual(doc['topics'], [])
        self.assertIn('DDS Security is on and no other participant was seen', stderr)

    def test_a_missing_enclave_is_an_error_message(self):
        for override, args in (
                ('/nothere', []),
                ('', ['--ros-args', '--enclave', '/nothere']),
                ('', ['--watch', '--json', '--publish', '--ros-args', '--enclave', '/nothere',
                      '--', '--enclave', '/after'])):
            with self.subTest(args=args):
                p = subprocess.run(
                    [*TOOL, *args], capture_output=True, text=True, timeout=40,
                    env={**os.environ, **security_env(KEYSTORE, override)})
                self.assertEqual(p.returncode, 1, p.stderr)
                self.assertNotIn('{', p.stdout)   # ros2 run adds a line of its own
                self.assertIn('transport_viz: failed to initialize rcl', p.stderr)
                self.assertIn(
                    'the enclave of the tool (/nothere) must be in the keystore', p.stderr)
                self.assertEqual('--publish' in args, 'rt/transport_viz/document' in p.stderr)

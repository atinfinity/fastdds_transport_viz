# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""--stats in a secured graph (#650): it works once the permissions allow the statistics topics."""
import atexit
import json
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(__file__))
from _common import (  # noqa: E402
    allow_statistics, Base, create_keystore, description, node_action, run_tool, security_env,
    skip_without_statistics, STATS_ENV, topic)

KEYSTORE = tempfile.mkdtemp(prefix='ftv_keystore_')
atexit.register(shutil.rmtree, KEYSTORE, ignore_errors=True)
TOOL = ['ros2', 'run', 'fastdds_transport_viz', 'transport_viz', '--json', '--stats']


def generate_test_description():
    create_keystore(KEYSTORE, '/talker', '/listener', '/viz', '/viz_default')
    # the nodes too: without it Fast DDS 2.14 and 3.6.2 crash in a node with FASTDDS_STATISTICS
    allow_statistics(KEYSTORE, '/talker', '/listener', '/viz')
    return description([
        node_action('demo_nodes_cpp', name, name,
                    {**STATS_ENV, **security_env(KEYSTORE, '/' + name)})
        for name in ('talker', 'listener')
    ]), {}


class TestSecurityStats(Base):

    @skip_without_statistics
    def test_measures_when_the_permissions_allow_it(self):
        for _ in range(4):   # discovery under load
            p = run_tool([*TOOL, '--timeout', '10'], timeout=40,
                         env={**os.environ, **security_env(KEYSTORE, '/viz')})
            doc = json.loads(p.stdout)
            pairs = [q for t in doc['topics'] if t['topic'] == '/chatter' for q in t['pairs']]
            if pairs and pairs[0]['measured']['transports'] and pairs[0]['measured']['latency_s']:
                break
        pair = topic(doc, '/chatter')['pairs'][0]
        self.assertEqual(pair['transport'], 'SHM', pair)
        self.assertEqual(pair['measured']['transports'], ['SHM'], pair)
        self.assertGreater(pair['measured']['latency_s']['mean'], 0, pair)
        self.assertNotIn('stats-not-enabled-on-writer', pair['warnings'])

    def test_default_permissions_are_an_error_message(self):
        p = subprocess.run(
            TOOL, capture_output=True, text=True, timeout=40,
            env={**os.environ, **security_env(KEYSTORE, '/viz_default')})
        self.assertEqual(p.returncode, 1, p.stderr)
        self.assertIn('failed to create statistics reader', p.stderr)
        self.assertIn(
            '--stats also needs permission to subscribe to _fastdds_statistics_*', p.stderr)

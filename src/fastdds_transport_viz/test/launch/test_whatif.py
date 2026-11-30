# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
`transport_viz whatif` against reality (#250).

A talker runs for the whole test. The listener is observed with the default transports, the
document is asked what `builtin_transports=UDPv4` on the listener would change, and then the
listener is restarted with a UDPv4-only profile: the prediction and the second observation
show the same transport for the pair.
"""
import json
import os
import signal
import subprocess
import sys
import time
import unittest

sys.path.insert(0, os.path.dirname(__file__))
from _common import (  # noqa: E402
    Base, description, FASTDDS_26, node_action, transport_viz_json, udpv4_only_env)

from ament_index_python.packages import get_package_prefix  # noqa: E402
import launch_testing  # noqa: E402

BINARY = os.path.join(get_package_prefix('fastdds_transport_viz'), 'lib',
                      'fastdds_transport_viz', 'transport_viz')


def generate_test_description():
    return description([node_action('demo_nodes_cpp', 'talker', 'talker')]), {}


def start_listener(**env):
    return subprocess.Popen(
        ['ros2', 'run', 'demo_nodes_cpp', 'listener'], stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL, start_new_session=True, env={**os.environ, **env})


def stop(proc):
    os.killpg(os.getpgid(proc.pid), signal.SIGINT)
    try:
        proc.wait(timeout=10)
    except subprocess.TimeoutExpired:
        os.killpg(os.getpgid(proc.pid), signal.SIGKILL)
        proc.wait()
    time.sleep(2.0)   # let the departure be discovered


def chatter_pair(doc):
    topic = next((t for t in doc['topics'] if t['topic'] == '/chatter'), None)
    return next((p for p in topic['pairs'] if p['reader_node'] == '/listener'),
                None) if topic else None


class TestWhatIf(Base):

    def capture(self, path, locators):
        """Observe until the listener announces exactly the `locators` kinds."""
        for _ in range(8):
            doc = transport_viz_json(['--topic', '^/chatter$'])
            pair = chatter_pair(doc)
            if pair:
                reader = next(r for t in doc['topics'] for r in t['readers']
                              if r['guid'] == pair['reader_guid'])
                if {loc['kind'] for loc in reader['unicast_locators']} == locators:
                    with open(path, 'w') as f:
                        json.dump(doc, f)
                    return pair
            time.sleep(1.0)
        self.fail(f'no /chatter pair to /listener with {locators} discovered')

    # there the document does not say which UDPv4 locators the listener has: refused
    @unittest.skipIf(FASTDDS_26, 'Fast DDS 2.6 hides the UDPv4 locators on the same host')
    def test_prediction_matches_the_restarted_listener(self):
        tmp = os.environ.get('TMPDIR', '/tmp')
        before, predicted, after = (os.path.join(tmp, f'transport_viz_whatif_{n}.json')
                                    for n in ('before', 'predicted', 'after'))
        listener = start_listener()
        try:
            pair = self.capture(before, {'SHM', 'UDPv4'})
        finally:
            stop(listener)
        self.assertEqual(pair['transport'], 'SHM')

        r = subprocess.run(
            [BINARY, 'whatif', before, '--set', 'builtin_transports=UDPv4@node=^/listener$',
             '--json'], capture_output=True, text=True, timeout=30)
        self.assertEqual(r.returncode, 1, r)
        self.assertNotIn('predicts', r.stderr.replace('predicted, not observed', ''))
        with open(predicted, 'w') as f:
            f.write(r.stdout)
        moved = chatter_pair(json.loads(r.stdout))
        self.assertEqual(moved['transport'], 'UDPv4')
        self.assertIn('whatif-setting', moved['reasons'])

        listener = start_listener(**udpv4_only_env())
        try:
            pair = self.capture(after, {'UDPv4'})
        finally:
            stop(listener)
        self.assertEqual(pair['transport'], moved['transport'])
        self.assertEqual(pair['locator']['address'], moved['locator']['address'])
        self.assertEqual(pair['reasons'],
                         [c for c in moved['reasons'] if c != 'whatif-setting'])


@launch_testing.post_shutdown_test()
class TestShutdown(Base):

    def test_exit_codes(self, proc_info):
        pass

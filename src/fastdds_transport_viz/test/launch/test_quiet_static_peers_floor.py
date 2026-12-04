# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
With static peers a one-shot run observes for at least 3.5 s before it stops on quiet (#405).

Under ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST with ROS_STATIC_PEERS, runs stopped on quiet
after about 1.2 s with a remote talker and without the local listener: a participant that
misses its first exchange with the tool announces itself again only with its next periodic
announcement, up to 3 s later. When static peers were applied to the observer participant,
the quiet stop now waits for one announcement period and a margin; the default --timeout of
6 s is above that floor. An explicit shorter --timeout still ends the run.
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
from _common import (  # noqa: E402
    Base, description, node_action, pair_of, run_tool, skip_without_discovery_range)

import launch_testing  # noqa: E402

ENV = {'ROS_AUTOMATIC_DISCOVERY_RANGE': 'LOCALHOST', 'ROS_STATIC_PEERS': '127.0.0.1'}


def generate_test_description():
    return description([
        node_action('demo_nodes_cpp', 'talker', 'talker', ENV),
        node_action('demo_nodes_cpp', 'listener', 'listener', ENV),
    ]), {}


def run_json(args, env):
    full_env = dict(os.environ)
    full_env.pop('ROS_STATIC_PEERS', None)
    full_env.update(env)
    p = run_tool(
        ['ros2', 'run', 'fastdds_transport_viz', 'transport_viz', '--json', *args],
        timeout=60, env=full_env)
    return json.loads(p.stdout), p.stderr


@skip_without_discovery_range
class TestQuietStaticPeersFloor(Base):

    def test_the_default_run_observes_for_the_floor(self):
        doc, stderr = run_json([], ENV)
        d = doc['discovery']
        # at the former default --timeout of 3 s this would read `timeout`
        self.assertEqual(d['stopped_on'], 'quiet', (d, stderr))
        self.assertGreaterEqual(doc['observation_seconds'], 3.5, doc['observation_seconds'])
        self.assertLess(doc['observation_seconds'], 6.0, doc['observation_seconds'])
        pair_of(doc, '/chatter', reader_node='/listener')

    def test_an_explicit_timeout_stays_the_cap(self):
        doc, stderr = run_json(['--timeout', '2'], ENV)
        d = doc['discovery']
        self.assertEqual(d['stopped_on'], 'timeout', (d, stderr))
        self.assertLess(doc['observation_seconds'], 3.5, doc['observation_seconds'])

    def test_no_floor_without_static_peers(self):
        # The tool without the peers: a cap below the floor, so a floor would end every run on
        # timeout, and the plain quiet stop ends one before it. Discovery alone can take about
        # 3 s on a loaded runner (Lyrical, arm64), which leaves no quiet second before the cap:
        # up to 3 runs, since a floor ends all of them on timeout.
        for _ in range(3):
            doc, stderr = run_json(
                ['--timeout', '3.4'], {'ROS_AUTOMATIC_DISCOVERY_RANGE': 'LOCALHOST'})
            d = doc['discovery']
            if d['stopped_on'] == 'quiet':
                break
        self.assertEqual(d['stopped_on'], 'quiet', (d, doc['observation_seconds'], stderr))
        self.assertLess(doc['observation_seconds'], 3.5, (d, doc['observation_seconds']))


@launch_testing.post_shutdown_test()
class TestShutdown(Base):

    def test_exit_codes(self, proc_info):
        pass

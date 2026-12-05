# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Every one-shot run observes for at least 3.5 s before it stops on quiet (#405, #433).

Under ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST with ROS_STATIC_PEERS, runs stopped on quiet
after about 1.2 s with a remote talker and without the local listener: a participant that
misses its first exchange with the tool announces itself again only with its next periodic
announcement, up to 3 s later. LOCALHOST without static peers missed a node the same way, and
so did 2 in 100 single-host runs on Jazzy with the defaults (#433). So the quiet stop of every
one-shot run waits for one announcement period and a margin, whatever the range and on every
distribution; the default --timeout of 6 s is above that floor. An explicit shorter --timeout
still ends the run, and --watch has no floor.
"""
import json
import os
import signal
import subprocess
import sys

sys.path.insert(0, os.path.dirname(__file__))
from _common import (  # noqa: E402
    Base, description, node_action, pair_of, run_tool, skip_without_discovery_range)

from ament_index_python.packages import get_package_prefix  # noqa: E402
import launch_testing  # noqa: E402

ENV = {'ROS_AUTOMATIC_DISCOVERY_RANGE': 'LOCALHOST', 'ROS_STATIC_PEERS': '127.0.0.1'}


def generate_test_description():
    return description([
        node_action('demo_nodes_cpp', 'talker', 'talker', ENV),
        node_action('demo_nodes_cpp', 'listener', 'listener', ENV),
    ]), {}


def tool_env(env):
    full_env = dict(os.environ)
    full_env.pop('ROS_STATIC_PEERS', None)
    full_env.pop('ROS_AUTOMATIC_DISCOVERY_RANGE', None)
    full_env.update(env)
    return full_env


def run_json(args, env):
    p = run_tool(
        ['ros2', 'run', 'fastdds_transport_viz', 'transport_viz', '--json', *args],
        timeout=60, env=tool_env(env))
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
        self.assertEqual(d['min_observation_seconds'], 3.5, d)
        pair_of(doc, '/chatter', reader_node='/listener')

    def test_an_explicit_timeout_stays_the_cap(self):
        doc, stderr = run_json(['--timeout', '2'], ENV)
        d = doc['discovery']
        self.assertEqual(d['stopped_on'], 'timeout', (d, stderr))
        self.assertLess(doc['observation_seconds'], 3.5, doc['observation_seconds'])

    def test_the_floor_under_localhost_without_static_peers(self):
        doc, stderr = run_json([], {'ROS_AUTOMATIC_DISCOVERY_RANGE': 'LOCALHOST'})
        d = doc['discovery']
        self.assertEqual(d['stopped_on'], 'quiet', (d, stderr))
        self.assertEqual(d['min_observation_seconds'], 3.5, d)
        self.assertGreaterEqual(doc['observation_seconds'], 3.5, doc['observation_seconds'])
        self.assertLess(doc['observation_seconds'], 6.0, doc['observation_seconds'])


class TestFloorWithTheRangeUnset(Base):
    # #433: the tool with the range unset and no static peers; on Humble the nodes' range is
    # ignored as well, which changes nothing here: every one-shot run has the floor.

    def test_the_floor_with_the_range_unset(self):
        doc, stderr = run_json([], {})
        d = doc['discovery']
        self.assertEqual(d['stopped_on'], 'quiet', (d, stderr))
        self.assertEqual(d['min_observation_seconds'], 3.5, d)
        self.assertGreaterEqual(doc['observation_seconds'], 3.5, doc['observation_seconds'])
        self.assertLess(doc['observation_seconds'], 6.0, doc['observation_seconds'])

    def test_a_timeout_below_the_floor_is_the_opt_out(self):
        doc, stderr = run_json(['--timeout', '2'], {})
        d = doc['discovery']
        self.assertEqual(d['stopped_on'], 'timeout', (d, stderr))
        self.assertLess(doc['observation_seconds'], 3.5, doc['observation_seconds'])
        self.assertEqual(d['min_observation_seconds'], 3.5, d)

    def test_no_floor_with_watch(self):
        # the first frame of --watch comes after the plain quiet stop, before the floor.
        # Discovery alone can take about 3 s on a loaded runner (Lyrical, arm64): up to 3 runs.
        binary = os.path.join(get_package_prefix('fastdds_transport_viz'), 'lib',
                              'fastdds_transport_viz', 'transport_viz')
        for _ in range(3):
            # the binary itself: terminating the `ros2 run` wrapper would leave it running
            proc = subprocess.Popen(
                [binary, '--watch', '--json', '--interval', '1'],
                stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True,
                env=tool_env({}))
            try:
                line = proc.stdout.readline()
            finally:
                proc.send_signal(signal.SIGINT)
                try:
                    proc.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
            self.assertTrue(line, 'no --watch frame: the tool ended or failed before one')
            doc = json.loads(line)
            if doc['observation_seconds'] < 3.5:
                break
        d = doc['discovery']
        self.assertEqual(d['min_observation_seconds'], 0, d)
        self.assertLess(doc['observation_seconds'], 3.5, (d, doc['observation_seconds']))


@launch_testing.post_shutdown_test()
class TestShutdown(Base):

    def test_exit_codes(self, proc_info):
        pass

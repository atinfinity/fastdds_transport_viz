# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
The tool's own participants never end a run on --quiet (#296).

The tool discovers its own rclcpp participant within milliseconds. Those events counted as
"something was discovered" (#74), so a run whose nodes took longer than --quiet to answer
stopped on quiet with `topics: []` (1 of 40 runs next to a talker and a listener). Here the
domain holds no other participant at all: the run must wait for --timeout instead of
stopping on quiet after its own discovery.
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
from _common import Base, description, run_tool  # noqa: E402
import launch  # noqa: E402


def generate_test_description():
    # launch_testing ends a test whose launch has no process left; this one joins no domain
    return description([launch.actions.ExecuteProcess(cmd=['sleep', '120'])]), {}


class TestQuietOwnParticipants(Base):

    def test_own_participants_alone_do_not_end_the_run_on_quiet(self):
        p = run_tool(
            ['ros2', 'run', 'fastdds_transport_viz', 'transport_viz', '--json',
             '--timeout', '5', '--quiet', '1'], timeout=60)
        doc = json.loads(p.stdout)
        d = doc['discovery']
        self.assertEqual(d['stopped_on'], 'timeout', d)
        self.assertGreater(d['events'], 0, d)   # the own participants' events did arrive
        # above the floor of 3.5 s (#433), which a --timeout of 3 would have hidden: a quiet
        # stop on the own participants would end the run there
        self.assertGreaterEqual(doc['observation_seconds'], 5.0, doc['observation_seconds'])
        self.assertEqual(doc['topics'], [], doc['topics'])

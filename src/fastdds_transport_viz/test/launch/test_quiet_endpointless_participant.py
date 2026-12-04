# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
A participant without endpoints holds the quiet stop, then makes the view incomplete (#405).

Over a slow link a participant can be discovered more than --quiet before its first
endpoint: a run stopped on quiet after 1.15 s with the remote participant known and none of
its endpoints, and still said `complete: true`. A one-shot run now waits up to 2 s past
--quiet while a live participant has no endpoint discovered, and reports `complete: false`
when it still has none. Here `bare_participant` never creates one: the run stops on quiet
after --quiet plus the grace, and says why its view is incomplete.
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
from _common import Base, description, node_action, run_tool  # noqa: E402

WARNING = 'warning: discovery was still in progress'


def generate_test_description():
    return description([
        node_action('demo_nodes_cpp', 'talker', 'talker'),
        node_action('fastdds_transport_viz', 'bare_participant', 'bare_participant'),
    ]), {}


class TestQuietEndpointlessParticipant(Base):

    def test_the_quiet_stop_waits_and_the_view_is_incomplete(self):
        # The tool can miss its first exchange with bare_participant and stop on quiet after
        # about 1 s without having discovered it, as #405 saw between two hosts; the next SPDP
        # announcement would come 3 s later. Such a run says nothing about the hold, so run
        # again, up to 3 times, until bare_participant is among the participants.
        for _ in range(3):
            p = run_tool(
                ['ros2', 'run', 'fastdds_transport_viz', 'transport_viz', '--json',
                 '--timeout', '10'], timeout=60)
            doc = json.loads(p.stdout)
            d = doc['discovery']
            if d['participants_without_endpoints'] > 0:
                break
        participants = [x.get('guid_prefix') for x in doc.get('participants', [])]
        self.assertEqual(d['stopped_on'], 'quiet', (d, p.stderr))
        self.assertEqual(d['participants_without_endpoints'], 1, (d, participants))
        # --quiet 1 plus the 2 s grace, counted from the last discovery event, which can come
        # before the clock of observation_seconds starts; a plain quiet stop is about 1 s
        self.assertGreaterEqual(doc['observation_seconds'], 2.5, (d, doc['observation_seconds']))
        self.assertLess(doc['observation_seconds'], 6.0, (d, doc['observation_seconds']))
        self.assertIs(d['complete'], False, d)
        self.assertIn(WARNING, p.stderr, p.stderr)
        self.assertIn('1 participant had no endpoint discovered', p.stderr, p.stderr)

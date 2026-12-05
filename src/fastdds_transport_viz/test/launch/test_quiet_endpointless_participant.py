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


def last_event_seconds(stderr):
    """When the last discovery event came, in seconds from the start of the observation."""
    for line in stderr.splitlines():
        if line.startswith('{"ftv_profile":"discovery"'):
            return json.loads(line)['last_event_ms'] / 1000.0
    raise AssertionError(f'no FTV_PROFILE discovery line in stderr:\n{stderr}')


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
                 '--timeout', '10'], timeout=60, env=dict(os.environ, FTV_PROFILE='1'))
            doc = json.loads(p.stdout)
            d = doc['discovery']
            if d['participants_without_endpoints'] > 0:
                break
        participants = [x.get('guid_prefix') for x in doc.get('participants', [])]
        self.assertEqual(d['stopped_on'], 'quiet', (d, p.stderr))
        self.assertEqual(d['participants_without_endpoints'], 1, (d, participants))
        # --quiet 1 plus the 2 s grace, counted from the last discovery event, which can come
        # before the clock of observation_seconds starts; and never before the floor of 3.5 s
        # of every one-shot run (#433)
        seconds = doc['observation_seconds']
        self.assertGreaterEqual(seconds, 3.5, (d, seconds))
        # #424: the hold counts from the last discovery event, not from the start, and that
        # event can come late: a participant whose first exchange with the tool was missed
        # announces itself again 3 s later, and a slow host delays discovery (1.6 s on one
        # CPU). The coverage job then stopped at 6.17 s with the same 29 events as a 3.1 s
        # run. So the hold is bounded from the last event, which FTV_PROFILE reports.
        last_event = last_event_seconds(p.stderr)
        self.assertGreaterEqual(seconds - last_event, 2.5, (d, seconds, last_event))
        self.assertLess(seconds - last_event, 4.0, (d, seconds, last_event))
        self.assertIs(d['complete'], False, d)
        self.assertIn(WARNING, p.stderr, p.stderr)
        self.assertIn('1 participant had no endpoint discovered', p.stderr, p.stderr)

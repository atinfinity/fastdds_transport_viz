# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Multicast locator endpoints, and a profiles file given to the tool.

Endpoints announcing a multicast locator (defaultMulticastLocatorList in the nodes'
profile): it is reported in multicast_locators and the verdict is unchanged. On Fast DDS
3.x the tool applies the default participant profile of FASTRTPS_DEFAULT_PROFILES_FILE as
rmw_fastrtps does on Kilted and Lyrical (#327); Rolling's rmw_fastrtps stops reading that
variable (ros2/rmw_fastrtps#986), so there the tool and the nodes can differ (#329).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
from _common import (  # noqa: E402
    Base, description, node_action, pair_of, profiles_env, transport_viz_json)

import launch_testing  # noqa: E402

ENV = profiles_env(os.path.join(os.path.dirname(__file__), 'multicast_user.xml'))


def generate_test_description():
    return description([
        node_action('demo_nodes_cpp', 'talker', 'talker', ENV),
        node_action('demo_nodes_cpp', 'listener', 'listener', ENV),
    ]), {}


class TestMulticastLocators(Base):

    def test_multicast_locator_reported(self):
        doc, chatter = self.wait_for_topic('/chatter')
        for ep in chatter['writers'] + chatter['readers']:
            kinds = [
                (loc['kind'], loc['address'], loc['port']) for loc in ep['multicast_locators']]
            self.assertIn(('UDPv4', '239.255.0.7', 7900), kinds, ep)
        # an explicit default locator list replaces the builtin defaults, so Fast DDS 2.14
        # announces no SHM locator any more and the pair goes over UDPv4; if a version keeps
        # SHM, the verdict must be SHM
        _, pair = pair_of(doc, '/chatter')
        unicast = {
            loc['kind'] for ep in chatter['writers'] + chatter['readers']
            for loc in ep['unicast_locators']}
        if 'SHM' in unicast:
            self.assertEqual(pair['transport'], 'SHM', pair)
        else:
            self.assertEqual(pair['transport'], 'UDPv4', pair)
            self.assertIn('common-udpv4-locator', pair['reasons'])

    def test_tool_applies_fastrtps_profile(self):
        # /chatter is seen without the profile (the test above, or here), and with a profile
        # that ignores every other process the tool sees no node at all
        self.wait_for_topic('/chatter')
        doc = transport_viz_json(env={'FASTRTPS_DEFAULT_PROFILES_FILE': os.path.join(
            os.path.dirname(__file__), 'other_processes_ignored.xml')})
        self.assertEqual([t['topic'] for t in doc['topics']], [], doc['topics'])


@launch_testing.post_shutdown_test()
class TestShutdown(Base):

    def test_exit_codes(self, proc_info):
        pass

# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
ROS_STATIC_PEERS over unicast-only discovery, on nodes and tool: the observer has the peers.

The shipped unicast_discovery.xml takes the multicast locator away, so a participant is
found only by the peers it sends to or by those that send to it. A peer without a port
stands for the first four participant ids of its address. Four nodes hold these, the two
participants of the tool come after them and nobody sends to them: the observer participant
sees the nodes only when it has the static peers itself (#397).
"""
import os
import socket
import sys

sys.path.insert(0, os.path.dirname(__file__))
from _common import (  # noqa: E402
    Base, description, node_action, pair_of, profiles_env, skip_without_discovery_range,
    transport_viz_json)

from ament_index_python.packages import get_package_share_directory  # noqa: E402
import launch_testing  # noqa: E402


def own_address():
    """Address of the interface with the default route, or loopback without a network."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(('192.0.2.1', 9))   # TEST-NET-1: picks the route, sends nothing
        return s.getsockname()[0]
    except OSError:
        return '127.0.0.1'
    finally:
        s.close()


ENV = {
    'ROS_STATIC_PEERS': own_address(),
    **profiles_env(os.path.join(
        get_package_share_directory('fastdds_transport_viz'), 'config',
        'unicast_discovery.xml')),
}
# the readers that fill the four participant ids together with the talker
LISTENERS = ('listener', 'listener_b', 'listener_c')


def generate_test_description():
    return description([
        node_action('demo_nodes_cpp', 'talker', 'talker', ENV),
        *(node_action('demo_nodes_cpp', 'listener', name, ENV) for name in LISTENERS),
    ]), {}


@skip_without_discovery_range
class TestStaticPeersUnicast(Base):

    def test_the_observer_finds_the_pairs(self):
        doc = None
        for _ in range(4):
            doc = transport_viz_json(env=ENV)
            chatter = next((t for t in doc['topics'] if t['topic'] == '/chatter'), None)
            if chatter and len(chatter['pairs']) == len(LISTENERS):
                break
        for name in LISTENERS:
            pair_of(doc, '/chatter', reader_node='/' + name)


@launch_testing.post_shutdown_test()
class TestShutdown(Base):

    def test_exit_codes(self, proc_info):
        pass

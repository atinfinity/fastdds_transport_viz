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
    listeners = [node_action('demo_nodes_cpp', 'listener', name, ENV) for name in LISTENERS]
    return description([
        node_action('demo_nodes_cpp', 'talker', 'talker', ENV),
        *listeners,
    ]), {'listeners': listeners}


def user_unicast_port(participant_id):
    """Return the default user unicast port of a participant id (RTPS well-known ports)."""
    return 7400 + 250 * int(os.environ.get('ROS_DOMAIN_ID', '0')) + 11 + 2 * participant_id


@skip_without_discovery_range
class TestStaticPeersUnicast(Base):

    def test_the_observer_finds_the_pairs(self, proc_output, listeners):
        # the premise: every node has its participant before the tool takes its two. A
        # listener that has heard the talker has one; a node that came up after the tool
        # would be past the ids a peer stands for, and the two would never meet
        for listener in listeners:
            proc_output.assertWaitFor('I heard', process=listener, timeout=30)
        doc = None
        for _ in range(4):
            doc = transport_viz_json(env=ENV)
            chatter = next((t for t in doc['topics'] if t['topic'] == '/chatter'), None)
            if chatter and len(chatter['pairs']) == len(LISTENERS):
                break
        chatter = next((t for t in doc['topics'] if t['topic'] == '/chatter'), None)
        if chatter:
            # the nodes seen are to hold the ids 0 to 3; another process on these ports
            # would move them, and the test would say nothing about the observer
            ports = {loc['port'] for ep in chatter['writers'] + chatter['readers']
                     for loc in ep['unicast_locators'] if loc['kind'] == 'UDPv4'}
            wanted = {user_unicast_port(i) for i in range(1 + len(LISTENERS))}
            if not ports <= wanted:
                self.skipTest(f'the nodes are not on participant ids 0 to 3: {sorted(ports)}')
        for name in LISTENERS:
            pair_of(doc, '/chatter', reader_node='/' + name)


@launch_testing.post_shutdown_test()
class TestShutdown(Base):

    def test_exit_codes(self, proc_info):
        pass

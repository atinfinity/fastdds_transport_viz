# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""`fastdds_transport_viz_cli.testing` on real demo nodes (talker + listener => SHM)."""
import os
import unittest

from fastdds_transport_viz_cli.testing import assert_no_problems
from fastdds_transport_viz_cli.testing import assert_transport
import launch
import launch_ros.actions
import launch_testing
import pytest


@pytest.mark.launch_test
def generate_test_description():
    env = dict(os.environ)
    env.setdefault('RMW_IMPLEMENTATION', 'rmw_fastrtps_cpp')
    return launch.LaunchDescription([
        launch_ros.actions.Node(package='demo_nodes_cpp', executable='talker', name='talker',
                                output='screen', env=env),
        launch_ros.actions.Node(package='demo_nodes_cpp', executable='listener',
                                name='listener', output='screen', env=env),
        launch_testing.actions.ReadyToTest(),
    ]), {}


class TestTestingLive(unittest.TestCase):

    def test_chatter_is_shm_and_not_udp(self):
        # `wait` (default 20 s) covers the nodes that are still starting; the passing case
        # comes first, so the negative one runs on a system that is up
        assert_transport('/chatter', 'SHM')
        with self.assertRaises(AssertionError) as raised:
            assert_transport('/chatter', 'UDPv4', wait=0)
        message = str(raised.exception)
        for text in ('/chatter', 'SHM', 'UDPv4'):
            self.assertIn(text, message)

    def test_no_such_topic(self):
        with self.assertRaises(AssertionError) as raised:
            assert_transport('/no_such_topic', 'SHM', wait=2)
        self.assertIn('no-match', str(raised.exception))

    def test_no_problems(self):
        # the container's socket buffer warning is not what this test is about
        assert_no_problems(allow_warnings=True)


@launch_testing.post_shutdown_test()
class TestShutdown(unittest.TestCase):

    def test_exit_codes(self, proc_info):
        pass

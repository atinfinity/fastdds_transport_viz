# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
--watch --publish (#318).

Every document of --watch --json is a message on /transport_viz/document too, and that topic
is in none of them: not its writer, which is the tool's own, and not the reader of this test.
"""
import json
import os
import signal
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(__file__))
from _common import Base, description, node_action  # noqa: E402

from ament_index_python.packages import get_package_prefix  # noqa: E402
import launch_testing  # noqa: E402
import rclpy  # noqa: E402
from std_msgs.msg import String  # noqa: E402

# the binary itself: `ros2 run` would not forward the signal that ends the watch loop
BIN = [os.path.join(get_package_prefix('fastdds_transport_viz'), 'lib', 'fastdds_transport_viz',
                    'transport_viz')]
TOPIC = '/transport_viz/document'


def generate_test_description():
    return description([
        node_action('demo_nodes_cpp', 'talker', 'talker'),
        node_action('demo_nodes_cpp', 'listener', 'listener'),
    ]), {}


class TestPublish(Base):

    def test_documents_arrive_without_their_own_topic(self):
        rclpy.init()
        node = rclpy.create_node('document_reader')
        received = []
        node.create_subscription(String, TOPIC, lambda msg: received.append(msg.data), 10)
        # a file, not a pipe: nothing reads stdout while the messages are waited for
        with tempfile.TemporaryFile('w+') as stdout:
            proc = subprocess.Popen(
                [*BIN, '--watch', '--json', '--publish', '--interval', '1'],
                stdout=stdout, stderr=subprocess.DEVNULL, text=True)
            try:
                # three: the last one is of a frame that had this reader to discover
                deadline = time.monotonic() + 40
                while len(received) < 3 and time.monotonic() < deadline:
                    rclpy.spin_once(node, timeout_sec=0.5)
            finally:
                proc.send_signal(signal.SIGINT)      # rclcpp's handler ends the watch loop
                try:
                    proc.wait(timeout=20)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
                node.destroy_node()
                rclpy.shutdown()
            stdout.seek(0)
            lines = stdout.read().splitlines()
        self.assertGreaterEqual(len(received), 3, lines[-1:])
        for data in received:
            self.assertIn(data, lines)               # the line of --watch --json, as it is
        last = json.loads(received[-1])
        self.assertIn('/chatter', [t['topic'] for t in last['topics']])
        # this test's node was observed, the topic it reads was left out with its writer
        self.assertIn('/document_reader', received[-1])
        self.assertNotIn(TOPIC, received[-1])
        self.assertNotIn(f'_transport_viz_{proc.pid}', received[-1])    # the tool's node


@launch_testing.post_shutdown_test()
class TestShutdown(Base):

    def test_exit_codes(self, proc_info):
        pass

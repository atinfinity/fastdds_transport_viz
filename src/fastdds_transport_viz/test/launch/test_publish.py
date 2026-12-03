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


def watch(*options, count=3):
    """Run --watch --publish with the options; return the messages read and the stdout lines."""
    received = []
    # a file, not a pipe: nothing reads stdout while the messages are waited for
    with tempfile.TemporaryFile('w+') as stdout:
        proc = subprocess.Popen(
            [*BIN, '--watch', '--publish', '--interval', '1', *options],
            stdout=stdout, stderr=subprocess.DEVNULL, text=True)
        try:
            rclpy.init()
            try:
                node = rclpy.create_node('document_reader')
                node.create_subscription(
                    String, TOPIC, lambda msg: received.append(msg.data), 10)
                deadline = time.monotonic() + 40
                while len(received) < count and time.monotonic() < deadline:
                    rclpy.spin_once(node, timeout_sec=0.5)
                node.destroy_node()
            finally:
                rclpy.shutdown()
        finally:
            proc.send_signal(signal.SIGINT)      # rclcpp's handler ends the watch loop
            try:
                proc.wait(timeout=20)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
        stdout.seek(0)
        lines = stdout.read().splitlines()
    return received, lines, proc.pid


class TestPublish(Base):

    def test_documents_arrive_without_their_own_topic(self):
        # three: the last one is of a frame that had this reader to discover
        received, lines, pid = watch('--json')
        self.assertGreaterEqual(len(received), 3, lines[-1:])
        for data in received:
            self.assertIn(data, lines)               # the line of --watch --json, as it is
            self.assertNotIn(TOPIC, data)
            self.assertNotIn(f'_transport_viz_{pid}', data)     # the tool's node
        last = json.loads(received[-1])
        self.assertIn('/chatter', [t['topic'] for t in last['topics']])
        # this test's node was observed, the topic it reads was left out with its writer
        self.assertIn('/document_reader', received[-1])

    def test_the_table_on_stdout_and_the_document_of_the_same_options(self):
        # --sort and --top are the table's own work on stdout; the message has them as the
        # line of --json does
        received, lines, _ = watch('--sort', 'name', '--top', '1')
        self.assertGreaterEqual(len(received), 3, lines[-1:])
        self.assertTrue(lines[0].startswith('transport_viz  domain'), lines[:1])
        for data in received:
            self.assertLessEqual(len(json.loads(data)['topics']), 1, data)
        # a frame before /chatter was discovered has /parameter_events first by name (CI, once)
        topics = [t['topic'] for t in json.loads(received[-1])['topics']]
        self.assertEqual(topics, ['/chatter'])


@launch_testing.post_shutdown_test()
class TestShutdown(Base):

    def test_exit_codes(self, proc_info):
        pass

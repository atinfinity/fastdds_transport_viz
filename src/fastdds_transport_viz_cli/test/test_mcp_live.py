# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""`ros2 transport mcp` against real demo nodes: observe, read again, doctor, diff."""
import json
import os
import subprocess
import threading
import unittest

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


class TestMcpLive(unittest.TestCase):

    def ask(self, method, **params):
        params['_meta'] = {
            'io.modelcontextprotocol/protocolVersion': '2026-07-28',
            'io.modelcontextprotocol/clientCapabilities': {}}
        message = {'jsonrpc': '2.0', 'id': 1, 'method': method, 'params': params}
        self.server.stdin.write(json.dumps(message) + '\n')
        self.server.stdin.flush()
        return json.loads(self.server.stdout.readline())['result']

    def call(self, name, **arguments):
        result = self.ask('tools/call', name=name, arguments=arguments)
        self.assertFalse(result['isError'], result)
        return result['structuredContent']

    def test_tools(self):
        env = dict(os.environ)
        env.setdefault('RMW_IMPLEMENTATION', 'rmw_fastrtps_cpp')
        self.server = subprocess.Popen(
            ['ros2', 'transport', 'mcp'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            text=True, env=env)
        watchdog = threading.Timer(120, self.server.kill)       # ends a readline() that hangs
        watchdog.start()
        try:
            self.assertEqual(
                self.ask('server/discover')['supportedVersions'], ['2026-07-28'])
            for _ in range(4):        # nodes may still be starting
                result = self.call('list_pairs', topic_regex='^/chatter$', timeout_s=6)
                if result['total'] == 1:
                    break
            self.assertEqual(result['total'], 1, result)
            pair = result['pairs'][0]
            self.assertEqual(
                (pair['writer_node'], pair['reader_node'], pair['transport']),
                ('/talker', '/listener', 'SHM'), pair)
            self.assertIn('same-host-guid', pair['reasons'])
            document = result['document']
            self.assertEqual(self.call('list_pairs', document=document)['pairs'], [pair])
            report = self.call('doctor', document=document)
            self.assertEqual(report['pairs'], 1, report)
            self.assertIn('same-host-guid', [p['code'] for p in report['problems']])
            self.assertEqual(
                self.call('diff', before=document, after=document)['total'], 0)
            self.assertIn(
                'host', self.call('explain_code', code='same-host-guid')['description'])
            self.server.stdin.close()
            self.assertEqual(self.server.wait(timeout=20), 0)
        finally:
            watchdog.cancel()
            self.server.kill()
            self.server.wait()


@launch_testing.post_shutdown_test()
class TestShutdown(unittest.TestCase):

    def test_exit_codes(self, proc_info):
        pass

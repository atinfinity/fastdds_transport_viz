# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
What `transport_viz advise` prints, applied as printed (#248).

A listener without SHM is advised on; nodes started with the emitted file and shell lines then
communicate over SHM. A bounded pair over SHM without data-sharing is fine as it is.
"""
import json
import os
import signal
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(__file__))
from _common import (  # noqa: E402
    Base, description, node_action, pair_of, run_tool, transport_viz_json, udpv4_only_env)

import launch_testing  # noqa: E402

PKG = 'fastdds_transport_viz'


def generate_test_description():
    return description([
        node_action('demo_nodes_cpp', 'talker', 'talker'),
        node_action('demo_nodes_cpp', 'listener', 'listener_udp', udpv4_only_env()),
        node_action(PKG, 'bounded_pub', 'plain_pub'),
        node_action(PKG, 'bounded_sub', 'plain_sub'),
    ]), {}


def advise(*args):
    cmd = ['ros2', 'run', PKG, 'transport_viz', 'advise', '--timeout', '6', '--quiet', '0', *args]
    return run_tool(cmd, timeout=40).stdout


def actions_for(topic, code):
    for _ in range(5):
        doc = json.loads(advise('--topic', f'^{topic}$', '--json'))
        found = [a for a in doc['actions'] if code in a['codes']]
        if found:
            return found
        time.sleep(1.0)
    raise AssertionError(doc)


class TestAdvise(Base):

    def start(self, line, package, executable, name, env=None):
        """Start a node from a shell that ran `line` first, as a user would."""
        proc = subprocess.Popen(
            ['bash', '-c', f'{line}\nexec ros2 run {package} {executable} '
             f'--ros-args -r __node:={name}'],
            env={**os.environ, **(env or {})}, start_new_session=True)
        self.addCleanup(self.stop, proc)

    @staticmethod
    def stop(proc):
        try:
            os.killpg(proc.pid, signal.SIGINT)
            proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            os.killpg(proc.pid, signal.SIGKILL)
            proc.wait(timeout=10)
        except ProcessLookupError:
            proc.wait(timeout=10)

    def save(self, content):
        # the name has a space: the emitted line has to quote it
        with tempfile.NamedTemporaryFile(
                'w', prefix='ftv advise ', suffix='.xml', delete=False) as f:
            f.write(content)
        self.addCleanup(os.unlink, f.name)
        return f.name

    def wait_for_pair(self, topic, writer, reader, transport):
        doc = {}
        deadline = time.monotonic() + 60   # each wait; the ctest TIMEOUT holds them all
        while time.monotonic() < deadline:
            doc = transport_viz_json()
            try:
                _, pair = pair_of(doc, topic, reader)
            except AssertionError as e:  # noqa: PERF203
                last = e
                time.sleep(1.0)
                continue
            last = pair
            if pair['writer_node'] == writer and pair['transport'] == transport:
                return
        # what the SHM verdict rests on, for a pair that never turned (#461)
        try:
            ports = sorted(n for n in os.listdir('/dev/shm') if '_port' in n)
        except OSError as e:
            ports = repr(e)
        raise AssertionError(
            f'{transport}\nlast={last}\nshm={doc.get("shm")}\n'
            f'participants={doc.get("participants")}\nports={ports}')

    def test_the_listener_without_shm_gets_it_back(self):
        actions = actions_for('/chatter', 'reader-no-shm-locator')
        self.assertEqual(
            [(a['kind'], a['option']) for a in actions],
            [('env', 1), ('xml', 2), ('env', 2)], actions)
        for a in actions:
            self.assertEqual(a['scope']['nodes'], ['/listener_udp'], a)
        unset, xml, env = (a['content'] for a in actions)
        # the raw output is the same file
        self.assertEqual(
            advise('--topic', '^/chatter$', '--node', '^/listener_udp$', '--kind', 'xml'), xml)
        line = env.replace('<FILE>', self.save(xml))
        # UDPv4 is still set: the profile is what brings SHM back
        self.start(line, 'demo_nodes_cpp', 'listener', 'listener_xml', udpv4_only_env())
        self.wait_for_pair('/chatter', '/talker', '/listener_xml', 'SHM')
        if 'FASTDDS_BUILTIN_TRANSPORTS' in udpv4_only_env():
            # the nodes share /dev/shm here, so the commented line is one to apply
            unset = unset.splitlines()[-1]
            self.assertTrue(unset.startswith('# unset '), unset)
            self.start(unset[2:], 'demo_nodes_cpp', 'listener', 'listener_unset', udpv4_only_env())
            self.wait_for_pair('/chatter', '/talker', '/listener_unset', 'SHM')

    def test_data_sharing_is_not_advised(self):
        for _ in range(5):
            _, pair = pair_of(transport_viz_json(), '/bounded', '/plain_sub')
            if 'datasharing-disabled-writer' in pair['reasons']:
                break
            time.sleep(1.0)
        self.assertIn('datasharing-disabled-writer', pair['reasons'], pair)
        doc = json.loads(advise('--topic', '^/bounded$', '--json'))
        self.assertFalse([a for a in doc['actions'] if a['scope']['topics']], doc)
        self.assertFalse([p for p in doc['prose'] if 'datasharing' in p['code']], doc)


@launch_testing.post_shutdown_test()
class TestShutdown(Base):

    def test_exit_codes(self, proc_info):
        pass

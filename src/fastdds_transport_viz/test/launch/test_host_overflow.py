# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
A UDP subscriber that stops reading overflows its socket's receive buffer (#252).

The kernel's drops are laid to that subscriber; a listener next to it stays silent. The
counters of the machine may have any value before and during the test.
"""
import json
import os
import signal
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
from _common import Base, description, node_action  # noqa: E402

from ament_index_python.packages import get_package_prefix  # noqa: E402

UDP = {'FASTDDS_BUILTIN_TRANSPORTS': 'UDPv4'}


def ipv4_beyond_loopback():
    """Whether this network namespace has an IPv4 address outside 127.0.0.0/8."""
    with open('/proc/net/fib_trie') as f:
        lines = f.read().splitlines()
    # an own address is a leaf ("|-- 172.17.0.2") followed by its "/32 host LOCAL"
    return any('/32 host LOCAL' in line and not leaf.split()[-1].startswith('127.')
               for leaf, line in zip(lines, lines[1:]))


def generate_test_description():
    # 1 MB of datagrams every 50 ms: more than the buffer (net.core.rmem_default unless a
    # profile sets another) holds in the seconds the subscriber sleeps
    pub = node_action('fastdds_transport_viz', 'large_array_pub', 'large_array_pub', UDP,
                      arguments=['--size-kb', '1000', '--period-ms', '50'])
    sub = node_action('fastdds_transport_viz', 'large_array_sub', 'large_array_sub', UDP)
    return description([
        pub, sub, node_action('demo_nodes_cpp', 'listener', 'listener', UDP),
    ]), {'sub': sub}


class TestHostOverflow(Base):

    def observe_stopped(self, args, pid):
        """Run the tool, with the subscriber stopped once it has been discovered."""
        binary = os.path.join(get_package_prefix('fastdds_transport_viz'), 'lib',
                              'fastdds_transport_viz', 'transport_viz')
        proc = subprocess.Popen(
            [binary] + args + ['--timeout', '9', '--quiet', '0'],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        try:
            time.sleep(4)
            os.kill(pid, signal.SIGSTOP)
            out, err = proc.communicate(timeout=30)
        finally:
            os.kill(pid, signal.SIGCONT)
            if proc.poll() is None:
                proc.kill()
        return proc.returncode, out, err

    def observe_stopped_until_overflow(self, args, pid, overflowing):
        """Repeat observe_stopped until `overflowing` finds the subscriber, for up to 60 s."""
        deadline = time.monotonic() + 60   # twice per test: keep both inside the ctest TIMEOUT
        while True:
            code, out, err = self.observe_stopped(args, pid)
            try:
                found = overflowing(json.loads(out))
            except (ValueError, KeyError, TypeError):
                found = False
            if found or time.monotonic() >= deadline:
                return code, out, err
            time.sleep(3)   # the subscriber is running again; let it drain before the next try

    def test_drops_belong_to_the_stopped_subscriber(self, sub):
        if not ipv4_beyond_loopback():
            # `docker run --network none`: the tool lays no drops to a participant where there is
            # no address but the loopback one, which every namespace has
            self.skipTest('needs an IPv4 address besides the loopback one')
        time.sleep(3)
        pid = sub.process_details['pid']
        code, out, err = self.observe_stopped_until_overflow(
            ['--json'], pid,
            lambda d: any('/large_array_sub' in o['nodes'] for o in d['host']['overflows']))
        self.assertEqual(code, 0, err)
        doc = json.loads(out)
        host = doc['host']
        overflows = {n: o for o in host['overflows'] for n in o['nodes']}
        self.assertIn('/large_array_sub', overflows, host)
        self.assertIn('udp-receive-buffer-overflow', host['warnings'])
        self.assertIn('udp-receive-buffer-overflow', doc['reason_code_descriptions'])
        drop = overflows['/large_array_sub']
        self.assertGreater(drop['drops'], 0)
        self.assertGreaterEqual(host['udp']['rcvbuf_errors'], drop['drops'])
        locators = {
            (loc['kind'], loc['port']) for t in doc['topics'] for e in t['readers']
            for loc in e['unicast_locators'] if e['node'] == '/large_array_sub'}
        self.assertIn((drop['kind'], drop['port']), locators)
        self.assertNotIn('/listener', overflows)
        self.assertNotIn('/large_array_pub', overflows)

        code, out, err = self.observe_stopped_until_overflow(
            ['doctor', '--json'], pid,
            lambda d: any('/large_array_sub' in o['nodes'] for p in d['problems']
                          if p['code'] == 'udp-receive-buffer-overflow'
                          for o in p['overflows']))
        report = json.loads(out)
        problem = {p['code']: p for p in report['problems']}['udp-receive-buffer-overflow']
        self.assertIn('/large_array_sub', [n for o in problem['overflows'] for n in o['nodes']])
        self.assertGreater(problem['window_s'], 0)
        self.assertGreaterEqual(code, 1)

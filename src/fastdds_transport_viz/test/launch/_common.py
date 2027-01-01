# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""Shared helpers for the launch_testing integration tests."""
import json
import os
import signal
import subprocess
import time
import unittest

from ament_index_python.packages import get_package_share_directory
import launch
import launch_ros.actions
import launch_testing.actions


def exit_status(returncode):
    """
    Say how a process ended, naming the signal that killed it.

    `ros2 run` exits with its child's return code, which for a child killed by signal N
    is -N, so the caller sees 256 - N (245 for SIGSEGV); a direct child reports -N.
    """
    signum = -returncode if returncode < 0 else 256 - returncode if returncode > 128 else 0
    try:
        name = signal.Signals(signum).name
    except ValueError:
        return f'exit status {returncode}'
    return f'exit status {returncode}: killed by {name}'


def run_tool(cmd, timeout, env=None, tail_lines=60):
    """
    Run cmd and return the CompletedProcess; fail with its stderr if it fails.

    subprocess.run(check=True) raises CalledProcessError, whose message leaves out what
    was captured, so a crash on CI left nothing to go on (#215). This names the signal
    and shows the tail of stderr and stdout instead.
    """
    p = subprocess.run(cmd, capture_output=True, text=True, env=env, timeout=timeout)
    if p.returncode != 0:
        def tail(text):
            lines = text.splitlines()[-tail_lines:]
            return '\n'.join(lines) if lines else '(empty)'
        raise AssertionError(
            f'{" ".join(cmd)}: {exit_status(p.returncode)}\n'
            f'--- stderr (last {tail_lines} lines) ---\n{tail(p.stderr)}\n'
            f'--- stdout (last {tail_lines} lines) ---\n{tail(p.stdout)}')
    return p


def transport_viz_json(extra_args=(), timeout=6.0, env=None):
    """Run transport_viz --json and return the parsed document."""
    cmd = ['ros2', 'run', 'fastdds_transport_viz', 'transport_viz',
           '--json', '--timeout', str(timeout), '--quiet', '0', *extra_args]
    full_env = dict(os.environ)
    if env:
        full_env.update(env)
    p = run_tool(cmd, timeout=timeout + 30, env=full_env)
    try:
        return json.loads(p.stdout)
    except json.JSONDecodeError as e:
        raise AssertionError(
            f'{" ".join(cmd)}: {e}\n--- stdout ---\n{p.stdout[:2000]}\n'
            f'--- stderr ---\n{p.stderr[-2000:]}') from e


def topic(doc, name):
    for t in doc['topics']:
        if t['topic'] == name:
            return t
    raise AssertionError(f'topic {name} not found in {[t["topic"] for t in doc["topics"]]}')


def node_action(package, executable, name, env_overrides=None, arguments=None):
    env = dict(os.environ)
    if env_overrides:
        env.update(env_overrides)
    return launch_ros.actions.Node(
        package=package, executable=executable, name=name, output='screen',
        env=env, arguments=list(arguments or []))


# demo_nodes_cpp publishes std_msgs/String on Humble and Jazzy, and
# example_interfaces/String on Lyrical and Rolling
STRING_TYPES = ('std_msgs/msg/String', 'example_interfaces/msg/String')

# ROS 2 Humble ships Fast DDS 2.6: no statistics module in the binary, no
# FASTDDS_BUILTIN_TRANSPORTS before 2.6.7, no ROS_AUTOMATIC_DISCOVERY_RANGE /
# ROS_STATIC_PEERS (Iron+), and only the SHM locator of a same-host peer is visible (see
# how-it-works.md).
FASTDDS_26 = os.environ.get('ROS_DISTRO') == 'humble'
HAS_STATISTICS = not FASTDDS_26
HAS_BUILTIN_TRANSPORTS_ENV = not FASTDDS_26
HAS_DISCOVERY_RANGE = not FASTDDS_26
skip_without_statistics = unittest.skipUnless(
    HAS_STATISTICS, 'Fast DDS built without the statistics module')
skip_without_builtin_transports = unittest.skipUnless(
    HAS_BUILTIN_TRANSPORTS_ENV, 'not relied on with Fast DDS 2.6')
skip_without_discovery_range = unittest.skipUnless(
    HAS_DISCOVERY_RANGE, 'ROS_AUTOMATIC_DISCOVERY_RANGE needs ROS 2 Iron or later')
# Easy Mode (ROS2_EASY_MODE, P2P builtin transport) arrived with Fast DDS 3.2: Kilted,
# Lyrical and Rolling; Humble (2.6) and Jazzy (2.14) silently ignore the variable.
HAS_EASY_MODE = os.environ.get('ROS_DISTRO') in ('kilted', 'lyrical', 'rolling')
skip_without_easy_mode = unittest.skipUnless(
    HAS_EASY_MODE, 'ROS2_EASY_MODE needs Fast DDS >= 3.2 (ROS 2 Kilted or later)')
# rmw_fastrtps_cpp native buffers (Lyrical and Rolling): a type with an unbounded uint8[]
# field gets companion writers and readers on <topic>/_buf_cpu; rmw_fastrtps_dynamic_cpp
# creates none
RMW = os.environ.get('RMW_IMPLEMENTATION', 'rmw_fastrtps_cpp')
HAS_NATIVE_BUFFERS = (
    os.environ.get('ROS_DISTRO') in ('lyrical', 'rolling') and RMW == 'rmw_fastrtps_cpp')


def profiles_env(path):
    """
    Environment that gives a node the XML profiles file `path`.

    Fast DDS 2.x (Humble, Jazzy) reads FASTRTPS_DEFAULT_PROFILES_FILE, Fast DDS 3.x reads
    FASTDDS_DEFAULT_PROFILES_FILE, and Rolling's rmw_fastrtps stops reading the first one
    for 3.x after 9.6.2 (ros2/rmw_fastrtps#986, #329): both name the same file. The path is
    made canonical: on 3.x rmw_fastrtps loads the first variable as given and Fast DDS the
    second after realpath(), so a symlink (--symlink-install) would be parsed twice and each
    profile of the second parse logged as an XMLPARSER error.
    """
    path = os.path.realpath(path)
    return {'FASTRTPS_DEFAULT_PROFILES_FILE': path, 'FASTDDS_DEFAULT_PROFILES_FILE': path}


def udpv4_only_env():
    """Environment that makes a node's participant UDPv4-only (no SHM)."""
    if HAS_BUILTIN_TRANSPORTS_ENV:
        return {'FASTDDS_BUILTIN_TRANSPORTS': 'UDPv4'}
    return profiles_env(os.path.join(os.path.dirname(__file__), 'udpv4_only.xml'))


STATS_ENV = {
    'FASTDDS_STATISTICS': (
        'RTPS_SENT_TOPIC;RTPS_LOST_TOPIC;HISTORY_LATENCY_TOPIC;PHYSICAL_DATA_TOPIC;'
        'DATA_COUNT_TOPIC;RESENT_DATAS_TOPIC;'
        'HEARTBEAT_COUNT_TOPIC;ACKNACK_COUNT_TOPIC;NACKFRAG_COUNT_TOPIC;GAP_COUNT_TOPIC'),
    # lift the statistics writers' 10-instance resource limit (see docs/statistics.md)
    **profiles_env(os.path.join(
        get_package_share_directory('fastdds_transport_viz'), 'config', 'statistics.xml')),
}


def security_env(keystore, enclave):
    return {
        'ROS_SECURITY_KEYSTORE': keystore,
        'ROS_SECURITY_ENABLE': 'true',
        'ROS_SECURITY_STRATEGY': 'Enforce',
        'ROS_SECURITY_ENCLAVE_OVERRIDE': enclave,
    }


def create_keystore(path, *enclaves):
    run_tool(['ros2', 'security', 'create_keystore', path], timeout=30)
    for enclave in enclaves:   # the permissions are for the domain in ROS_DOMAIN_ID
        run_tool(['ros2', 'security', 'create_enclave', path, enclave], timeout=30)


def allow_statistics(path, *enclaves):
    """Add the statistics topics to the permissions of the enclaves, as docs/statistics.md says."""
    for enclave in enclaves:
        permissions = os.path.join(path, 'enclaves', enclave.lstrip('/'), 'permissions')
        with open(permissions + '.xml') as f:
            xml = f.read()
        rule = '<topic>ros_discovery_info</topic>'
        assert xml.count(rule) == 2, xml   # publish and subscribe
        with open(permissions + '.xml', 'w') as f:
            f.write(xml.replace(rule, rule + '<topic>_fastdds_statistics_*</topic>'))
        subprocess.run(
            ['openssl', 'smime', '-sign', '-text', '-in', permissions + '.xml',
             '-out', permissions + '.p7s',
             '-signer', os.path.join(path, 'public', 'permissions_ca.cert.pem'),
             '-inkey', os.path.join(path, 'private', 'permissions_ca.key.pem')],
            check=True, capture_output=True, timeout=30)


def pair_of(doc, name, reader_node=None):
    """Return the single pair of topic `name` (or the one whose reader is `reader_node`)."""
    t = topic(doc, name)
    pairs = [p for p in t['pairs'] if reader_node is None or p['reader_node'] == reader_node]
    assert len(pairs) == 1, t
    return t, pairs[0]


def description(nodes):
    return launch.LaunchDescription([
        *nodes,
        # give discovery a head start before the test runs
        launch.actions.TimerAction(period=2.0, actions=[launch_testing.actions.ReadyToTest()]),
    ])


class Base(unittest.TestCase):

    def wait_for_topic(self, name, attempts=5):
        last = None
        for _ in range(attempts):
            doc = transport_viz_json()
            try:
                return doc, topic(doc, name)
            except AssertionError as e:  # noqa: PERF203
                last = e
                time.sleep(1.0)
        raise last

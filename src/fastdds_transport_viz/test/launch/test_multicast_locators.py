# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Multicast locator endpoints, and a profiles file given to the tool.

Endpoints announcing a multicast locator (defaultMulticastLocatorList in the nodes'
profile): it is reported in multicast_locators and the verdict is unchanged. On Fast DDS
3.x the tool applies the default participant profile of FASTRTPS_DEFAULT_PROFILES_FILE as
rmw_fastrtps does on Kilted and Lyrical (#327); rmw_fastrtps_cpp 9.6.3 and later stop
reading that variable (ros2/rmw_fastrtps#986), and so does the tool there (#329).
"""
import json
import os
import re
import sys
import tempfile

sys.path.insert(0, os.path.dirname(__file__))
from _common import (  # noqa: E402
    Base, description, node_action, pair_of, profiles_env, run_tool, transport_viz_json)

from ament_index_python.packages import get_package_share_directory  # noqa: E402
import launch_testing  # noqa: E402

ENV = profiles_env(os.path.join(os.path.dirname(__file__), 'multicast_user.xml'))


def installed_rmw_fastrtps_version():
    """Return (major, minor, patch) of the installed rmw_fastrtps_cpp, or None."""
    try:
        with open(os.path.join(
                get_package_share_directory('rmw_fastrtps_cpp'), 'package.xml')) as f:
            m = re.search(r'<version(\s[^>]*)?>\s*(\d+)\.(\d+)\.(\d+)\s*</version>', f.read())
    except (LookupError, OSError):   # not installed (PackageNotFoundError), no index
        return None
    return tuple(int(x) for x in m.groups()[1:]) if m else None


FASTDDS_3 = os.environ.get('ROS_DISTRO') not in ('humble', 'jazzy')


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
        rmw = installed_rmw_fastrtps_version()
        if FASTDDS_3 and rmw is not None and rmw >= (9, 6, 3):
            self.skipTest(f'rmw_fastrtps_cpp {rmw} ignores FASTRTPS_DEFAULT_PROFILES_FILE (#329)')
        self.wait_for_topic('/chatter')
        doc = transport_viz_json(env={'FASTRTPS_DEFAULT_PROFILES_FILE': os.path.join(
            os.path.dirname(__file__), 'other_processes_ignored.xml')})
        self.assertEqual([t['topic'] for t in doc['topics']], [], doc['topics'])

    def test_tool_skips_fastrtps_profile_with_rmw_9_6_3(self):
        # rmw_fastrtps_cpp 9.6.3 and later ignore the variable on Fast DDS 3.x
        # (ros2/rmw_fastrtps#986), and so does the tool (#329): a prefix in front of
        # AMENT_PREFIX_PATH whose rmw_fastrtps_cpp says 9.6.3 makes the tool skip the profile
        # that would hide every node, and warn
        if not FASTDDS_3:
            self.skipTest('Fast DDS 2.x reads FASTRTPS_DEFAULT_PROFILES_FILE itself')
        self.wait_for_topic('/chatter')
        with tempfile.TemporaryDirectory() as prefix:
            index = os.path.join(prefix, 'share', 'ament_index', 'resource_index', 'packages')
            share = os.path.join(prefix, 'share', 'rmw_fastrtps_cpp')
            os.makedirs(index)
            os.makedirs(share)
            open(os.path.join(index, 'rmw_fastrtps_cpp'), 'w').close()
            with open(os.path.join(share, 'package.xml'), 'w') as f:
                f.write('<?xml version="1.0"?>\n<package format="3">\n'
                        '  <name>rmw_fastrtps_cpp</name>\n  <version>9.6.3</version>\n'
                        '</package>\n')
            env = dict(os.environ)
            env['AMENT_PREFIX_PATH'] = os.pathsep.join(
                d for d in (prefix, os.environ.get('AMENT_PREFIX_PATH', '')) if d)
            env['FASTRTPS_DEFAULT_PROFILES_FILE'] = os.path.join(
                os.path.dirname(__file__), 'other_processes_ignored.xml')
            cmd = ['ros2', 'run', 'fastdds_transport_viz', 'transport_viz',
                   '--json', '--timeout', '6.0', '--quiet', '0']
            proc = run_tool(cmd, timeout=36, env=env)
        self.assertIn(
            'warning: FASTRTPS_DEFAULT_PROFILES_FILE is set, but rmw_fastrtps_cpp 9.6.3 '
            'ignores it (ros2/rmw_fastrtps#986); transport_viz ignores it too. '
            'Use FASTDDS_DEFAULT_PROFILES_FILE.', proc.stderr)
        self.assertNotIn('is used for participant configuration', proc.stderr)
        doc = json.loads(proc.stdout)
        self.assertIn('/chatter', [t['topic'] for t in doc['topics']], proc.stderr[-2000:])


@launch_testing.post_shutdown_test()
class TestShutdown(Base):

    def test_exit_codes(self, proc_info):
        pass

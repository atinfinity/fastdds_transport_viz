# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
import argparse

from fastdds_transport_viz_cli.bag import DEFAULT_TOPIC
from fastdds_transport_viz_cli.bag import NS
from fastdds_transport_viz_cli.bag import run
from fastdds_transport_viz_cli.verb import VerbExtension


def seconds(value):
    """Return a number of seconds in ns."""
    try:
        return round(float(value) * NS)
    except (ValueError, OverflowError):     # nan and inf as well
        raise argparse.ArgumentTypeError(f'not a number of seconds: {value}')


class BagVerb(VerbExtension):
    """Write a recording of --watch --json into a rosbag2 bag."""

    def add_arguments(self, parser, cli_name):
        parser.add_argument(
            'recording', metavar='RECORDING',
            help='JSON Lines of --watch --json, e.g. of transport_viz_web --record; - for stdin')
        parser.add_argument(
            '-o', '--output', metavar='BAG_DIR', required=True,
            help='the directory of the bag, which must not exist')
        parser.add_argument(
            '--topic', metavar='NAME', default=DEFAULT_TOPIC,
            help='the topic of the documents, std_msgs/msg/String (default: %(default)s)')
        parser.add_argument(
            '--storage', metavar='ID', default='',
            help='mcap or sqlite3 (default: the default of rosbag2)')
        parser.add_argument(
            '--storage-preset-profile', metavar='NAME', default='',
            help='of the storage, e.g. zstd_fast of mcap to compress')
        parser.add_argument(
            '--time-offset', metavar='SECONDS', type=seconds, default=0,
            help='added to the time of every document, e.g. for a bag of another clock '
                 '(default: 0)')
        parser.add_argument(
            '--changes-only', action='store_true',
            help='write a document only if a pair was added, changed or removed since the '
                 'document written before it, as --watch marks them (+, ~, -); the first is '
                 'always written')
        parser.add_argument(
            '--numeric', action='store_true',
            help='also write numbers that a tool can plot, one of every document on each of '
                 'the topics beside --topic: pairs/total, pairs/<transport> (shm, data_sharing, '
                 'udpv4, udpv6, tcpv4, tcpv6, none) and warnings, the pairs with a warning '
                 '(std_msgs/msg/UInt32), and of a recording with --stats delivered_per_s and '
                 'bytes, of all pairs (std_msgs/msg/Float64)')

    def main(self, *, args):
        return run(
            args.recording, args.output, args.topic, args.storage,
            args.storage_preset_profile, args.time_offset, args.changes_only, args.numeric)

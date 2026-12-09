# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
from fastdds_transport_viz_cli.bag import DEFAULT_TOPIC
from fastdds_transport_viz_cli.unbag import run
from fastdds_transport_viz_cli.verb import VerbExtension


class UnbagVerb(VerbExtension):
    """Write the documents of a rosbag2 bag back as a recording of --watch --json."""

    def add_arguments(self, parser, cli_name):
        parser.add_argument(
            'bag', metavar='BAG',
            help='the bag, e.g. of ros2 transport bag: its directory, or a file of it')
        parser.add_argument(
            '-o', '--output', metavar='RECORDING', required=True,
            help='the JSON Lines file to write, which must not exist, for the web viewer to '
                 'replay; - for stdout')
        parser.add_argument(
            '--topic', metavar='NAME', default=DEFAULT_TOPIC,
            help='the topic of the documents, std_msgs/msg/String (default: %(default)s)')

    def main(self, *, args):
        return run(args.bag, args.output, args.topic)

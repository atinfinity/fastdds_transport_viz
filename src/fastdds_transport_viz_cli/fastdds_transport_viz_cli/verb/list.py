# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
import sys

from fastdds_transport_viz_cli.api import add_list_arguments
from fastdds_transport_viz_cli.api import exec_binary
from fastdds_transport_viz_cli.api import list_argv
from fastdds_transport_viz_cli.api import rmw_error
from fastdds_transport_viz_cli.verb import VerbExtension


class ListVerb(VerbExtension):
    """Show the transport of every topic (runs transport_viz)."""

    def add_arguments(self, parser, cli_name):
        add_list_arguments(parser)
        parser.add_argument(
            'topic_names', nargs='*', metavar='TOPIC',
            help='show only the topics with exactly these names (a missing leading / is added); '
                 'not to be combined with --topic. Services and actions need --all --topic REGEX')

    def main(self, *, args):
        names = getattr(args, 'topic_names', None) or []
        error = None
        if names and args.topic is not None:
            error = 'give topic names or --topic REGEX, not both'
        elif any(not n or n == '/' for n in names):
            error = 'a topic name must not be empty'
        if error:
            print(f'ros2 transport list: error: {error}', file=sys.stderr)
            return 2
        message = rmw_error()
        if message:
            print(message, file=sys.stderr)
            return 1
        return exec_binary(list_argv(args))

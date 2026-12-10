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

    def main(self, *, args):
        message = rmw_error()
        if message:
            print(message, file=sys.stderr)
            return 1
        return exec_binary(list_argv(args))

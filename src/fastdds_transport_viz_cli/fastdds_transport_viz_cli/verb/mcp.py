# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
from importlib.metadata import PackageNotFoundError
from importlib.metadata import version
import os
import sys

from fastdds_transport_viz_cli.mcp_server import serve
from fastdds_transport_viz_cli.verb import VerbExtension


class McpVerb(VerbExtension):
    """Serve list, doctor, codes and diff to an MCP client over stdin and stdout."""

    def add_arguments(self, parser, cli_name):
        parser.add_argument(
            '--allow-dir', metavar='DIR', action='append', default=[],
            help='a directory whose --json documents the client may name, may be repeated '
                 '(default: only the documents the server saved itself)')

    def main(self, *, args):
        for directory in args.allow_dir:
            if not os.path.isdir(directory):
                print(f'ros2 transport mcp: --allow-dir {directory}: no such directory',
                      file=sys.stderr)
                return 2
        try:
            package_version = version('fastdds_transport_viz_cli')
        except PackageNotFoundError:
            package_version = 'unknown'
        return serve(args.allow_dir, package_version)

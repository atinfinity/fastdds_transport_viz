# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
import argparse
import re

from fastdds_transport_viz_cli.graph import DEFAULT_MAX_EDGES
from fastdds_transport_viz_cli.graph import FORMATS
from fastdds_transport_viz_cli.graph import run
from fastdds_transport_viz_cli.verb import VerbExtension


def regex(value):
    """Return a compiled regular expression."""
    try:
        return re.compile(value)
    except re.error as error:
        raise argparse.ArgumentTypeError(f'not a regular expression: {value}: {error}')


def count(value):
    """Return a number of edges, 0 or more."""
    try:
        number = int(value)
    except ValueError:
        number = -1
    if number < 0:
        raise argparse.ArgumentTypeError(f'not a number of edges: {value}')
    return number


class GraphVerb(VerbExtension):
    """Draw a document of --json as a graph in Mermaid or DOT."""

    def add_arguments(self, parser, cli_name):
        parser.add_argument(
            'document', metavar='DOCUMENT.json',
            help='a document of --json, e.g. of ros2 transport list --json; - for stdin')
        parser.add_argument(
            '--format', choices=FORMATS, default=FORMATS[0],
            help='mermaid, which GitHub renders, or dot of Graphviz (default: %(default)s)')
        parser.add_argument(
            '--topic', metavar='REGEX', type=regex,
            help='only the pairs of topics whose name matches')
        parser.add_argument(
            '--node', metavar='REGEX', type=regex,
            help='only the pairs whose writer or reader is of a node whose name matches')
        parser.add_argument(
            '--max-edges', metavar='N', type=count,
            help='no graph of more edges; 0 for no limit (default: '
                 f"{DEFAULT_MAX_EDGES['mermaid']} for mermaid, no limit for dot)")

    def main(self, *, args):
        return run(args.document, args.format, args.topic, args.node, args.max_edges)

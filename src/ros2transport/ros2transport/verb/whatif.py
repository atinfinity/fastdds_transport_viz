# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
import os
import sys

from ros2transport.api import add_whatif_arguments
from ros2transport.api import exec_binary
from ros2transport.api import whatif_argv
from ros2transport.verb import VerbExtension


class WhatIfVerb(VerbExtension):
    """Predict what a setting would change in a --json document (transport_viz whatif)."""

    def add_arguments(self, parser, cli_name):
        add_whatif_arguments(parser)

    def main(self, *, args):
        # As diff: no DDS participant is involved, and a missing file is reported here.
        if args.document != '-' and not os.path.isfile(args.document):
            print(f'ros2 transport whatif: no such file: {args.document}', file=sys.stderr)
            return 2
        return exec_binary(whatif_argv(args))

# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
import sys

from ros2transport.api import add_advise_arguments
from ros2transport.api import advise_argv
from ros2transport.api import exec_binary
from ros2transport.api import rmw_error
from ros2transport.verb import VerbExtension


class AdviseVerb(VerbExtension):
    """Print configuration that applies the remedies (transport_viz advise)."""

    def add_arguments(self, parser, cli_name):
        add_advise_arguments(parser)

    def main(self, *, args):
        # As in check: 3 is a failure to run, and a saved document needs no DDS participant.
        if args.document is None:
            message = rmw_error()
            if message:
                print(message, file=sys.stderr)
                return 3
        exec_binary(advise_argv(args))
        return 3      # only reached when the binary could not be run

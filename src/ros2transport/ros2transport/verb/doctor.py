# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
import sys

from ros2transport.api import add_doctor_arguments
from ros2transport.api import doctor_argv
from ros2transport.api import exec_binary
from ros2transport.api import rmw_error
from ros2transport.verb import VerbExtension


class DoctorVerb(VerbExtension):
    """Report the problems found, grouped by code with severity (transport_viz doctor)."""

    def add_arguments(self, parser, cli_name):
        add_doctor_arguments(parser)

    def main(self, *, args):
        # Exit status 0 / 1 / 2 is the report's verdict, so a failure to run is 3. A saved
        # document needs no DDS participant, so the RMW only matters when observing.
        if args.document is None:
            message = rmw_error()
            if message:
                print(message, file=sys.stderr)
                return 3
        exec_binary(doctor_argv(args))
        return 3      # only reached when the binary could not be run

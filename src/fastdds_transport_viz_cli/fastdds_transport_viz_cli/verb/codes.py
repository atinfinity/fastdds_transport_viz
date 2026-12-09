# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
from fastdds_transport_viz_cli.api import exec_binary
from fastdds_transport_viz_cli.verb import VerbExtension


class CodesVerb(VerbExtension):
    """List all reason codes with descriptions and remedies (transport_viz --list-codes)."""

    def main(self, *, args):
        return exec_binary(['--list-codes'])

# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""`ros2 run rqt_transport_viz rqt_transport_viz`: the plugin in a window of its own."""
import sys

from rqt_gui.main import Main

PLUGIN = 'rqt_transport_viz.plugin.TransportPlugin'


def main():
    """Run rqt with only this plugin."""
    sys.exit(Main().main(sys.argv, standalone=PLUGIN))

# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""The rqt plugin: the widget, its settings and its end."""
from python_qt_binding.QtCore import QTimer
from rqt_fastdds_transport_viz.widget import TransportWidget
from rqt_gui_py.plugin import Plugin


class TransportPlugin(Plugin):
    """Which Fast DDS transport each writer -> reader pair uses."""

    def __init__(self, context):
        super().__init__(context)
        self.setObjectName('TransportPlugin')
        self._widget = TransportWidget()
        if context.serial_number() > 1:
            self._widget.setWindowTitle(
                f'{self._widget.windowTitle()} ({context.serial_number()})')
        context.add_widget(self._widget)
        # rqt restores the settings after the constructor: start with them, not before
        self._start = QTimer(self)
        self._start.setSingleShot(True)
        self._start.timeout.connect(self._widget.start)
        self._start.start(0)

    def shutdown_plugin(self):
        """End the observation."""
        self._start.stop()
        self._widget.shutdown()

    def save_settings(self, plugin_settings, instance_settings):
        """Save the controls."""
        self._widget.save(instance_settings)

    def restore_settings(self, plugin_settings, instance_settings):
        """Restore the controls."""
        self._widget.restore(instance_settings)

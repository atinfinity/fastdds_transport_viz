# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""What the tests with Qt share: the application, waiting."""
import os
import sys
import time

os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')

from python_qt_binding.QtWidgets import QApplication  # noqa: E402

APP = QApplication.instance() or QApplication(sys.argv[:1])


def wait_until(condition, timeout=10):
    """Run the event loop until ``condition()``."""
    end = time.monotonic() + timeout
    while not condition():
        assert time.monotonic() < end, 'timed out'
        APP.processEvents()
        time.sleep(0.005)


def gone(pid):
    """Return whether a process has ended and was reaped."""
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return True
    return False

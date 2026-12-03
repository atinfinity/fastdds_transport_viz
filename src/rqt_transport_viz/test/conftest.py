# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Leave the tests that need Qt out where there is none.

Not by importorskip() in those files: launch_testing's pytest plugin imports every module
while its directory is collected, and a skip there skips the whole directory. Not by
collect_ignore: the one of Lyrical overrides it.
"""
import importlib.util
import os

import pytest

HAS_QT = all(importlib.util.find_spec(m) for m in ('python_qt_binding', 'rqt_gui_py'))
# FTV_REQUIRE_QT=1 makes a missing Qt a failure: the files fail to import it
LEFT_OUT = [] if HAS_QT or os.environ.get('FTV_REQUIRE_QT') == '1' else [
    'test_runner.py', 'test_stream.py', 'test_widget.py']

if int(pytest.__version__.split('.')[0]) >= 7:
    @pytest.hookimpl(tryfirst=True)
    def pytest_ignore_collect(collection_path):
        """Ignore the files of LEFT_OUT."""
        return True if collection_path.name in LEFT_OUT else None
else:
    @pytest.hookimpl(tryfirst=True)
    def pytest_ignore_collect(path):
        """Ignore the files of LEFT_OUT."""
        return True if path.basename in LEFT_OUT else None


@pytest.fixture
def without_qt():
    """Return the names of the test files left out."""
    return LEFT_OUT

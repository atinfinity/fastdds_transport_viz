# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""The plugin that rqt is told of exists; needs no Qt."""
import ast
import pathlib
import xml.etree.ElementTree as ElementTree

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]


def constant(path, name):
    for node in ast.parse(path.read_text()).body:
        if isinstance(node, ast.Assign) and node.targets[0].id == name:
            return ast.literal_eval(node.value)


def test_the_class_exists():
    (plugin,) = ElementTree.parse(ROOT / 'plugin.xml').getroot().findall('class')
    module, name = plugin.get('type').rsplit('.', 1)
    source = ROOT.joinpath(*module.split('.')).with_suffix('.py')
    classes = [n for n in ast.parse(source.read_text()).body if isinstance(n, ast.ClassDef)]
    assert [c.name for c in classes] == [name]
    assert plugin.get('base_class_type') == 'rqt_gui_py::Plugin'
    assert constant(ROOT / 'rqt_fastdds_transport_viz' / 'main.py', 'PLUGIN') == plugin.get('type')


def test_the_package_exports_it():
    package = ElementTree.parse(ROOT / 'package.xml').getroot()
    assert package.find('export/rqt_gui').get('plugin') == '${prefix}/plugin.xml'
    assert "'plugin.xml'" in (ROOT / 'setup.py').read_text()


def test_one_version():
    version = ElementTree.parse(ROOT / 'package.xml').getroot().findtext('version')
    assert f"version='{version}'" in (ROOT / 'setup.py').read_text()


def test_the_tests_with_qt_are_run(without_qt):
    if without_qt:
        pytest.skip(f'no Qt here: {", ".join(without_qt)} not run')

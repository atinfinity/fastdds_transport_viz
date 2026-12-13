#!/usr/bin/env python3
# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""Render the rqt panel with a saved --json document into a PNG, without a display.

    rqt_screenshot.py [document.json] [output.png] [--tab details|doctor] [--size WxH] [--open]

By default web/sample/sample.json into docs/images/rqt-panel.png, with the Doctor tab. Nothing
is observed: the panel is given the document as its child would print it, and the report is
the one of the installed `transport_viz doctor`. With --open the panel opens the file itself, as
its source, which may then be a recording. Run it in the `gui` container, after a build
of the workspace (docs/development.md); Qt renders offscreen.
"""
import argparse
import json
import os
import pathlib
import sys
import time

os.environ.setdefault('QT_QPA_PLATFORM', 'offscreen')

from python_qt_binding.QtCore import QObject  # noqa: E402
from python_qt_binding.QtCore import Signal  # noqa: E402
from python_qt_binding.QtWidgets import QApplication  # noqa: E402
from rqt_fastdds_transport_viz.widget import TransportWidget  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parents[1]


class NoChild(QObject):
    """A runner that observes nothing."""

    documents = Signal(list, int)
    stopped = Signal(str)
    running = False

    def start(self, argv):
        self.running = True

    def stop(self):
        self.running = False


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('document', nargs='?', default=ROOT / 'web' / 'sample' / 'sample.json')
    parser.add_argument('output', nargs='?', default=ROOT / 'docs' / 'images' / 'rqt-panel.png')
    parser.add_argument('--tab', choices=('details', 'doctor'), default='doctor')
    parser.add_argument('--size', default='1280x720')
    parser.add_argument('--open', action='store_true', help='as the source of the panel')
    args = parser.parse_args()
    width, height = (int(n) for n in args.size.split('x'))
    document = {} if args.open else json.loads(pathlib.Path(args.document).read_text())

    app = QApplication(sys.argv[:1])
    app.setStyle('Fusion')              # the same picture with Qt 5 and Qt 6
    runner = NoChild()
    panel = TransportWidget(runner=runner)
    panel.resize(width, height)
    panel.stats.setChecked(document.get('stats', {}).get('enabled') is True)
    panel.show()
    panel.tree.setFocus()               # no cursor in the picture
    if args.open:
        panel.source.setText(str(args.document))
    panel.start()
    if args.tab == 'doctor':
        panel.tabs.setCurrentWidget(panel.doctor)
    if not args.open:
        runner.documents.emit([document], 0)
    end = time.monotonic() + 30
    while args.tab == 'doctor' and not panel.report_status.text():
        if time.monotonic() > end:
            sys.exit('no report of transport_viz doctor after 30 s')
        app.processEvents()
        time.sleep(0.01)
    app.processEvents()
    if not panel.grab().save(str(args.output)):
        sys.exit(f'cannot write {args.output}')
    print(f'{args.output}: {panel.report_status.text() or panel.status.text()}')
    panel.close()


if __name__ == '__main__':
    main()

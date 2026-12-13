# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""The panel: the controls, the tree of topics and pairs, the details, the report."""
from python_qt_binding.QtCore import QByteArray
from python_qt_binding.QtCore import Qt
from python_qt_binding.QtGui import QBrush
from python_qt_binding.QtGui import QColor
from python_qt_binding.QtGui import QFontDatabase
from python_qt_binding.QtGui import QPalette
from python_qt_binding.QtWidgets import QAbstractItemView
from python_qt_binding.QtWidgets import QCheckBox
from python_qt_binding.QtWidgets import QFileDialog
from python_qt_binding.QtWidgets import QHBoxLayout
from python_qt_binding.QtWidgets import QLabel
from python_qt_binding.QtWidgets import QLineEdit
from python_qt_binding.QtWidgets import QPlainTextEdit
from python_qt_binding.QtWidgets import QPushButton
from python_qt_binding.QtWidgets import QSpinBox
from python_qt_binding.QtWidgets import QSplitter
from python_qt_binding.QtWidgets import QTabWidget
from python_qt_binding.QtWidgets import QTreeWidget
from python_qt_binding.QtWidgets import QTreeWidgetItem
from python_qt_binding.QtWidgets import QVBoxLayout
from python_qt_binding.QtWidgets import QWidget

from rqt_fastdds_transport_viz.model import HOLD
from rqt_fastdds_transport_viz.model import MAX_LONG
from rqt_fastdds_transport_viz.model import Model
from rqt_fastdds_transport_viz.model import report
from rqt_fastdds_transport_viz.model import text
from rqt_fastdds_transport_viz.runner import arguments
from rqt_fastdds_transport_viz.runner import Doctor
from rqt_fastdds_transport_viz.runner import Runner
from rqt_fastdds_transport_viz.source import events_url
from rqt_fastdds_transport_viz.source import frame
from rqt_fastdds_transport_viz.source import is_url
from rqt_fastdds_transport_viz.source import load
from rqt_fastdds_transport_viz.source import shown
from rqt_fastdds_transport_viz.stream import Stream

COLUMNS = ('Name', 'Transport', 'Confidence', 'Measured', 'Latency', 'Hz', 'Codes', 'Change')
WIDTHS = (340, 110, 100, 100, 80, 60, 260)
REPORT_COLUMNS = ('Severity', 'Code', 'Pairs', 'Topics')
REPORT_WIDTHS = (80, 300, 60)
DETAIL = Qt.ItemDataRole.UserRole
KEY = Qt.ItemDataRole.UserRole
PROBLEM_COLOR = QColor(255, 200, 100, 70)       # readable on a light and a dark theme
DEFAULT_DOMAIN = -1


def _label(words):
    label = QLabel(words)
    label.setTextFormat(Qt.TextFormat.PlainText)
    return label


def _is_true(value, default):
    """Return a saved bool: a settings file may hold 'true' for True."""
    return default if value is None else str(value).lower() in ('true', '1')


def _int(value, default):
    try:
        return int(value)
    except (TypeError, ValueError):
        return default


class TransportWidget(QWidget):
    """
    Show the documents of a running transport_viz, of a file or of a transport_viz_web.

    Strings of a document are only ever plain text: cells, a plain text edit and labels of the
    plain text format. No tooltip carries one, because a tooltip takes markup.
    """

    def __init__(self, parent=None, runner=None, doctor=None, stream=None):
        super().__init__(parent)
        self.setObjectName('TransportWidget')
        self.setWindowTitle('Fast DDS Transports')
        self._model = Model()
        self._runner = runner or Runner(self)
        self._doctor = doctor or Doctor(self)
        self._stream = stream or Stream(self)
        self._source = ''       # what was started: '' for a child, a file or the URL of the events
        self._state = ''        # of the connection to a stream
        self._recording = None  # of a file
        self._asked = False     # for the report on the latest document
        self._code = None       # of the selected row of the report
        self._wanted = None     # the source and the arguments, to tell what a restart would change
        self._why = ''          # why there is no child
        self._bad = 0
        self._unexpected = False
        self._key = None        # of the selected row
        self._collapsed = set()
        self._drawing = False

        self.domain = QSpinBox()
        self.domain.setRange(DEFAULT_DOMAIN, 232)
        self.domain.setValue(DEFAULT_DOMAIN)
        self.domain.setSpecialValueText('default')
        self.domain.setToolTip('The DDS domain; default: ROS_DOMAIN_ID, or 0')
        self.interval = QSpinBox()
        self.interval.setRange(1, 60)
        self.interval.setValue(2)
        self.interval.setSuffix(' s')
        self.stats = QCheckBox('Stats')
        self.stats.setToolTip('Also measure (--stats); the nodes need FASTDDS_STATISTICS')
        self.every = QCheckBox('All')
        self.every.setToolTip('Also services, actions and other DDS topics (--all)')
        self.source = QLineEdit()
        self.source.setPlaceholderText(
            'Empty: the nodes of this host. Or a file, a --json document or a recording. '
            'Or the http(s):// URL of a transport_viz_web')
        self.browse = QPushButton('Open…')
        self.browse.setToolTip('A --json document, or a recording (JSON Lines)')
        self.frame = QSpinBox()
        self.frame.setPrefix('Frame ')
        self.frame.setToolTip('The document of the recording')
        self.frame.setVisible(False)
        self.start_button = QPushButton('Start')
        self.stop_button = QPushButton('Stop')
        self.filter = QLineEdit()
        self.filter.setPlaceholderText('Filter: a regular expression on topics and nodes')
        self.problems = QCheckBox('Problems only')

        self.tree = QTreeWidget()
        self.tree.setColumnCount(len(COLUMNS))
        self.tree.setHeaderLabels(COLUMNS)
        self.tree.setUniformRowHeights(True)
        self.tree.setSelectionMode(QAbstractItemView.SelectionMode.SingleSelection)
        self.tree.setEditTriggers(QAbstractItemView.EditTrigger.NoEditTriggers)
        for i, width in enumerate(WIDTHS):
            self.tree.setColumnWidth(i, width)
        self.details = QPlainTextEdit()
        self.details.setReadOnly(True)
        self.details.setFont(
            QFontDatabase.systemFont(QFontDatabase.SystemFont.FixedFont))
        self.report_tree = QTreeWidget()
        self.report_tree.setColumnCount(len(REPORT_COLUMNS))
        self.report_tree.setHeaderLabels(REPORT_COLUMNS)
        self.report_tree.setRootIsDecorated(False)
        self.report_tree.setUniformRowHeights(True)
        self.report_tree.setSelectionMode(QAbstractItemView.SelectionMode.SingleSelection)
        self.report_tree.setEditTriggers(QAbstractItemView.EditTrigger.NoEditTriggers)
        for i, width in enumerate(REPORT_WIDTHS):
            self.report_tree.setColumnWidth(i, width)
        self.report_details = QPlainTextEdit()
        self.report_details.setReadOnly(True)
        self.report_details.setFont(self.details.font())
        self.report_splitter = QSplitter(Qt.Orientation.Horizontal)
        self.report_splitter.addWidget(self.report_tree)
        self.report_splitter.addWidget(self.report_details)
        self.report_splitter.setStretchFactor(0, 1)
        self.report_splitter.setStretchFactor(1, 1)
        self.report_status = _label('')
        self.report_status.setWordWrap(True)
        self.doctor = QWidget()
        page = QVBoxLayout(self.doctor)
        page.setContentsMargins(0, 0, 0, 0)
        page.addWidget(self.report_status)
        page.addWidget(self.report_splitter, 1)
        self.tabs = QTabWidget()
        self.tabs.addTab(self.details, 'Details')
        self.tabs.addTab(self.doctor, 'Doctor')
        self.splitter = QSplitter(Qt.Orientation.Vertical)
        self.splitter.addWidget(self.tree)
        self.splitter.addWidget(self.tabs)
        self.splitter.setStretchFactor(0, 1)
        self.splitter.setStretchFactor(1, 1)
        self.status = _label('')
        self.status.setWordWrap(True)

        controls = QHBoxLayout()
        for w in (_label('Domain'), self.domain, _label('Every'), self.interval, self.stats,
                  self.every, self.start_button, self.stop_button, self.filter, self.problems):
            controls.addWidget(w)
        controls.setStretchFactor(self.filter, 1)
        sources = QHBoxLayout()
        for w in (_label('Source'), self.source, self.browse, self.frame):
            sources.addWidget(w)
        layout = QVBoxLayout(self)
        layout.addLayout(sources)
        layout.addLayout(controls)
        layout.addWidget(self.splitter, 1)
        layout.addWidget(self.status)

        self._runner.documents.connect(self._documents)
        self._runner.stopped.connect(self._stopped)
        self._stream.documents.connect(self._documents)
        self._stream.stopped.connect(self._stopped)
        self._stream.state.connect(self._stated)
        self._doctor.reported.connect(self._reported)
        self.source.textChanged.connect(lambda _: self._buttons())
        self.source.returnPressed.connect(lambda: self.start())
        self.browse.clicked.connect(lambda: self._browse())
        self.frame.valueChanged.connect(lambda _: self._show_frame())
        self.tabs.currentChanged.connect(lambda _: self._ask())
        self.report_tree.currentItemChanged.connect(self._select_code)
        self.start_button.clicked.connect(lambda: self.start())
        self.stop_button.clicked.connect(lambda: self.stop())
        self.domain.valueChanged.connect(lambda _: self._buttons())
        self.interval.valueChanged.connect(lambda _: self._buttons())
        self.stats.toggled.connect(lambda _: self._buttons())
        self.every.toggled.connect(lambda _: self._buttons())
        self.filter.textChanged.connect(lambda _: self._draw())
        self.problems.toggled.connect(lambda _: self._draw())
        self.tree.currentItemChanged.connect(self._select)
        self.tree.itemCollapsed.connect(self._collapse)
        self.tree.itemExpanded.connect(self._expand)
        self._buttons()

    # ---- the source ----

    def arguments(self):
        """Return the arguments of transport_viz for the controls."""
        domain = self.domain.value()
        return arguments(
            None if domain == DEFAULT_DOMAIN else domain, self.stats.isChecked(),
            self.every.isChecked(), self.interval.value())

    def _want(self):
        """Return the source of the controls, and the arguments of a child."""
        location = self.source.text().strip()
        return (location, None) if location else ('', self.arguments())

    @property
    def running(self):
        """Return whether there is a child or a stream."""
        return self._runner.running or self._stream.running

    def start(self):
        """Show the source of the controls as they are, from the start."""
        self._model = Model()
        self._why = ''
        self._state = ''
        self._bad = 0
        self._unexpected = False
        self._recording = None
        self._wanted = self._want()
        location, argv = self._wanted
        self._doctor.stop()
        self._asked = False
        self._reported(None, '')
        self.frame.setVisible(False)
        self._stream.stop()
        if location and self._runner.running:
            self._runner.stop()
        self._draw()
        if not location:
            self._source = ''
            self._runner.start(argv)
        elif is_url(location):
            self._source = events_url(location)
            self._stream.start(self._source)
        else:
            self._source = location
            self._open(location)
        self._buttons()
        self._say()

    def stop(self):
        """End the observation or the stream; what it showed stays."""
        if self.running:
            if self._runner.running:
                self._runner.stop()
            self._stream.stop()
            self._stopped('stopped')

    def shutdown(self):
        """End the observation for good."""
        self._runner.stop()
        self._stream.stop()
        self._doctor.stop()

    def closeEvent(self, event):  # noqa: N802
        """End the observation with the window."""
        self.shutdown()
        super().closeEvent(event)

    def _documents(self, documents, bad):
        self._bad += bad
        for document in documents:
            try:
                self._model.apply(document)
                self._unexpected = False
                self._asked = False
            except ValueError:
                self._unexpected = True
        self._draw()
        self._ask()

    def _stopped(self, why):
        self._why = text(why, MAX_LONG)
        self._buttons()
        self._say()

    def _stated(self, state):
        self._state = text(state, MAX_LONG)
        self._buttons()
        self._say()

    def _browse(self):
        name, _ = QFileDialog.getOpenFileName(
            self, 'Open a document or a recording', self.source.text().strip(),
            'JSON and JSON Lines (*.json *.jsonl);;All files (*)')
        if name:
            self.source.setText(name)
            self.start()

    def _open(self, path):
        try:
            self._recording = load(path)
        except (OSError, ValueError) as e:
            self._why = text(f'cannot open: {e}', MAX_LONG)
            return
        self._bad = self._recording.bad
        count = len(self._recording.frames)
        self.frame.blockSignals(True)
        self.frame.setRange(1, count)
        self.frame.setSuffix(f' of {count}')
        self.frame.setValue(count)          # the latest, as of an observation
        self.frame.blockSignals(False)
        self.frame.setVisible(count > 1)
        self._show_frame()

    def _show_frame(self):
        if self._recording is None:
            return
        # with the marks of the frames before it, as while it was recorded
        index = self.frame.value() - 1
        self._model = Model()
        self._documents(
            [frame(self._recording, i) for i in range(max(0, index - HOLD + 1), index + 1)], 0)

    def _buttons(self):
        running = self.running
        changed = running and self._want() != self._wanted
        for w in (self.domain, self.interval, self.stats, self.every):
            w.setEnabled(not self.source.text().strip())    # of a child only
        self.start_button.setText(
            'Restart to apply' if changed else 'Restart' if running else 'Start')
        self.stop_button.setEnabled(running)
        # grey, but still to be read: what it shows is no longer updated
        palette = self.palette()
        if not running and self._recording is None:
            palette.setColor(QPalette.ColorRole.Text, palette.color(
                QPalette.ColorGroup.Disabled, QPalette.ColorRole.Text))
        self.tree.setPalette(palette)

    # ---- what it shows ----

    def _draw(self):
        if self._model.document is None:
            self._drawing = True            # the selection outlives a restart
            self.tree.clear()
            self._drawing = False
            self.details.setPlainText('')
            self._say()
            return
        rows = self._model.rows(self.filter.text(), self.problems.isChecked())
        vertical = self.tree.verticalScrollBar().value()
        horizontal = self.tree.horizontalScrollBar().value()
        items, chosen = [], None
        for topic in rows.topics:
            item = self._item(
                topic.key, (topic.name, topic.transports, '', '', topic.latency, '',
                            topic.codes, ''), topic.problem)
            chosen = item if topic.key == self._key else chosen
            for pair in topic.pairs:
                child = self._item(
                    pair.key, (pair.name, pair.transport, pair.confidence, pair.measured,
                               pair.latency, pair.hz, pair.codes, pair.change), pair.problem)
                chosen = child if pair.key == self._key else chosen
                item.addChild(child)
            items.append(item)
        if rows.hidden:
            items.append(self._item(
                None, (f'{rows.hidden} more rows not shown: narrow the filter',), False))
        self._drawing = True
        # choosing a pair would scroll to it and open the topic it is under
        self.tree.setAutoScroll(False)
        try:
            self.tree.clear()
            self.tree.addTopLevelItems(items)
            for item in items:
                item.setExpanded(item.data(0, KEY) not in self._collapsed)
            if chosen is not None:
                self.tree.setCurrentItem(chosen)
            # expanding and choosing scroll; a frame must not
            self.tree.verticalScrollBar().setValue(vertical)
            self.tree.horizontalScrollBar().setValue(horizontal)
        finally:
            self.tree.setAutoScroll(True)
            self._drawing = False
        self._detail()
        self._say(rows)

    @staticmethod
    def _item(key, cells, problem):
        item = QTreeWidgetItem(list(cells))
        item.setData(0, KEY, key)
        if problem:
            for column in range(len(COLUMNS)):
                item.setBackground(column, QBrush(PROBLEM_COLOR))
        return item

    def _select(self, item, _):
        if not self._drawing:
            self._key = item.data(0, KEY) if item is not None else None
            self._detail()

    def _collapse(self, item):
        if not self._drawing:
            self._collapsed.add(item.data(0, KEY))

    def _expand(self, item):
        if not self._drawing:
            self._collapsed.discard(item.data(0, KEY))

    def _detail(self):
        words = self._model.detail(self._key)
        # the same text keeps its selection and its scroll position
        if words != self.details.toPlainText():
            position = self.details.verticalScrollBar().value()
            self.details.setPlainText(words)
            self.details.verticalScrollBar().setValue(position)

    def _say(self, rows=None):
        if rows is None and self._model.document is not None:
            rows = self._model.rows(self.filter.text(), self.problems.isChecked())
        parts = []
        if self._source:
            frames = len(self._recording.frames) if self._recording is not None else 0
            state = self._why or self._state or (
                f'frame {self.frame.value()} of {frames}' if frames > 1 else '')
            source = shown(self._source) if is_url(self._source) else self._source
            parts.append(text(source) + (f': {state}' if state else ''))
        elif self._why:
            parts.append(self._why)
        elif self._runner.running and self._model.document is None:
            parts.append('waiting for the first document')
        if self._unexpected:
            parts.append('unexpected document')
        if self._bad:
            parts.append(f'{self._bad} lines not read')
        if rows is not None:
            parts += [rows.filter_error] if rows.filter_error else []
            parts.append(rows.summary)
        self.status.setText(' | '.join(parts))

    # ---- the report of doctor ----

    def _ask(self):
        """Ask for the report on the latest document, while the report is to be seen."""
        if (self.tabs.currentWidget() is self.doctor and not self._asked
                and self._model.document is not None):
            self._asked = True
            self._doctor.report(self._model.document)

    def _reported(self, document, why):
        try:
            rows, words = ([], why) if document is None else report(document)
        except ValueError:
            rows, words = [], 'unexpected report'
        vertical = self.report_tree.verticalScrollBar().value()
        horizontal = self.report_tree.horizontalScrollBar().value()
        items, chosen = [], None
        for row in rows:
            item = QTreeWidgetItem(list(row[:len(REPORT_COLUMNS)]))
            item.setData(0, DETAIL, row.detail)
            if row.problem:
                for column in range(len(REPORT_COLUMNS)):
                    item.setBackground(column, QBrush(PROBLEM_COLOR))
            chosen = item if row.code == self._code else chosen
            items.append(item)
        self._drawing = True
        self.report_tree.setAutoScroll(False)
        try:
            self.report_tree.clear()
            self.report_tree.addTopLevelItems(items)
            # the first one, the worst, until another is chosen
            if chosen is not None or items:
                self.report_tree.setCurrentItem(chosen or items[0])
            self.report_tree.verticalScrollBar().setValue(vertical)
            self.report_tree.horizontalScrollBar().setValue(horizontal)
        finally:
            self.report_tree.setAutoScroll(True)
            self._drawing = False
        self.report_status.setText(text(words, MAX_LONG))
        self._report_detail()

    def _select_code(self, item, _):
        if not self._drawing:
            self._code = item.text(1) if item is not None else None
            self._report_detail()

    def _report_detail(self):
        item = self.report_tree.currentItem()
        words = item.data(0, DETAIL) if item is not None else ''
        # the same text keeps its selection and its scroll position
        if words != self.report_details.toPlainText():
            position = self.report_details.verticalScrollBar().value()
            self.report_details.setPlainText(words)
            self.report_details.verticalScrollBar().setValue(position)

    # ---- settings ----

    def save(self, settings):
        """Write the controls to the settings of the instance."""
        settings.set_value('source', self.source.text())
        settings.set_value('domain', self.domain.value())
        settings.set_value('interval', self.interval.value())
        settings.set_value('stats', self.stats.isChecked())
        settings.set_value('all', self.every.isChecked())
        settings.set_value('filter', self.filter.text())
        settings.set_value('problems', self.problems.isChecked())
        settings.set_value('splitter', self.splitter.saveState())
        settings.set_value('tab', self.tabs.currentIndex())

    def restore(self, settings):
        """Read the controls from the settings of the instance."""
        self.source.setText(str(settings.value('source') or ''))
        self.domain.setValue(_int(settings.value('domain'), DEFAULT_DOMAIN))
        self.interval.setValue(_int(settings.value('interval'), 2))
        self.stats.setChecked(_is_true(settings.value('stats'), False))
        self.every.setChecked(_is_true(settings.value('all'), False))
        self.filter.setText(str(settings.value('filter') or ''))
        self.problems.setChecked(_is_true(settings.value('problems'), False))
        state = settings.value('splitter')
        if isinstance(state, (QByteArray, bytes)):
            self.splitter.restoreState(state)
        self.tabs.setCurrentIndex(_int(settings.value('tab'), 0))

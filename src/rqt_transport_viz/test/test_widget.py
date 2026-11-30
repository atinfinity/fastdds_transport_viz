# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""The panel with a runner that starts nothing, and the plugin."""
import need_qt as qt
import pytest
from python_qt_binding.QtCore import QObject
from python_qt_binding.QtCore import Qt
from python_qt_binding.QtCore import Signal
from python_qt_binding.QtGui import QPalette
from python_qt_binding.QtWidgets import QWidget
from rqt_transport_viz import plugin as plugin_module
from rqt_transport_viz import widget as module
from rqt_transport_viz.plugin import TransportPlugin
from rqt_transport_viz.widget import TransportWidget
import test_model as docs


class FakeRunner(QObject):

    documents = Signal(list, int)
    stopped = Signal(str)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.running = False
        self.started = []
        self.stops = 0

    def start(self, argv):
        self.started.append(argv)
        self.running = True

    def stop(self):
        self.stops += 1
        self.running = False


@pytest.fixture
def panel():
    runner = FakeRunner()
    w = TransportWidget(runner=runner)
    w.fake = runner
    w.resize(1000, 600)
    w.show()
    qt.APP.processEvents()
    w.start()
    yield w
    w.close()


def show(panel, *topics, bad=0, **more):
    panel.fake.documents.emit([docs.document(*topics, **more)], bad)


def cells(item):
    return [item.text(i) for i in range(len(module.COLUMNS))]


def tops(panel):
    return [panel.tree.topLevelItem(i) for i in range(panel.tree.topLevelItemCount())]


def two():
    return (docs.topic('/a', [docs.pair()]),
            docs.topic('/b', [docs.pair('w2', **docs.BAD), docs.pair('w3')]))


def test_rows(panel):
    show(panel, *two())
    a, b = tops(panel)
    assert cells(a) == ['/a', 'SHM', '', '', '', '']
    assert cells(a.child(0)) == ['/talker -> /listener', 'SHM', 'certain', '', '+2', '']
    assert a.isExpanded() and b.childCount() == 2
    assert b.child(0).background(0).color() == module.PROBLEM_COLOR
    assert b.background(0).color() == module.PROBLEM_COLOR
    assert b.child(1).background(0).style() == Qt.BrushStyle.NoBrush
    assert '2 topics, 3 pairs, 1 with problems' in panel.status.text()


def test_waiting(panel):
    assert panel.status.text() == 'waiting for the first document'


def test_the_state_outlives_a_frame(panel):
    many = [docs.topic(f'/t{i:02}', [docs.pair(f'w{i}')]) for i in range(40)]
    show(panel, *many)
    chosen = tops(panel)[30].child(0)
    panel.tree.setCurrentItem(chosen)
    tops(panel)[5].setExpanded(False)
    qt.APP.processEvents()
    bar = panel.tree.verticalScrollBar()
    bar.setValue(7)
    show(panel, *many[1:], docs.topic('/zz', [docs.pair('wz')]))
    qt.APP.processEvents()
    assert bar.value() == 7
    assert panel.tree.currentItem().data(0, module.KEY) == ('/t30', 'w30', 'r')
    assert [t.text(0) for t in tops(panel) if not t.isExpanded()] == ['/t05']
    assert 'writer: /talker on a (w30)' in panel.details.toPlainText()
    # it is gone for a frame, and chosen again when it is back
    show(panel, *many[:30])
    assert panel.details.toPlainText() == ''
    show(panel, *many)
    assert panel.tree.currentItem().data(0, module.KEY) == ('/t30', 'w30', 'r')
    tops(panel)[5].setExpanded(True)
    show(panel, *many)
    assert all(t.isExpanded() for t in tops(panel))


def test_a_collapsed_topic_stays_so_with_its_pair_chosen(panel):
    show(panel, *two())
    panel.tree.setCurrentItem(tops(panel)[0].child(0))
    tops(panel)[0].setExpanded(False)
    for _ in range(2):
        show(panel, *two())
        qt.APP.processEvents()
        assert [t.isExpanded() for t in tops(panel)] == [False, True]
        assert panel.tree.currentItem().data(0, module.KEY) == ('/a', 'w', 'r')
    tops(panel)[0].setExpanded(True)
    show(panel, *two())
    assert tops(panel)[0].isExpanded()
    assert panel.tree.hasAutoScroll()       # for the keyboard


def test_details_keep_their_selection(panel):
    show(panel, *two())
    panel.tree.setCurrentItem(tops(panel)[0].child(0))
    panel.details.selectAll()
    show(panel, *two())
    assert panel.details.textCursor().hasSelection()
    panel.tree.setCurrentItem(tops(panel)[0])
    assert 'DDS: rt/a' in panel.details.toPlainText()


def test_filter_and_problems_only(panel):
    show(panel, *two())
    panel.filter.setText('^/a$')
    assert [t.text(0) for t in tops(panel)] == ['/a']
    panel.filter.setText('(')
    assert len(tops(panel)) == 2
    assert 'invalid filter' in panel.status.text()
    panel.filter.setText('')
    panel.problems.setChecked(True)
    (b,) = tops(panel)
    assert b.childCount() == 1
    assert panel.fake.started == [panel.arguments()]


def test_rows_left_out(panel, monkeypatch):
    monkeypatch.setattr('rqt_transport_viz.model.MAX_ROWS', 2)
    show(panel, *two())
    assert [t.text(0) for t in tops(panel)] == [
        '/a', '3 more rows not shown: narrow the filter']
    panel.tree.setCurrentItem(tops(panel)[1])
    assert panel.details.toPlainText() == ''


def test_restart_to_apply(panel):
    assert panel.start_button.text() == 'Restart'
    for change, back in (
            (lambda: panel.domain.setValue(3), lambda: panel.domain.setValue(-1)),
            (lambda: panel.interval.setValue(5), lambda: panel.interval.setValue(2)),
            (lambda: panel.stats.setChecked(True), lambda: panel.stats.setChecked(False)),
            (lambda: panel.every.setChecked(True), lambda: panel.every.setChecked(False))):
        change()
        assert panel.start_button.text() == 'Restart to apply'
        back()
        assert panel.start_button.text() == 'Restart'
    panel.domain.setValue(0)
    panel.stats.setChecked(True)
    show(panel, *two())
    panel.start_button.click()
    assert panel.fake.started[1:] == [
        ['--watch', '--json', '--interval', '2', '--domain', '0', '--stats']]
    assert panel.start_button.text() == 'Restart'
    assert tops(panel) == []


def test_stop_keeps_what_it_showed(panel):
    show(panel, *two())
    panel.stop_button.click()
    assert not panel.stop_button.isEnabled()
    assert panel.start_button.text() == 'Start'
    assert panel.status.text().startswith('stopped | domain 0')
    assert len(tops(panel)) == 2
    grey = panel.palette().color(QPalette.ColorGroup.Disabled, QPalette.ColorRole.Text)
    black = panel.palette().color(QPalette.ColorGroup.Active, QPalette.ColorRole.Text)
    assert grey != black
    assert panel.tree.palette().color(QPalette.ColorRole.Text) == grey
    panel.tree.setCurrentItem(tops(panel)[0])
    assert panel.details.toPlainText()
    panel.domain.setValue(3)
    assert panel.start_button.text() == 'Start'
    panel.start()
    assert panel.status.text() == 'waiting for the first document'
    assert panel.stop_button.isEnabled()
    assert panel.tree.palette().color(QPalette.ColorRole.Text) == black


def test_the_end_of_the_child(panel):
    show(panel, *two())
    panel.fake.running = False
    panel.fake.stopped.emit('transport_viz exited with 1:\n<b>no</b>')
    assert panel.status.text().startswith('transport_viz exited with 1: <b>no</b> | domain')
    assert panel.start_button.text() == 'Start'


def test_not_a_document(panel):
    show(panel, *two(), bad=2)
    panel.fake.documents.emit([{'x': 1}], 1)
    assert panel.status.text().startswith('unexpected document | 3 lines not read | domain 0')
    assert len(tops(panel)) == 2
    show(panel, *two())
    assert 'unexpected' not in panel.status.text()


def test_every_document_of_a_read_counts(panel):
    key = {**docs.KEY, 'topic': '/a'}
    panel.fake.documents.emit([
        docs.document(*two(), changes=docs.changes(added_pairs=[key])),
        docs.document(*two(), changes=docs.changes())], 0)
    assert tops(panel)[0].child(0).text(5) == '+'


def test_markup_is_text(panel):
    markup = '<img src=x><b>bold</b>'
    show(panel, docs.topic(markup, [docs.pair(writer_node=markup, reasons=[markup])]))
    (t,) = tops(panel)
    assert t.text(0) == markup
    panel.tree.setCurrentItem(t.child(0))
    assert markup in panel.details.toPlainText()
    assert panel.status.textFormat() == Qt.TextFormat.PlainText
    assert all(i.toolTip(c) == '' for i in (t, t.child(0)) for c in range(6))


class Settings(dict):

    def set_value(self, key, value):
        self[key] = value

    def value(self, key, default=None):
        return self.get(key, default)


def test_settings(panel):
    panel.domain.setValue(7)
    panel.interval.setValue(9)
    panel.stats.setChecked(True)
    panel.every.setChecked(True)
    panel.filter.setText('/x')
    panel.problems.setChecked(True)
    panel.splitter.setSizes([100, 400])
    saved = Settings()
    panel.save(saved)
    other = TransportWidget(runner=FakeRunner())
    other.resize(panel.size())
    other.show()
    # as a settings file gives them back
    other.restore(Settings(
        {k: v if k == 'splitter' else str(v).lower() for k, v in saved.items()}))
    again = Settings()
    other.save(again)
    qt.APP.processEvents()
    above, below = other.splitter.sizes()
    assert below > 3 * above
    del saved['splitter'], again['splitter']
    assert again == saved
    other.close()


def test_settings_of_nothing_and_of_junk(panel):
    other = TransportWidget(runner=FakeRunner())
    start = other.arguments()
    other.restore(Settings())
    assert other.arguments() == start == ['--watch', '--json', '--interval', '2']
    other.restore(Settings(
        {'domain': 'x', 'interval': [], 'stats': 'x', 'all': 3, 'splitter': 'x'}))
    assert other.arguments() == start
    other.restore(Settings({'domain': '9999', 'interval': '-4'}))
    assert (other.domain.value(), other.interval.value()) == (232, 1)


def test_closing_ends_the_child(panel):
    panel.close()
    assert not panel.fake.running


class Context:

    def __init__(self):
        self.widget = None

    def serial_number(self):
        return 2

    def add_widget(self, widget):
        self.widget = widget


def test_plugin(monkeypatch):
    runners = []

    class Panel(TransportWidget):

        def __init__(self):
            runners.append(FakeRunner())
            super().__init__(runner=runners[-1])

    monkeypatch.setattr(plugin_module, 'TransportWidget', Panel)
    monkeypatch.setattr(plugin_module.Plugin, '__init__', lambda self, _: QObject.__init__(self))
    context = Context()
    plugin = TransportPlugin(context)
    assert isinstance(context.widget, QWidget)
    assert context.widget.windowTitle() == 'Fast DDS Transports (2)'
    # the settings are restored before the observation starts
    plugin.restore_settings(None, Settings({'domain': 4}))
    assert runners[0].started == []
    qt.wait_until(lambda: runners[0].started)
    assert runners[0].started[0][-2:] == ['--domain', '4']
    saved = Settings()
    plugin.save_settings(None, saved)
    assert saved['domain'] == 4
    plugin.shutdown_plugin()
    assert not runners[0].running


def test_a_plugin_that_ends_at_once_starts_nothing(monkeypatch):
    runner = FakeRunner()
    monkeypatch.setattr(plugin_module, 'TransportWidget', lambda: TransportWidget(runner=runner))
    monkeypatch.setattr(plugin_module.Plugin, '__init__', lambda self, _: QObject.__init__(self))
    plugin = TransportPlugin(Context())
    plugin.shutdown_plugin()
    for _ in range(10):
        qt.APP.processEvents()
    assert runner.started == []
